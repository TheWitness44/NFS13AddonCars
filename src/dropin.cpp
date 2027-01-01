#include "dropin.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "bundle.hpp"
#include "convert.hpp"
#include "lzma.hpp"
#include "third_party/miniz/miniz.h"

namespace {

constexpr u64 kMostUnpacked = 2ull << 30;   // for one .zip
constexpr u64 kMostLzma = 256ull << 20;    // for one file in it that has to be unpacked in memory
constexpr u32 kDeflate = 8, kLzma = 14;     // how a .zip entry is packed. 0 means it isn't
constexpr const char* kUnpacked = "_unpacked";

// everything a car can use. Programs in a download never get unpacked
bool IsCarStuff(const std::string& name)
{
    static const std::set<std::string> kinds = {".bndl", ".sculpt", ".ini", ".png", ".jpg", ".tga", ".bmp", ".wav", ".gin", ".txt", ".md"};
    return kinds.count(Lower(fs::u8path(name).extension().u8string())) != 0;
}

bool IsArchive(const std::string& name)
{
    const std::string ext = Lower(fs::u8path(name).extension().u8string());
    return ext == ".zip" || ext == ".rar" || ext == ".7z";
}

bool SameContents(const fs::path& a, const fs::path& b)
{
    std::error_code ec, ec2;
    const auto size = fs::file_size(a, ec);
    if (ec || size != fs::file_size(b, ec2) || ec2)
        return false;
    Bytes x, y;
    return ReadWholeFile(a, x) && ReadWholeFile(b, y) && x == y;
}

std::string StockName(const fs::path& game, u32 car)
{
    constexpr u64 kList = 0x6CB9F778;
    constexpr size_t kRecord = 0x70;
    Bundle list, text;
    LangTable names;
    if (list.Load(game / AddonBuild::kVehicleList) && list.Find(kList) && text.Load(game / AddonBuild::LanguageFile(1)) &&
        !text.res.empty() && names.Parse(text.res[0].Block(0))) {
        const Bytes& b = list.Find(kList)->Block(0);
        const u32 count = RdU32(b, 4), table = RdU32(b, 12);
        for (u32 i = 0; i < count && table + (i + 1) * kRecord <= b.size(); ++i)
            if (RdU32(b, table + i * kRecord) == car)
                if (const std::u16string* name = names.Find(RdU32(b, table + i * kRecord + 16)))
                    return Utf16ToUtf8(name->substr(0, name->find(u'\0')));
    }
    return Fmt("Car %u", car);
}

// makes a name Windows allows for a file or folder. Empty if there's nothing left of it
std::string SafeName(std::string s)
{
    for (char& c : s)
        if (static_cast<u8>(c) < 32 || std::strchr("<>:\"/\\|?*", c))
            c = ' ';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.'))
        s.pop_back();
    s.erase(0, s.find_first_not_of(' '));
    const std::string stem = Lower(s.substr(0, s.find('.')));
    static const std::set<std::string> devices = {"con", "prn", "aux", "nul"};
    const bool port = stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && std::isdigit(static_cast<u8>(stem[3]));
    return devices.count(stem) || port ? "_" + s : s;
}

// gets a car's name from its download, without the stuff that NFSMods, NFSAddons and browsers add
std::string NameOfDownload(const fs::path& zip)
{
    std::string s = zip.stem().u8string();
    const auto isHex = [](char c) { return std::isxdigit(static_cast<u8>(c)) != 0; };
    if (s.size() > 7 && s[6] == '-' && std::all_of(s.begin(), s.begin() + 6, isHex))
        s.erase(0, 7);
    if (const std::string site = "nfsaddons.com__"; Lower(s).rfind(site, 0) == 0) {
        const size_t end = s.find('_', site.size());
        s.erase(0, end == std::string::npos ? site.size() : end + 1);
    }
    if (s.size() > 4 && s.back() == ')' && s[s.size() - 3] == '(' && s[s.size() - 4] == ' ' && std::isdigit(static_cast<u8>(s[s.size() - 2])))
        s.erase(s.size() - 4);
    if (s.find(' ') == std::string::npos)
        std::replace(s.begin(), s.end(), '_', ' ');
    s = SafeName(s);
    while (!s.empty() && (s[0] == '_' || s[0] == '.'))   // folders that start with these get skipped
        s.erase(0, 1);
    return s.empty() ? "Add-on car" : s;
}

// whether a subfolder's name is useless as a car name
bool SaysNothing(const std::string& folder)
{
    static const std::set<std::string> plain = {"vehicles", "vehicle", "car", "cars", "files", "file", "data", "pc", "game", "mod", "mods",
                                                "hi", "lo", "bndl", "install", "main", "new", "replace", "replacement", "addon", "addons"};
    const std::string s = Lower(folder);
    return s.empty() || s[0] == '_' || s[0] == '.' || s.rfind("veh_", 0) == 0 || s.rfind("need for speed", 0) == 0 || plain.count(s);
}

fs::path FreePath(const fs::path& folder, const std::string& stem, const std::string& ext = "")
{
    std::error_code ec;
    fs::path p = folder / fs::u8path(stem + ext);
    for (int n = 2; fs::exists(p, ec); ++n)
        p = folder / fs::u8path(Fmt("%s (%d)%s", stem.c_str(), n, ext.c_str()));
    return p;
}

bool Move(const fs::path& from, const fs::path& to)
{
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    if (fs::exists(to, ec))
        return false;
    fs::rename(from, to, ec);
    return !ec;
}

struct Files {
    CarPaths his, los;
    std::vector<fs::path> archives;
};

// the car files and archives in a folder. Skips the ones in kits, since those belong to its car
Files FilesIn(const fs::path& folder, bool deep)
{
    Files out;
    std::error_code ec;
    const auto add = [&](const fs::directory_entry& e) {
        if (!e.is_regular_file())
            return;
        const fs::path& p = e.path();
        const u32 hi = DonorOf(p, "_HI.BNDL"), lo = DonorOf(p, "_LO.BNDL");
        if ((hi || lo) && BundleProblem(p).empty())
            (hi ? out.his[hi] : out.los[lo]).push_back(p);
        else if (IsArchive(NameOf(p)))
            out.archives.push_back(p);
    };
    if (!deep) {
        for (const auto& e : fs::directory_iterator(folder, ec))
            add(e);
        return out;
    }
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_directory() && Lower(NameOf(it->path())) == "kits")
            it.disable_recursion_pending();
        else
            add(*it);
    return out;
}

struct ZipEntry {
    mz_uint index;
    std::vector<std::string> path;
    u64 size;
    u32 method, crc;
};

std::string EntryName(const mz_zip_archive_file_stat& stat)
{
    const std::string raw = stat.m_filename;
    if (stat.m_bit_flag & 0x800 || std::all_of(raw.begin(), raw.end(), [](char c) { return static_cast<u8>(c) < 128; }))
        return raw;
    std::wstring wide(raw.size(), L'\0');
    wide.resize(MultiByteToWideChar(CP_OEMCP, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), static_cast<int>(wide.size())));
    return fs::path(wide).u8string();
}

size_t WritePart(void* file, mz_uint64, const void* data, size_t size) { return fwrite(data, 1, size, static_cast<FILE*>(file)); }

bool UnpackEntry(mz_zip_archive& archive, const ZipEntry& e, FILE* out)
{
    if (e.method != kLzma)
        return mz_zip_reader_extract_to_callback(&archive, e.index, WritePart, out, 0) != 0;
    size_t packed = 0;
    const std::unique_ptr<void, decltype(&mz_free)> data(mz_zip_reader_extract_to_heap(&archive, e.index, &packed, MZ_ZIP_FLAG_COMPRESSED_DATA),
                                                         &mz_free);
    if (!data)
        return false;
    const u8* p = static_cast<const u8*>(data.get());
    Bytes body;
    return UnpackZipLzma(Bytes(p, p + packed), static_cast<size_t>(e.size), body) && Crc32(body.data(), body.size()) == e.crc &&
           fwrite(body.data(), 1, body.size(), out) == body.size();
}

// unpacks a downloaded car into a new folder. Returns why if it can't
std::string Unpack(const fs::path& zip, const fs::path& to)
{
    FILE* fp = _wfopen(zip.c_str(), L"rb");
    if (!fp)
        return "it can't be opened";
    mz_zip_archive archive = {};
    std::error_code ec;
    if (!mz_zip_reader_init_cfile(&archive, fp, fs::file_size(zip, ec), 0)) {
        fclose(fp);
        return "it's damaged, or it didn't finish downloading";
    }
    std::vector<ZipEntry> entries;
    std::string problem, inner;
    bool car = false, locked = false, old = false, strange = false;
    u64 total = 0;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&archive); ++i) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&archive, i, &stat) || stat.m_is_directory)
            continue;
        ZipEntry e = {i, {}, stat.m_uncomp_size, stat.m_method, stat.m_crc32};
        std::string name = EntryName(stat);
        std::replace(name.begin(), name.end(), '\\', '/');
        for (size_t at = 0; at < name.size();) {
            const size_t end = std::min(name.find('/', at), name.size());
            const std::string part = SafeName(name.substr(at, end - at));   // this also gets rid of "..", drives and so
                                                                            // on
            if (!part.empty())
                e.path.push_back(part);
            at = end + 1;
        }
        if (e.path.empty() || Lower(e.path[0]) == "__macosx")
            continue;
        const std::string file = Lower(e.path.back());
        if (IsArchive(file) && inner.empty())
            inner = e.path.back();
        old = old || file == "geometry.bin";
        if (!IsCarStuff(file))
            continue;
        car = car || DonorOf(fs::u8path(file), "_HI.BNDL");
        locked = locked || stat.m_is_encrypted;
        strange = strange || (e.method == kLzma ? e.size > kMostLzma : e.method != 0 && e.method != kDeflate);
        total += e.size;
        entries.push_back(std::move(e));
    }
    if (!car)
        problem = !inner.empty() ? "there's another download inside it (" + inner + "). Unpack it into a folder in addons yourself"
                  : old          ? "it's for Need for Speed: Most Wanted (2005), not the 2012 game"
                                 : "there's no car for Most Wanted (2012) in it (VEH_<number>_HI.BNDL)";
    else if (locked)
        problem = "it has a password. Unpack it into a folder in addons yourself";
    else if (strange)
        problem = "the mod can't open this kind of zip. Unpack it into a folder in addons yourself";
    else if (total > kMostUnpacked)
        problem = "it's too big. Unpack it into a folder in addons yourself";
    // if everything is inside the same folders, those just make the paths longer
    size_t shared = problem.empty() ? entries[0].path.size() - 1 : 0;
    for (const ZipEntry& e : entries) {
        size_t n = 0;
        while (n < shared && n + 1 < e.path.size() && e.path[n] == entries[0].path[n])
            ++n;
        shared = n;
    }
    for (const ZipEntry& e : entries) {
        if (!problem.empty())
            break;
        fs::path p = to;
        for (size_t k = shared; k < e.path.size(); ++k)
            p /= fs::u8path(e.path[k]);
        fs::create_directories(p.parent_path(), ec);
        FILE* out = _wfopen(p.c_str(), L"wb");
        bool ok = out && UnpackEntry(archive, e, out);
        if (out)
            ok = fclose(out) == 0 && ok;
        if (!ok)
            problem = NameOf(p) + " in it couldn't be unpacked";
    }
    mz_zip_reader_end(&archive);
    fclose(fp);
    return problem;
}

class Tidier {
public:
    Tidier(const fs::path& addons, const fs::path& game, Problems& problems) : addons_(addons), game_(game), problems_(problems) {}

    void Run()
    {
        const Files loose = FilesIn(addons_, false);
        for (const fs::path& archive : loose.archives)
            Download(archive, {});
        Loose(loose);
        for (const fs::path& folder : Folders())
            if (const Files files = FilesIn(folder, true); files.his.empty())
                for (const fs::path& archive : files.archives)
                    if (Download(archive, folder))
                        break;
        for (const fs::path& folder : Folders())
            Split(folder);
    }

private:
    std::vector<fs::path> Folders() const
    {
        std::vector<fs::path> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(addons_, ec))
            if (const std::string name = NameOf(e.path()); e.is_directory() && !name.empty() && name[0] != '_' && name[0] != '.')
                out.push_back(e.path());
        return out;
    }

    void Problem(const std::string& what, const std::string& why)
    {
        Log("  %s: %s", what.c_str(), why.c_str());
        problems_.emplace(what, why);
    }

    // goes into the car folder it's in, or a new one named after it
    bool Download(const fs::path& archive, const fs::path& folder)
    {
        std::error_code ec;
        const std::string name = NameOf(archive);
        if (Lower(archive.extension().u8string()) != ".zip") {
            if (folder.empty())   // Scan handles the ones in a folder
                Problem(name, "only .zip files get unpacked for you. Unpack this one into a folder in addons yourself");
            return false;
        }
        const fs::path to = folder.empty() ? addons_ / fs::u8path(NameOfDownload(archive)) : folder;
        if (folder.empty() && fs::exists(to, ec)) {
            Problem(name, "there's already a folder called \"" + NameOf(to) + "\". If you want to replace that car, delete its folder first");
            return false;
        }
        const fs::path part = addons_ / "_cache" / "unpacking";   // so a crash can't leave you with half a car
        fs::remove_all(part, ec);
        fs::create_directories(part, ec);
        std::string why = Unpack(archive, part);
        if (why.empty()) {
            bool moved = true;
            if (folder.empty())
                moved = Move(part, to);
            else
                for (const auto& e : fs::directory_iterator(part, ec))
                    if (!fs::exists(to / e.path().filename(), ec))   // don't overwrite what's already in the folder
                        moved = Move(e.path(), to / e.path().filename()) && moved;
            if (!moved)
                why = "the addons folder can't be written to";
        }
        fs::remove_all(part, ec);
        if (!why.empty()) {
            Problem(folder.empty() ? name : NameOf(folder), (folder.empty() ? "" : name + ": ") + why);
            return false;
        }
        Log("  %s unpacked into %s", name.c_str(), NameOf(to).c_str());
        // if it stayed there, the car would come back after you delete its folder
        if (!Move(archive, FreePath(addons_ / kUnpacked, archive.stem().u8string(), archive.extension().u8string())))
            Log("  %s couldn't be moved to %s", name.c_str(), kUnpacked);
        return true;
    }

    static std::vector<fs::path> FilesOf(const Files& files, u32 donor)
    {
        std::vector<fs::path> out;
        std::error_code ec;
        for (const auto* map : {&files.his, &files.los})
            if (const auto it = map->find(donor); it != map->end())
                for (const fs::path& p : it->second) {
                    out.push_back(p);
                    if (const fs::path sculpt = SculptPath(p); fs::exists(sculpt, ec))
                        out.push_back(sculpt);
                }
        return out;
    }

    // moves files or folders out of a folder and into a new one
    fs::path OwnFolder(const std::vector<fs::path>& what, const fs::path& from, const std::string& name)
    {
        const fs::path to = FreePath(addons_, name);
        bool ok = true;
        for (const fs::path& p : what)
            ok = Move(p, to / p.lexically_relative(from)) && ok;
        if (!ok)
            Problem(name, "some of its files couldn't be moved to a new folder");
        return to;
    }

    void Loose(const Files& files)
    {
        for (const auto& [donor, paths] : files.los)
            if (!files.his.count(donor))
                Problem(NameOf(paths[0]), Fmt("VEH_%u_HI.BNDL, the car you drive, is missing", donor));
        for (const auto& [donor, paths] : files.his) {
            const fs::path to = OwnFolder(FilesOf(files, donor), addons_, SafeName(StockName(game_, donor) + " (add-on)"));
            Log("  VEH_%u wasn't in a folder, so it got moved into %s. If you want a different name for the car, rename that folder now", donor, NameOf(to).c_str());
        }
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(addons_, ec))
            if (e.is_regular_file() && (DonorOf(e.path(), "_HI.BNDL") || DonorOf(e.path(), "_LO.BNDL")))
                if (const std::string why = BundleProblem(e.path()); !why.empty())
                    Problem(NameOf(e.path()), "it is " + why);
    }

    // makes sure a folder only has one car, and moves the others into new folders
    void Split(const fs::path& folder)
    {
        const Files files = FilesIn(folder, true);
        if (files.his.size() < 2)
            return;
        const std::vector<CarFiles> cars = PickCars(files.his, files.los, game_);
        for (size_t k = 1; k < cars.size(); ++k) {
            const u32 donor = cars[k].donor;
            // move the biggest subfolders that only have this car in them
            std::set<fs::path> roots;
            for (const fs::path& p : FilesOf(files, donor)) {
                fs::path root = p;
                for (fs::path up = p.parent_path(); up != folder && OnlyOf(files, donor, up); up = up.parent_path())
                    root = up;
                roots.insert(root);
            }
            const fs::path root = *roots.begin();
            std::error_code ec;
            const bool whole = roots.size() == 1 && fs::is_directory(root, ec);
            const bool named = whole && !SaysNothing(NameOf(root));
            const std::string name = named ? NameOf(root) : SafeName(StockName(game_, donor) + " (add-on)");
            fs::path to;
            if (whole) {
                to = FreePath(addons_, name);
                if (!Move(root, to)) {
                    Problem(name, "its files couldn't be moved to a new folder");
                    continue;
                }
            } else {
                to = OwnFolder({roots.begin(), roots.end()}, folder, name);
            }
            Log("  %s had more than one car in it, so VEH_%u got moved into %s", NameOf(folder).c_str(), donor, NameOf(to).c_str());
        }
    }

    static bool OnlyOf(const Files& files, u32 donor, const fs::path& folder)
    {
        for (const auto* map : {&files.his, &files.los})
            for (const auto& [id, paths] : *map)
                for (const fs::path& p : paths)
                    if (const std::string first = p.lexically_relative(folder).begin()->u8string(); id != donor && first != "..")
                        return false;
        return true;
    }

    const fs::path addons_, game_;
    Problems& problems_;
};

}  // namespace

u32 DonorOf(const fs::path& p, const char* suffix)
{
    const std::string n = Lower(NameOf(p));
    const std::string want = Lower(suffix);
    if (n.size() < 5 + want.size() || n.rfind("veh_", 0) != 0 || n.compare(n.size() - want.size(), want.size(), want) != 0)
        return 0;
    const std::string digits = n.substr(4, n.size() - 4 - want.size());
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
        return 0;
    return static_cast<u32>(std::strtoul(digits.c_str(), nullptr, 10));
}

std::string BundleProblem(const fs::path& p)
{
    FILE* fp = _wfopen(p.c_str(), L"rb");
    if (!fp)
        return "can't be opened";
    u8 h[8] = {};
    const size_t n = fread(h, 1, 8, fp);
    fclose(fp);
    if (n < 8 || std::memcmp(h, "bnd2", 4) != 0)
        return "not a game bundle";
    if (h[4] == 0 && h[5] == 5)
        return "a console (Xbox 360/PS3) file, not a PC one";
    if (h[4] != 5)
        return Fmt("a version %d bundle, not Most Wanted (2012)'s", h[4]);
    // This is 1 in the game's files. DGIorio's exporter 3.6 writes 7, and the game loads those too. Console files are
    // big-endian, which we already caught above.
    return "";
}

std::string NameOf(const fs::path& p)
{
    try {
        return p.filename().u8string();
    } catch (...) {
        return "?";
    }
}

std::vector<CarFiles> PickCars(CarPaths his, const CarPaths& los, const fs::path& game)
{
    std::error_code ec;
    size_t files = 0;
    for (const auto& [id, paths] : his)
        files += paths.size();
    if (files > 1) {
        CarPaths changed;
        for (const auto& [id, paths] : his)
            for (const fs::path& p : paths)
                if (!SameContents(p, game / Fmt("VEHICLES\\VEH_%u_HI.BNDL", id)))
                    changed[id].push_back(p);
        if (!changed.empty())
            his = std::move(changed);
    }
    std::vector<CarFiles> out, alone;
    for (const auto& [id, paths] : his) {
        const fs::path& hi = paths[0];
        if (const auto lo = los.find(id); lo != los.end()) {
            const auto beside = std::find_if(lo->second.begin(), lo->second.end(), [&](const fs::path& p) { return p.parent_path() == hi.parent_path(); });
            out.push_back({id, hi, beside != lo->second.end() ? *beside : lo->second[0], false, paths.size()});
            continue;
        }
        // if a mod only has the HI file, use the original car's LO, same as it would as a replacer
        const fs::path stock = game / Fmt("VEHICLES\\VEH_%u_LO.BNDL", id);
        if (fs::exists(stock, ec) && BundleProblem(stock).empty())
            alone.push_back({id, hi, stock, true, paths.size()});
    }
    out.insert(out.end(), alone.begin(), alone.end());
    return out;
}

void TidyAddons(const fs::path& addons, const fs::path& game, Problems& problems)
{
    try {
        Tidier(addons, game, problems).Run();
    } catch (const std::exception& e) {   // the other cars still work
        Log("  something went wrong while sorting the addons folder: %s", e.what());
        problems.emplace("addons", std::string("it couldn't be sorted: ") + e.what());
    }
}
