#include "convert.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "enginesound.hpp"
#include "genesys.hpp"
#include "custmenu.hpp"
#include "logo.hpp"
#include "stats.hpp"
#include "soundswap.hpp"
#include "tuning.hpp"

const char* AddonBuild::kVehicleList = "VEHICLES\\VEHICLELIST.BNDL";
const char* AddonBuild::kGameplay = "GAMELOGIC\\GAMEPLAY.BNDL";
const char* AddonBuild::kTextures = "VEHICLES\\VEHICLETEX.BNDL";

namespace {
const u64 kVehicleListRes = 0x000000006CB9F778ull;
const u64 kJackSpotsRes = WorldSpots::kSpotList;
const u64 kPaintSchema = 0x0100000000002AA7ull;   // VehiclePaint. The main color is the RGBA at +0x30
const size_t kRecord = 0x70;
const u32 kModelType = 0x51;
const size_t kEntryPaints = 52;   // a car list entry's paint group (PaintPacks)
// The manufacturer table is at the end of the car list (count in header word 2, offset in word 4). It has 20-byte
// records {key, name string, country, logo id, movie id}, and a car entry names its manufacturer in word 5.
const size_t kMakerRecord = 20;
const u32 kLogoTemplate = 1454806;   // a stock logo bundle we copy the layout from
// A car's races are the events (OfflineEvent, GAMEMODES.BNDL +0x5C) with that car in their allowed list. Those lists
// are Gameplay.AllowedVehicleList {+0x10 entries, +0x14 u16 count} in this collection, with 44-byte VehicleAndMods
// entries {+0x0C vehicle id, ... +0x2A tier}. Same rules as races.py.
const u64 kRaceListsRes = 0x01000000000F30F7ull;
const size_t kRaceEntry = 44;

bool Fail(std::string* err, const std::string& why)
{
    if (err)
        *err = why;
    return false;
}

// Strips a car file down to the streams its engine sound needs (kSoundStreams). The stream names are in the header,
// 15 letters each. The game can only load a file whole: it looks up a pool for as many streams as it was asked for,
// and uses any number as the pool for the rest (0xAD6AE0).
bool KeepSound(Bundle& b, std::string* err)
{
    constexpr size_t kNames = 8, kName = 15, kMost = 4;   // from 0x2C, where headerPad starts
    if (b.headerPad.size() < kNames + kName * kMost)
        return Fail(err, "no streams in it");
    char* names = reinterpret_cast<char*>(b.headerPad.data()) + kNames;
    std::map<u8, u8> kept;   // old place -> new place
    for (u8 k = 0; k < kMost; ++k)
        for (u8 n = 0; n < std::size(kSoundStreams); ++n)
            if (std::strncmp(names + kName * k, kSoundStreams[n].name, kName) == 0)
                kept[k] = n;
    if (kept.size() != std::size(kSoundStreams))
        return Fail(err, "no engine sound in it");
    std::memset(names, 0, kName * kMost);
    for (u8 n = 0; n < std::size(kSoundStreams); ++n)
        std::strcpy(names + kName * n, kSoundStreams[n].name);
    b.res.erase(std::remove_if(b.res.begin(), b.res.end(), [&](const Resource& r) { return !kept.count(r.stream); }), b.res.end());
    for (Resource& r : b.res)
        r.stream = kept[r.stream];
    std::stable_sort(b.res.begin(), b.res.end(), [](const Resource& x, const Resource& y) { return x.stream < y.stream; });
    return true;
}

std::vector<u32> RaceListOffsets(const Bytes& b)
{
    std::vector<u32> out;
    if (b.size() < 0x18)
        return out;
    const u32 count = RdU32(b, 0x14);
    for (u32 k = 0; k < count && 0x18 + 4 * (k + 1) <= b.size(); ++k)
        out.push_back(RdU32(b, 0x18 + 4 * k));
    return out;
}

std::vector<Bytes> RaceEntries(const Bytes& b, u32 at)
{
    std::vector<Bytes> out;
    const u32 ptr = RdU32(b, at + 0x10);
    const u16 count = RdU16(b, at + 0x14);
    for (u32 k = 0; k < count && ptr + kRaceEntry * (k + 1) <= b.size(); ++k)
        out.emplace_back(b.begin() + ptr + kRaceEntry * k, b.begin() + ptr + kRaceEntry * (k + 1));
    return out;
}

// Rebuilds the lists resource with the additions. A list that changed gets a new array after the data (old entries,
// then new ones) and an import for each new entry. False if the layout isn't what we expect.
bool ApplyRaceLists(Resource& r, const std::map<u32, std::vector<Bytes>>& additions)
{
    if (additions.empty())
        return true;
    const Bytes& body = r.Block(0);
    const auto imps = r.Imports();
    if (r.impOff + 16ull * r.impCount != body.size())
        return false;
    std::unordered_map<u32, u64> schemaAt;
    for (const auto& imp : imps)
        schemaAt[imp.patch & 0x7FFFFFFF] = imp.id;
    Bytes out(body.begin(), body.begin() + r.impOff);
    std::vector<std::pair<u64, u32>> added;
    for (u32 at : RaceListOffsets(body)) {
        auto a = additions.find(at);
        if (a == additions.end())
            continue;
        const u32 ptr = RdU32(body, at + 0x10);
        const u16 count = RdU16(body, at + 0x14);
        auto s = schemaAt.find(ptr);
        if (s == schemaAt.end())
            return false;
        while (out.size() % 16)
            out.push_back(0);
        const u32 start = static_cast<u32>(out.size());
        auto all = RaceEntries(body, at);
        all.insert(all.end(), a->second.begin(), a->second.end());
        for (size_t k = 0; k < all.size(); ++k) {
            out.insert(out.end(), all[k].begin(), all[k].end());
            added.push_back({s->second, static_cast<u32>(start + kRaceEntry * k)});
        }
        WrU32(out, at + 0x10, start);
        WrU16(out, at + 0x14, static_cast<u16>(count + a->second.size()));
    }
    SetGrownBody(r, std::move(out), added);
    return true;
}
const std::pair<const char*, u32> kCountries[] = {
    {"france", 0x1EDD8},  {"germany", 0x1EDD9}, {"italy", 0x1EDDA},          {"japan", 0x1EDDB},
    {"sweden", 0x1EDDC},  {"uk", 0x1EDDD},      {"united kingdom", 0x1EDDD}, {"britain", 0x1EDDD},
    {"great britain", 0x1EDDD}, {"england", 0x1EDDD}, {"usa", 0x1EDDE},      {"us", 0x1EDDE},
    {"united states", 0x1EDDE}, {"america", 0x1EDDE}, {"russia", 0x17AD25},
};

u64 Id(u32 hi, u32 lo) { return (static_cast<u64>(hi) << 32) | lo; }
u32 Low(u64 id) { return static_cast<u32>(id & 0xFFFFFFFF); }
u32 High(u64 id) { return static_cast<u32>(id >> 32); }

std::string Upper(std::string s)
{
    for (auto& c : s)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return s;
}

// how the table compares manufacturer names: trimmed, with ASCII letters in upper case
std::string MakerName(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (b > a && (s[b - 1] == '\0' || s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    while (a < b && (s[a] == ' ' || s[a] == '\t'))
        ++a;
    return Upper(s.substr(a, b - a));
}

// A stable id for a manufacturer and what it's for: CRC-32 of "manufacturer:<NAME>:<role>:<salt>". It's 31 bits so
// the game's "%d" file names stay positive. sevenDigits gives 1000000-9999999, because the game cuts a streamed
// image's id to 7 digits in the file name (same as manufacturers.py).
template <class Ok>
u32 MakerId(const std::string& name, const char* role, Ok ok, bool sevenDigits = false)
{
    for (int salt = 0;; ++salt) {
        u32 v = Crc32(Fmt("manufacturer:%s:%s:%d", name.c_str(), role, salt)) & 0x7FFFFFFF;
        if (sevenDigits)
            v = 1000000 + v % 9000000;
        if (v && ok(v))
            return v;
    }
}

std::string Capitals(std::string s)
{
    for (char& c : s)
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    return s;
}

bool IsDigit(u8 c) { return c >= '0' && c <= '9'; }

// an id that an animation state machine has as text
struct TextRef {
    size_t at;
    u64 target;
    int digits;
};

// An animation state machine (type 0x501) has the ids of its animations (type 0xb3) written out in decimal
// ("1478698"), and the game crashes if one is missing (sub_7473D0). Returns false when a number matches more than one
// resource.
bool TextRefs(const Resource& r, const std::unordered_map<u32, std::vector<u64>>& byLow, std::vector<TextRef>& out)
{
    out.clear();
    if (r.type != 0x501)
        return true;
    const Bytes& d = r.Block(0);
    for (size_t i = 0; i < d.size();) {
        if (!IsDigit(d[i]) || (i && IsDigit(d[i - 1]))) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < d.size() && IsDigit(d[j]))
            ++j;
        const int digits = static_cast<int>(j - i);
        if (j < d.size() && d[j] == 0 && digits >= 4 && digits <= 10) {
            const u64 v = std::stoull(std::string(d.begin() + i, d.begin() + j));
            auto t = v <= 0xFFFFFFFFull ? byLow.find(static_cast<u32>(v)) : byLow.end();
            if (t != byLow.end()) {
                if (t->second.size() > 1)
                    return false;
                out.push_back({i, t->second.front(), digits});
            }
        }
        i = j;
    }
    return true;
}
// hashes a resource's contents, to tell what a kit changed from its car
u64 Signature(const Resource& r)
{
    u64 h = r.type;
    for (int k = 0; k < 4; ++k)
        if (r.present[k]) {
            const Bytes& b = r.Block(k);
            h = (h ^ (static_cast<u64>(b.size()) << 32 | Crc32(b.data(), b.size()))) * 0x100000001B3ull + k;
        }
    return h;
}

// The root record has the car's number and, if the car has liveries, the number of the livery. That one is the number
// in the file name, and it's also word 1 of the car list entry.
constexpr size_t kRootCar = 0x5C, kRootLivery = 0x60;

bool SetLivery(Bundle& b, u32 file, u32 car, u32 livery)
{
    Resource* root = b.Find(Id(0x01000000, file));
    Bytes body = root->Block(0);
    if (body.size() < kRootLivery + 4 || RdU32(body, kRootCar) != file)
        return false;
    WrU32(body, kRootCar, car);
    WrU32(body, kRootLivery, livery);
    root->SetBlock(0, std::move(body));
    return true;
}

// the paints that are in both of a car's files. Showing one that isn't in both would crash the game
std::vector<CarPaint> CarPaints(const Bundle& hi, const Bundle& lo)
{
    std::vector<CarPaint> out;
    for (const auto& r : lo.res) {
        if (r.type != 0x15 || !hi.Find(r.id) || High(r.id) != 0x01000000)
            continue;
        const auto imps = r.Imports();
        const Bytes& b = r.Block(0);
        if (imps.empty() || imps.front().id != kPaintSchema || b.size() < 0x40)
            continue;
        u32 rgb = 0;
        for (int c = 0; c < 3; ++c) {
            const double v = std::clamp(static_cast<double>(RdF32(b, 0x30 + 4 * c)), 0.0, 1.0);
            rgb = rgb << 8 | static_cast<u32>(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055) + 0.5);
        }
        out.push_back({Low(r.id), rgb});
    }
    return out;
}
}  // namespace

std::string AddonBuild::LanguageFile(int k) { return Fmt("UI\\LANGUAGE\\%04d.BNDL", k); }
std::string AddonBuild::LogoFile(u32 id) { return Fmt("UI\\IMAGES\\STREAMED\\%u.BNDL", id); }

void AddonBuild::SetSpeech(const fs::path& speech)
{
    std::error_code ec;
    if (!fs::exists(speech, ec))
        return;
    std::string why;
    callouts_ = std::make_unique<Callouts>();
    if (!callouts_->Load(speech, &why)) {
        Log("  the cops use the original cars' lines: %s", why.c_str());
        callouts_.reset();
    }
}

// the manufacturer a car ends up with: the addon's, or else the one in its car list entry
std::string AddonBuild::Maker(const AddonSpec& spec, const Bytes& entry) const
{
    if (const std::string own = MakerName(spec.manufacturer); !own.empty())
        return own;
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 count = RdU32(vl, 8), off = RdU32(vl, 16);
    for (u32 k = 0; k < count && off + kMakerRecord * (k + 1) <= vl.size(); ++k) {
        const size_t at = off + kMakerRecord * k;
        const std::u16string* t = lang_.empty() ? nullptr : lang_[0].Find(RdU32(vl, at + 4));
        if (t && RdU32(vl, at) == RdU32(entry, 20))
            return MakerName(Utf16ToUtf8(*t));
    }
    return "";
}

// runs before Renumber, so the records this changes get new numbers
bool AddonBuild::ApplyCallouts(const std::string& maker, Bundle& hi, Bundle& lo, std::map<u32, u32>& used)
{
    const auto idFree = [&](u32 v) { return !idx_.takenLows.count(v); };
    const bool inHi = callouts_->Apply(maker, hi, idFree, used), inLo = callouts_->Apply(maker, lo, idFree, used);
    return inHi || inLo;
}

bool AddonBuild::SetManufacturer(const AddonSpec& spec, Bytes& entry, AddonResult& res, std::string* err)
{
    const std::string want = MakerName(spec.manufacturer);
    if (want.empty())
        return true;
    res.manufacturer = want;
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 count = RdU32(vl, 8), off = RdU32(vl, 16);
    if (off + kMakerRecord * count > vl.size()) {
        if (err)
            *err = "unexpected maker table in the car list";
        return false;
    }
    // first, a manufacturer the game already has, by its English name
    std::set<u32> used;
    u32 country = 0x1EDDE, movie = 0;
    auto makerNamed = [&](const std::string& name) -> long long {
        const std::string n = MakerName(name);
        for (u32 k = 0; k < count; ++k) {
            const size_t at = off + kMakerRecord * k;
            const std::u16string* t = lang_.empty() ? nullptr : lang_[0].Find(RdU32(vl, at + 4));
            if (t && MakerName(Utf16ToUtf8(*t)) == n)
                return static_cast<long long>(at);
        }
        return -1;
    };
    for (u32 k = 0; k < count; ++k) {
        const size_t at = off + kMakerRecord * k;
        const std::u16string* t = lang_.empty() ? nullptr : lang_[0].Find(RdU32(vl, at + 4));
        if (t && MakerName(Utf16ToUtf8(*t)) == want) {
            WrU32(entry, 20, RdU32(vl, at));
            return true;
        }
    }
    for (u32 k = 0; k < count; ++k) {
        const size_t at = off + kMakerRecord * k;
        for (int w = 0; w < 5; ++w)
            used.insert(RdU32(vl, at + 4 * w));
        if (RdU32(vl, at) == RdU32(entry, 20)) {
            country = RdU32(vl, at + 8);   // from the donor's manufacturer, unless the addon sets it
            movie = RdU32(vl, at + 16);
        }
    }
    // then one that an earlier addon made
    for (auto& m : makers_) {
        if (m.name == want) {
            WrU32(entry, 20, m.rec[0]);
            if (m.logo.empty())
                m.logo = spec.logo;
            res.newManufacturer = true;
            return true;
        }
        for (u32 v : m.rec)
            used.insert(v);
    }
    // otherwise make a new one
    if (!spec.country.empty()) {
        const std::string c = Lower(MakerName(spec.country));
        country = 0;
        for (const auto& [n, key] : kCountries)
            if (c == n)
                country = key;
        if (!country) {
            if (err)
                *err = "unknown ManufacturerCountry \"" + spec.country + "\" (France, Germany, Italy, Japan, Sweden, UK, USA or Russia)";
            return false;
        }
    }
    std::unordered_map<u32, const std::u16string*> strings;
    for (const auto& t : lang_)
        for (const auto& e : t.entries)
            strings.emplace(e.first, &e.second);
    std::u16string withNul = Utf8ToUtf16(want);
    withNul.push_back(u'\0');
    const fs::path& game = idx_.game;
    NewMaker m;
    m.name = want;
    m.logo = spec.logo;
    m.rec[0] = MakerId(want, "key", [&](u32 v) { return !used.count(v) && !strings.count(v) && !idx_.takenLows.count(v); });
    m.rec[1] = MakerId(want, "name", [&](u32 v) {
        auto s = strings.find(v);
        return (s == strings.end() || *s->second == withNul) && !used.count(v);
    });
    m.rec[2] = country;
    // This is UI\IMAGES\STREAMED\<id>.BNDL. The game cuts the id to 7 digits, and if the image is missing, everything
    // after it waits forever (car swaps hang on the loading screen).
    m.rec[3] = MakerId(
        want, "logo",
        [&](u32 v) {
            std::error_code ec;
            return !idx_.takenLows.count(v) && !used.count(v) && !fs::exists(game / LogoFile(v), ec);
        },
        true);
    // The intro that plays on a car swap (EN_US\FEEDBACKGROUPS: JackSpots.SwapTargetManufacturerMovie,
    // UI\MOVIES\<id>.VP6). The game waits for it, so a missing one hangs the loading screen forever. We can't make
    // new ones (VP6), so a new manufacturer uses a stock one: whichever the addon picked, or the donor's.
    if (!spec.movie.empty()) {
        const long long at = makerNamed(spec.movie);
        if (at < 0) {
            if (err)
                *err = "ManufacturerMovie \"" + spec.movie + "\" isn't a manufacturer the game has";
            return false;
        }
        movie = RdU32(vl, static_cast<size_t>(at) + 16);
    }
    if (!movie)
        for (u32 k = 0; k < count && !movie; ++k)
            movie = RdU32(vl, off + kMakerRecord * k + 16);
    m.rec[4] = movie;
    for (auto& t : lang_)
        t.Set(m.rec[1], Utf8ToUtf16(want));
    WrU32(entry, 20, m.rec[0]);
    makers_.push_back(m);
    res.newManufacturer = true;
    return true;
}

// whether a path relative to the game's folder is somewhere the game keeps its files. Any other folder in there is
// from a mod
static bool InGameFolders(const std::string& rel)
{
    static const std::set<std::string> own = {"CHARACTERS", "GAMELOGIC", "HAWAII", "PHYSICS", "SOUND", "UI", "VEHICLES"};
    const size_t end = rel.find('\\');
    if (end == std::string::npos)
        return true;
    const std::string top = Upper(rel.substr(0, end));
    return own.count(top) || (top.size() == 5 && top[2] == '_');   // EN_US and the other languages
}

bool GameIndex::Build(const fs::path& gameDir, const fs::path& kept, std::string* err)
{
    constexpr u32 kMagic = 0x31584449;   // "IDX1"
    struct File {
        u64 size = 0, time = 0;
        std::vector<u64> ids;
    };
    std::unordered_map<std::string, File> before;   // what the last start found
    Bytes last;
    if (!kept.empty() && ReadWholeFile(kept, last)) {
        ByteReader r(last);
        if (r.U32() == kMagic)
            for (u32 n = r.Count(24); n && r.ok; --n) {
                File& f = before[r.Str()];
                f.size = r.U64();
                f.time = r.U64();
                f.ids.resize(r.Count(8));
                r.Raw(f.ids.data(), f.ids.size() * 8);
            }
        if (!r.ok)
            before.clear();
    }

    game = gameDir;
    paths.clear();
    users.clear();
    taken.clear();
    takenLows.clear();
    signature.clear();
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(gameDir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        if (err)
            *err = "couldn't look through the game's folder";
        return false;
    }
    ByteWriter files;
    std::string all;
    bool changed = false;
    u32 found = 0;
    std::vector<std::pair<u64, u32>> table;
    for (auto end = fs::recursive_directory_iterator(); it != end; it.increment(ec)) {
        if (ec)
            break;
        const auto& p = it->path();
        if (it.depth() == 0 && it->is_directory()) {
            const std::string n = Lower(p.filename().string());
            // only count the game's files. Mods change, and addons can't count themselves
            if (n == "mods" || n == "mods_disabled" || n == "addons") {
                it.disable_recursion_pending();
                continue;
            }
        }
        if (!it->is_regular_file() || Upper(p.extension().string()) != ".BNDL")
            continue;
        const std::string rel = p.lexically_relative(gameDir).string();
        File now;
        now.size = it->file_size();
        now.time = static_cast<u64>(it->last_write_time().time_since_epoch().count());
        if (const auto b = before.find(rel); b != before.end() && b->second.size == now.size && b->second.time == now.time) {
            now.ids = std::move(b->second.ids);
        } else {
            changed = true;
            if (Bundle::ReadTable(p, table))
                for (const auto& [id, type] : table)
                    now.ids.push_back(id);
        }
        files.Str(rel);
        files.U64(now.size);
        files.U64(now.time);
        files.U32(static_cast<u32>(now.ids.size()));
        files.Raw(now.ids.data(), now.ids.size() * 8);
        ++found;
        if (!InGameFolders(rel)) {   // not part of the signature, since a mod might rewrite its files on every launch
            for (const u64 id : now.ids) {
                taken.insert(id);
                takenLows.insert(Low(id));
            }
            continue;
        }
        all += Fmt("%s|%llu|%llu|", rel.c_str(), static_cast<unsigned long long>(now.size), static_cast<unsigned long long>(now.time));
        if (now.ids.empty())   // not one of the game's bundles
            continue;
        const u32 pathIndex = static_cast<u32>(paths.size());
        paths.push_back(rel);
        for (const u64 id : now.ids) {
            users[id].push_back(pathIndex);
            taken.insert(id);
            takenLows.insert(Low(id));
        }
    }
    signature = Fmt("%08x", Crc32(all));
    if (!kept.empty() && (changed || found != before.size())) {
        ByteWriter w;
        w.U32(kMagic);
        w.U32(found);
        w.Raw(files.out.data(), files.out.size());
        WriteWholeFile(kept, w.out);
    }
    return !paths.empty();
}

bool AddonBuild::LoadShared(const fs::path& vehicleList, const fs::path& gameplay, const std::vector<fs::path>& languages,
                            std::string* err)
{
    std::string why;
    if (!vehicleList_.Load(vehicleList, &why) || !vehicleList_.Find(kVehicleListRes)) {
        if (err)
            *err = "car list: " + why;
        return false;
    }
    if (!gameplay_.Load(gameplay, &why) || !gameplay_.Find(kJackSpotsRes)) {
        if (err)
            *err = "gameplay file: " + why;
        return false;
    }
    langBundles_.clear();
    lang_.clear();
    for (const auto& p : languages) {
        Bundle b;
        LangTable t;
        if (!b.Load(p, &why) || b.res.empty() || !t.Parse(b.res[0].Block(0))) {
            if (err)
                *err = "language file " + p.filename().string() + ": " + why;
            return false;
        }
        langBundles_.push_back(std::move(b));
        lang_.push_back(std::move(t));
    }
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 count = RdU32(vl, 4), table = RdU32(vl, 12);
    for (u32 i = 0; i < count; ++i)
        usedVehicleIds_.insert(RdU32(vl, table + i * kRecord));
    return true;
}

void AddonBuild::AddText(u32 id, const std::string& utf8)
{
    const std::u16string text = Utf8ToUtf16(utf8);
    for (auto& t : lang_)
        t.Set(id, text);
}

const Bundle* AddonBuild::Stock(const std::string& rel)
{
    auto it = stock_.find(rel);
    if (it != stock_.end())
        return it->second.get();
    auto b = std::make_unique<Bundle>();
    if (!b->Load(idx_.game / rel))
        b.reset();
    const Bundle* out = b.get();
    stock_[rel] = std::move(b);
    return out;
}

static bool SameBlocks(const Resource& a, const Resource& b)
{
    for (int k = 0; k < 4; ++k) {
        if (a.present[k] != b.present[k])
            return false;
        if (!a.present[k])
            continue;
        if (a.raw[k] == b.raw[k] && !a.Dirty(k) && !b.Dirty(k))
            continue;
        if (a.Block(k) != b.Block(k))
            return false;
    }
    return true;
}

bool AddonBuild::SameAsStock(const Resource& r, u32 donor)
{
    auto u = idx_.users.find(r.id);
    if (u == idx_.users.end() || u->second.empty())
        return false;
    // same as make_addon.py: the donor's files first, then by path
    const std::string mark = Fmt("VEH_%u_", donor);
    std::vector<std::string> rels;
    for (u32 pi : u->second)
        rels.push_back(idx_.paths[pi]);
    std::sort(rels.begin(), rels.end());
    rels.erase(std::unique(rels.begin(), rels.end()), rels.end());
    std::stable_sort(rels.begin(), rels.end(), [&](const std::string& a, const std::string& b) {
        return (a.find(mark) == std::string::npos) < (b.find(mark) == std::string::npos);
    });
    const Bundle* ref = Stock(rels.front());
    const Resource* sr = ref ? ref->Find(r.id) : nullptr;
    const bool same = sr && SameBlocks(*sr, r);
    if (sr)
        sr->Release();
    return same;
}

// Adds the addon's engine, turbo and blow-off sounds. True if it got a custom engine sound. Renumber gives the
// changed recordings and everything that uses them new numbers later.
bool AddonBuild::ApplySounds(const AddonSpec& spec, Bundle& hi, Bundle& lo, bool log)
{
    const u32 donor = spec.donor;
    bool own = false;
    std::string why;
    auto say = [&](const std::string& line) {
        if (log)
            Log("    sound: %s", line.c_str());
    };
    if (!spec.sounds.empty()) {
        EngineSoundSpec sound;
        sound.files = spec.sounds;
        sound.volume = spec.soundVolume;
        std::vector<std::string> notes;
        if (!EngineRevs(hi, donor, spec.stats, &sound.idleRpm, &sound.limiterRpm))
            why = "the car's idle and limiter revs can't be read";
        else
            own = ApplyEngineSound(sound, hi, lo, notes, &why);
        for (const auto& n : notes)
            say(n);
        say(own ? Fmt("made for %.0f-%.0f rpm", sound.idleRpm, sound.limiterRpm) : "still the original car's: " + why);
    }
    if (!spec.whine.Empty()) {
        std::vector<std::string> notes;
        const bool ok = ApplyInductionSound(
            spec.whine, donor, hi, [&](u32 car) { return Stock(Fmt("VEHICLES/VEH_%u_HI.BNDL", car)); }, notes, &why);
        for (const auto& n : notes)
            say(n);
        if (!ok)
            say("turbo and blow-off are still the original car's: " + why);
    } else if (spec.blown && !HasInductionSound(hi, donor)) {
        say("the original car doesn't have a turbo or supercharger sound. To add one, set Turbo under [Sound] in addon.ini");
    }
    return own;
}

bool AddonBuild::NumberFree(u32 v) const
{
    return v && !usedVehicleIds_.count(v) && !idx_.takenLows.count(v) && !idx_.taken.count(Id(0x01000000, v)) &&
           !idx_.taken.count(Id(0x01000002, v)) && !idx_.taken.count(Id(0x01010001, v)) &&
           !idx_.taken.count(Id(0x01020001, v));
}

// picks a car number from the folder name. It stays the same every time and is never one that's in use
u32 AddonBuild::FreeNumber(const std::string& folder) const
{
    u32 v = 8000000 + Crc32(Lower(folder)) % 8000000;
    while (!NumberFree(v))
        v = v + 1 >= 16000000 ? 8000000 : v + 1;
    return v;
}

// Gives a car's two files new numbers for everything that replaces the donor's (its records, the resources that
// changed, and whatever uses those), so both cars can be in the game. A kit (car = the numbers of its base car)
// shares everything it didn't change with its car, including paints.
bool AddonBuild::Renumber(Bundle& hi, Bundle& lo, u32 donor, u32 vid, u32 nextLow, const Numbering* car, Numbering& out,
                          int& textIds, std::string* err)
{
    auto fail = [&](const std::string& why) {
        if (err)
            *err = why;
        return false;
    };
    Bundle* bundles[2] = {&hi, &lo};
    // figure out what to renumber
    const u64 soundSets[2] = {Crc32(Fmt("%u_vehiclesound", donor)), Crc32(Fmt("%u_competitorsound", donor))};
    std::set<u64> renumber;
    std::set<u64> shared;   // things the kit didn't change, so they keep the car's numbers
    for (Bundle* b : bundles)
        for (const auto& r : b->res) {
            const u64 sign = Signature(r);
            out.before[r.id].push_back(sign);
            bool asCar = false;
            if (car && Low(r.id) != donor && r.id != soundSets[0] && r.id != soundSets[1])
                if (auto c = car->before.find(r.id); c != car->before.end())
                    asCar = std::find(c->second.begin(), c->second.end(), sign) != c->second.end();
            if (asCar)
                shared.insert(r.id);
            else if (Low(r.id) == donor || !SameAsStock(r, donor))
                renumber.insert(r.id);
            r.Release();
        }
    for (u64 id : renumber)
        shared.erase(id);   // changed in one of the kit's two files
    // the number this resource has in the car, if the car renumbered it
    auto carId = [&](u64 id) {
        if (car)
            if (const auto m = car->map.find(id); m != car->map.end())
                return m->second;
        return id;
    };
    // give the addon a separate handling record, so its stats can be different from the donor's
    for (Bundle* b : bundles) {
        GenSchemas schemas(*b);
        Resource* root = b->Find(Id(0x01000000, donor));
        for (const auto& imp : root->Imports()) {
            Resource* r = b->Find(imp.id);
            if (!r || r->type != 0x15)
                continue;
            auto inst = GenInstances(*r, schemas);
            if (!inst.empty() && inst.front().info->name == "Genesys.Gen.HandlingBehaviour" && !shared.count(r->id))
                renumber.insert(r->id);
        }
    }
    // ids that the state machines have as text need to keep the same number of digits, so we can rewrite them in
    // place
    std::unordered_map<u32, std::vector<u64>> byLow;
    for (Bundle* b : bundles)
        for (const auto& r : b->res) {
            auto& ids = byLow[Low(r.id)];
            if (std::find(ids.begin(), ids.end(), r.id) == ids.end())
                ids.push_back(r.id);
        }
    std::unordered_map<u64, int> named;
    std::vector<TextRef> refs;
    for (Bundle* b : bundles)
        for (const auto& r : b->res) {
            if (!TextRefs(r, byLow, refs))
                return fail(Fmt("state machine %016llx names an id that is ambiguous", static_cast<unsigned long long>(r.id)));
            for (const auto& t : refs)
                named[t.target] = t.digits;
        }

    // Anything that imports (or names) a renumbered resource changes too. For a kit, so does anything that would end
    // up pointing somewhere else than the car's copy (or the stock file) with the same number.
    auto moves = [&](u64 user, u64 target) {
        if (renumber.count(target))
            return true;
        if (!car)
            return false;
        const bool here = byLow.count(Low(target)) && out.before.count(target);
        const u64 now = here && !shared.count(target) ? target : carId(target);
        return now != (shared.count(user) ? carId(target) : target);
    };
    for (bool grown = true; grown;) {
        grown = false;
        for (Bundle* b : bundles)
            for (const auto& r : b->res) {
                if (renumber.count(r.id))
                    continue;
                bool uses = false;
                for (const auto& imp : r.Imports())
                    uses = uses || moves(r.id, imp.id);
                TextRefs(r, byLow, refs);
                for (const auto& t : refs)
                    uses = uses || moves(r.id, t.target);
                if (uses) {
                    renumber.insert(r.id);
                    shared.erase(r.id);
                    grown = true;
                }
            }
    }

    // pick the new numbers
    std::unordered_map<u64, u64>& mapping = out.map;
    for (u64 old : renumber) {
        const u32 h = High(old);
        u64 nid;
        auto nm = named.find(old);
        if (Low(old) == donor) {
            nid = Id(h, vid);
        } else if (nm != named.end()) {
            u64 first = 1;
            for (int d = 1; d < nm->second; ++d)
                first *= 10;
            const u64 span = std::min<u64>(first * 10, 0x100000000ull) - first;
            for (int salt = 0;; ++salt) {
                const u32 low = static_cast<u32>(
                    first + Crc32(Fmt("addon:%u:%016llx:text:%d", vid, static_cast<unsigned long long>(old), salt)) % span);
                nid = Id(h, low);
                if (!idx_.takenLows.count(low) && low != vid && !usedVehicleIds_.count(low) && !idx_.taken.count(nid))
                    break;
            }
        } else if (h) {
            while (idx_.takenLows.count(nextLow) || idx_.taken.count(Id(h, nextLow)))
                ++nextLow;
            nid = Id(h, nextLow++);
        } else {
            for (int salt = 0;; ++salt) {
                nid = Crc32(Fmt("addon:%u:%016llx:%d", vid, static_cast<unsigned long long>(old), salt));
                if (!idx_.taken.count(nid) && !idx_.takenLows.count(Low(nid)))
                    break;
            }
        }
        if (idx_.taken.count(nid))
            return fail(Fmt("new id %016llx already exists", static_cast<unsigned long long>(nid)));
        idx_.taken.insert(nid);
        idx_.takenLows.insert(Low(nid));
        mapping[old] = nid;
    }
    // the game finds a car's sound sets by name, as the CRC-32 of "<id>_vehiclesound" and "<id>_competitorsound"
    for (const char* suffix : {"_vehiclesound", "_competitorsound"}) {
        const u64 old = Crc32(Fmt("%u%s", donor, suffix));
        const u64 nid = Crc32(Fmt("%u%s", vid, suffix));
        if (hi.Find(old) || lo.Find(old)) {
            if (idx_.taken.count(nid))
                return fail(Fmt("sound id %08x for %u already exists", static_cast<u32>(nid), vid));
            idx_.taken.insert(nid);
            mapping[old] = nid;
        }
    }
    if (car)
        for (const auto& [old, now] : car->map)
            if (!mapping.count(old) && (shared.count(old) || !out.before.count(old)))
                mapping[old] = now;
    for (u64 old : renumber)
        out.renumbered.insert(mapping[old]);
    std::unordered_map<u32, u32> lowMap;
    for (const auto& [o, n] : mapping)
        lowMap[Low(o)] = Low(n);

    // apply them: ids written as text, imports, the id inside each renumbered resource, and the graphics spec's refs
    for (Bundle* b : bundles)
        for (auto& r : b->res) {
            TextRefs(r, byLow, refs);
            Bytes body;
            for (const auto& t : refs) {
                auto m = mapping.find(t.target);
                if (m == mapping.end())
                    continue;
                const std::string text = Fmt("%u", Low(m->second));
                if (static_cast<int>(text.size()) > t.digits)
                    return fail(Fmt("new id %s is longer than the %d digits state machine %016llx names", text.c_str(),
                                    t.digits, static_cast<unsigned long long>(r.id)));
                if (body.empty())
                    body = r.Block(0);
                for (int c = 0; c < t.digits; ++c)
                    body[t.at + c] = c < static_cast<int>(text.size()) ? static_cast<u8>(text[c]) : 0;
                ++textIds;
            }
            if (!body.empty())
                r.SetBlock(0, std::move(body));
        }
    for (int k = 0; k < 2; ++k) {
        Bundle& b = *bundles[k];
        for (auto& r : b.res)
            r.RemapImports(mapping);
        for (auto& r : b.res) {
            auto m = mapping.find(r.id);
            if (m == mapping.end())
                continue;
            GiveNumber(r, m->second);
        }
        Resource* specRes = b.Find(Id(k == 0 ? 0x01010001 : 0x01020001, vid));
        if (!specRes)
            return fail("graphics spec missing after renumbering");
        Bytes body = specRes->Block(0);
        const size_t ia = specRes->impOff, ib = specRes->impOff + 16ull * specRes->impCount;
        bool changed = false;
        for (size_t at = 0; at + 4 <= body.size(); at += 4) {
            if (at >= ia && at < ib)
                continue;
            const u32 v = RdU32(body, at);
            auto lm = lowMap.find(v);
            if (lm != lowMap.end() && v != donor) {
                WrU32(body, at, lm->second);
                changed = true;
            }
        }
        if (changed)
            specRes->SetBlock(0, std::move(body));
    }
    return true;
}

// finds a number that no resource has, to replace this old one
u64 AddonBuild::FreshId(u64 old, const std::string& key)
{
    for (u32 salt = 0;; ++salt) {
        const u32 crc = Crc32(Fmt("%s:%016llx:%u", key.c_str(), static_cast<unsigned long long>(old), salt));
        const u64 id = High(old) ? Id(High(old), 0x00F50000 + crc % 0xA0000) : crc;   // above the range cars use
        if (idx_.taken.count(id) || idx_.takenLows.count(Low(id)))
            continue;
        idx_.taken.insert(id);
        idx_.takenLows.insert(Low(id));
        return id;
    }
}

void AddonBuild::LoadRims(const fs::path& textures, const std::vector<RimSource>& sources)
{
    std::string why;
    if (sources.empty())
        return;
    if (!textures_.Load(textures, &why)) {
        Log("  no rims from other cars: %s: %s", kTextures, why.c_str());
        return;
    }
    std::map<u64, u64> numbers;   // by contents, so sets that share something only add it once
    const auto number = [&](Resource& r) {
        const auto [n, fresh] = numbers.emplace(Signature(r), 0);
        const u64 old = r.id;
        if (fresh)
            n->second = FreshId(old, Fmt("rims:%016llx", static_cast<unsigned long long>(n->first)));
        GiveNumber(r, n->second);
        return fresh;
    };
    constexpr u32 kMaterialType = 2;
    for (const RimSource& s : sources) {
        if (rims_.count(s.file))
            continue;
        RimSet set;
        Bundle car;
        if (!car.Load(s.file, &why) || !ReadRims(car, Id(0x01010001, s.car), set, &why)) {
            Log("  rims \"%s\" left out: %s: %s", s.name.c_str(), s.file.u8string().c_str(), why.c_str());
            continue;
        }
        std::unordered_map<u64, u64> now;
        for (Resource& r : set.textures) {
            const u64 old = r.id;
            const bool fresh = number(r);
            now[old] = r.id;
            if (fresh)
                textures_.res.push_back(std::move(r));
        }
        set.textures.clear();
        for (const bool materials : {false, true})   // materials last, since they use the others
            for (Resource& r : set.materials)
                if ((r.type == kMaterialType) == materials && (materials || !SameAsStock(r, s.car))) {
                    const u64 old = r.id;
                    r.RemapImports(now);
                    number(r);
                    now[old] = r.id;
                }
        for (auto& axle : set.rims)
            for (RimSet::Model& m : axle)
                for (Resource& mesh : m.meshes)
                    mesh.RemapImports(now);
        rims_.emplace(s.file, std::move(set));
    }
}

AddonBuild::CarRims AddonBuild::RimsOf(const std::vector<RimSource>& sources) const
{
    CarRims out;
    for (const RimSource& s : sources)
        if (const auto r = rims_.find(s.file); r != rims_.end())
            out.sets.push_back(&r->second);
    return out;
}

// Puts the rims into the files of a car or one of its kits. Every file needs its copies, same as the game's cars.
bool AddonBuild::GiveRims(CarRims& rims, const std::array<RimFit, 2>& fits, u32 vid, u32 file, u16 ownMark, Bundle& hi, Bundle& lo,
                          std::string* err)
{
    if (rims.sets.empty())
        return true;
    for (int k = 0; k < 2; ++k) {
        const auto number = [&](const Resource& r) {
            const auto [n, fresh] = rims.numbers[k].emplace(Signature(r), 0);
            if (fresh)
                n->second = FreshId(r.id, Fmt("%u:rims%d:%016llx", vid, k, static_cast<unsigned long long>(n->first)));
            return n->second;
        };
        if (!AddRims(k ? lo : hi, Id(k ? 0x01020001 : 0x01010001, file), fits[k], rims.sets, ownMark + 1, number, err))
            return false;
    }
    return true;
}

// whether converting the car right now would give us the same files it already has
bool AddonBuild::Fits(const ConvertedCar& car)
{
    if (!car.vehicleId || !idx_.taken.SameAnswers(car.ids) || !idx_.takenLows.SameAnswers(car.lows) ||
        !usedVehicleIds_.SameAnswers(car.cars) || !usedSlots_.SameAnswers(car.slots))
        return false;
    // its mesh marks continue from the cars before it
    if (!car.sculpt.empty() && car.sculptParts != sculpt_.parts.size())
        return false;
    return std::all_of(car.vocabularies.begin(), car.vocabularies.end(), [&](const auto& v) {
        return callouts_ && v.second == callouts_->VocabularyFor(car.callouts, v.first, [&](u32 id) { return !idx_.takenLows.count(id); });
    });
}

// registers a car whose files we're keeping (its numbers and Autosculpt meshes), as if we just converted it
void AddonBuild::Keep(const ConvertedCar& car, size_t firstZone)
{
    for (const u64 id : car.ids.took)
        idx_.taken.insert(id);
    for (const u64 id : car.lows.took)
        idx_.takenLows.insert(id);
    for (const u64 id : car.cars.took)
        usedVehicleIds_.insert(id);
    for (const u64 slot : car.slots.took)
        usedSlots_.insert(slot);
    for (SculptPart part : car.sculpt) {
        for (SculptPull& pull : part.pulls)
            pull.zone = static_cast<u16>(pull.zone + firstZone);
        sculpt_.parts.push_back(std::move(part));
    }
    for (size_t k = 0; k < car.shows.size(); ++k)
        sculpt_.zones.at(firstZone + k).shows = car.shows[k];
}

// from here until the returned object is gone, the car remembers what it asks about numbers in use
std::shared_ptr<void> AddonBuild::NoteIn(ConvertedCar& car)
{
    idx_.taken.Note(&car.ids);
    idx_.takenLows.Note(&car.lows);
    usedVehicleIds_.Note(&car.cars);
    usedSlots_.Note(&car.slots);
    return {nullptr, [this](void*) {
        for (IdSet* s : {&idx_.taken, &idx_.takenLows, &usedVehicleIds_, &usedSlots_})
            s->Note(nullptr);
    }};
}

// writes the files of the car and its kits. car gets everything the rest of the addon needs to know about them
bool AddonBuild::Convert(const AddonSpec& spec, const Bytes& donorEntry, const fs::path& outRoot, CarSculpt& sculpt,
                         ConvertedCar& car, AddonResult& res, std::string* err)
{
    const auto fail = [&](const std::string& why) {
        *err = why;
        return false;
    };
    const auto noting = NoteIn(car);
    car.sculptParts = static_cast<u32>(sculpt_.parts.size());
    const size_t firstZone = sculpt_.zones.size();

    Bundle hi, lo;
    std::string why;
    if (!hi.Load(spec.hi, &why))
        return fail("HI file: " + why);
    if (!lo.Load(spec.lo, &why))
        return fail("LO file: " + why);
    const u32 donor = spec.donor;
    if (!hi.Find(Id(0x01010001, donor)) || !lo.Find(Id(0x01020001, donor)) || !hi.Find(Id(0x01000000, donor)) ||
        !lo.Find(Id(0x01000000, donor)))
        return fail(Fmt("part of car %u is missing from these files (graphics or physics)", donor));

    if (pending_.size() >= kPartSlots)
        return fail(Fmt("there are too many addon cars, you can have up to %u", kPartSlots));
    u32 vid = spec.vehicleId;
    if (vid) {
        if (!NumberFree(vid))
            return fail(Fmt("another car already uses the number %u", vid));
    } else {
        vid = FreeNumber(spec.folder);
    }
    car.ownSound = ApplySounds(spec, hi, lo, true);
    if (callouts_ && spec.makerCallouts) {
        const std::string maker = Maker(spec, donorEntry);
        if (ApplyCallouts(maker, hi, lo, car.vocabularies))
            car.callouts = maker;
    }
    for (car.partSlot = vid % kPartSlots; usedSlots_.count(car.partSlot);)
        car.partSlot = (car.partSlot + 1) % kPartSlots;
    usedSlots_.insert(car.partSlot);
    MarkParts(spec.parts, car.partSlot, hi, lo, "the car");
    CarRims rims = RimsOf(spec.rims);
    std::array<RimFit, 2> fits;
    const u16 rimMark = PartMark(PartNumber(car.partSlot, kRims), 0);
    if (!rims.sets.empty() && !(MarkOwnRims(hi, Id(0x01010001, donor), rimMark, fits[0], &why) &&
                                MarkOwnRims(lo, Id(0x01020001, donor), rimMark, fits[1], &why))) {
        Log("    no other rims: %s", why.c_str());
        rims.sets.clear();
    }
    sculpt = ReadSculpt(spec, vid);
    MarkZones(sculpt, spec.hi, hi, vid, vid);
    MarkZones(sculpt, spec.lo, lo, vid, vid);

    Numbering numbers;
    if (!Renumber(hi, lo, donor, vid,
                  spec.idBase ? spec.idBase : 0x00C00000 + ((Crc32(Lower(spec.folder)) >> 8) % 0x200000 & ~0x3Fu), nullptr,
                  numbers, car.textIds, &why) ||
        !GiveRims(rims, fits, vid, vid, rimMark, hi, lo, &why))
        return fail(why);
    MarkCars(hi, lo, vid, vid);
    if (!rims.sets.empty())
        car.rims = fits[0].picture;

    // apply the stats from stats.ini to both car files and the car list entry
    Bytes entry = donorEntry;
    if (!spec.stats.empty() && fs::exists(spec.stats)) {
        std::string serr;
        std::vector<std::string> changes;
        Ini ini;
        if (!ini.Load(spec.stats) || !ApplyStatsIni(ini, vid, hi, lo, entry, changes, &serr))
            return fail("stats.ini: " + serr);
        const auto notes = std::count_if(changes.begin(), changes.end(), [](const std::string& c) { return c.rfind("note:", 0) == 0; });
        Log("    stats.ini: %d change(s)", static_cast<int>(changes.size() - notes));
        for (const auto& c : changes)
            Log("      %s", c.c_str());
        for (u32 at = 0; at + 4 <= entry.size(); at += 4)
            if (RdU32(entry, at) != RdU32(donorEntry, at))
                car.entry[at] = RdU32(entry, at);
    } else if (!spec.dir.empty()) {
        // there's no stats.ini yet, so make one with the car's numbers in it
        std::string text, serr;
        const fs::path p = spec.dir / "stats.ini";
        if (!ExportStatsIni(vid, hi, entry, text, &serr))
            Log("    couldn't make a stats.ini: %s", serr.c_str());
        else if (!WriteWholeFile(p, Bytes(text.begin(), text.end())))
            Log("    couldn't write %s", p.u8string().c_str());
        else
            res.statsWritten = p;
    }

    // If a car has bodykits, the car itself becomes a livery too, which is "stock" in the menu. Same thing if it only
    // has Autosculpt, since that opens from there.
    ConvertKits(spec, vid, numbers, hi, lo, sculpt, rims, outRoot, car);
    const u32 livery = car.kits.empty() && sculpt.zones.empty() ? 0 : vid;
    if (!SetLivery(hi, vid, vid, livery) || !SetLivery(lo, vid, vid, livery))
        return fail("unexpected layout of the car's own record");

    const std::string relHi = Fmt("VEHICLES\\VEH_%u_HI.BNDL", vid), relLo = Fmt("VEHICLES\\VEH_%u_LO.BNDL", vid);
    if (!hi.Save(outRoot / relHi) || !lo.Save(outRoot / relLo))
        return fail("couldn't write the car's files");
    usedVehicleIds_.insert(vid);
    car.files[relHi];
    car.files[relLo];

    car.paints = CarPaints(hi, lo);
    car.numbers = std::move(numbers.map);
    car.sculpt.assign(sculpt_.parts.begin() + car.sculptParts, sculpt_.parts.end());
    for (SculptPart& part : car.sculpt)
        for (SculptPull& pull : part.pulls)
            pull.zone = static_cast<u16>(pull.zone - firstZone);
    for (size_t k = firstZone; k < sculpt_.zones.size(); ++k)
        car.shows.push_back(sculpt_.zones[k].shows);
    car.vehicleId = vid;
    return true;
}

AddonResult AddonBuild::Add(const AddonSpec& spec, const fs::path& outRoot, ConvertedCar& car)
{
    AddonResult res;
    auto fail = [&](const std::string& why) {
        std::error_code ec;
        for (const auto& [rel, stamp] : car.files)
            fs::remove(outRoot / rel, ec);
        res.ok = false;
        res.error = why;
        return res;
    };
    std::string why;
    const u32 donor = spec.donor;
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 vlCount = RdU32(vl, 4), vlTable = RdU32(vl, 12);
    Bytes entry;   // the car's entry in the car list, copied from the donor's
    for (u32 i = 0; i < vlCount && entry.empty(); ++i)   // use the first one, since Heroes cars have one more for each
                                                         // livery
        if (RdU32(vl, vlTable + i * kRecord) == donor)
            entry.assign(vl.begin() + vlTable + i * kRecord, vl.begin() + vlTable + (i + 1) * kRecord);
    if (entry.empty())
        return fail(Fmt("car %u isn't in the car list", donor));

    CarSculpt sculpt;
    res.kept = Fits(car);
    if (res.kept) {
        const size_t firstZone = sculpt_.zones.size();
        sculpt = ReadSculpt(spec, car.vehicleId);
        Keep(car, firstZone);
    } else {
        car = {};
        if (!Convert(spec, entry, outRoot, sculpt, car, res, &why))
            return fail(why);
    }
    const u32 vid = car.vehicleId;
    res.ownSound = car.ownSound;
    res.callouts = car.callouts;
    res.textIds = car.textIds;
    res.kits = static_cast<int>(car.kits.size());
    for (const auto& [rel, stamp] : car.files)
        res.files.push_back(rel);

    WrU32(entry, 0, vid);
    if (!spec.name.empty()) {
        const std::u16string text = Utf8ToUtf16(spec.name);
        std::u16string withNul = text;
        withNul.push_back(u'\0');
        std::unordered_map<u32, const std::u16string*> inUse;
        for (const auto& t : lang_)
            for (const auto& e : t.entries)
                inUse.emplace(e.first, &e.second);
        u32 ids[2];
        const char* roles[2] = {"name", "displayname"};
        for (int r = 0; r < 2; ++r)
            for (int salt = 0;; ++salt) {
                const u32 sid = Crc32(Fmt("%u_addon_%s_%d", vid, roles[r], salt)) & 0x7FFFFFFF;
                auto e = inUse.find(sid);
                if (e == inUse.end() || *e->second == withNul) {
                    ids[r] = sid;
                    break;
                }
            }
        WrU32(entry, 8, ids[0]);
        WrU32(entry, 16, ids[1]);
        for (auto& t : lang_)
            for (u32 sid : ids)
                t.Set(sid, text);
    }
    if (!SetManufacturer(spec, entry, res, &why))
        return fail(why);
    for (const auto& [at, value] : car.entry)
        WrU32(entry, at, value);
    const std::vector<Bytes> kitEntries = AddKits(spec, car, entry, sculpt);
    WrU32(entry, 4, kitEntries.empty() && sculpt.zones.empty() ? 0 : vid);
    AddPaints(spec, car, entry, res);
    AddParts(spec, car, res);
    AddZones(spec, vid, sculpt, res);

    // use custom jack spots if it has them, otherwise take one of the donor's and point it at the addon
    Resource* js = gameplay_.Find(kJackSpotsRes);
    Bytes jb = js->Block(0);
    const u32 n = RdU16(jb, 0x14), spotTable = RdU32(jb, 0x10);
    std::vector<u32> donorSpots;
    for (u32 k = 0; k < n; ++k) {
        const u32 off = RdU32(jb, spotTable + 4 * k);
        if (RdU32(jb, off + 36) == donor)
            donorSpots.push_back(k);
    }
    // the paint on the donor's first spot, for new spots that don't pick one
    u32 usualPaint = 0;
    if (!donorSpots.empty()) {
        usualPaint = RdU32(jb, RdU32(jb, spotTable + 4 * donorSpots.front()) + 16);
        auto m = car.numbers.find(Id(0x01000000, usualPaint));
        if (m != car.numbers.end())
            usualPaint = Low(m->second);
    }
    AddSpots(spec, vid, car.paints, usualPaint, res);
    if (res.newSpots) {
        if (spec.jackSpot > 0)
            Log("    JackSpot = %d got ignored, since this car has custom jack spots. Car %u keeps all of its spots", spec.jackSpot, donor);
    } else if (spec.jackSpot >= 0) {
        const size_t pick = spec.jackSpot == 0 ? 0 : static_cast<size_t>(spec.jackSpot - 1);
        if (pick < donorSpots.size()) {
            const u32 rec = donorSpots[pick];
            const u32 off = RdU32(jb, spotTable + 4 * rec);
            WrU32(jb, off + 36, vid);
            // the spot also names the parked car's color set, which might have a new number now
            for (int word = 3; word <= 10; ++word) {
                if (word == 9)
                    continue;
                auto m = car.numbers.find(Id(0x01000000, RdU32(jb, off + 4 * word)));
                if (m != car.numbers.end())
                    WrU32(jb, off + 4 * word, Low(m->second));
            }
            js->SetBlock(0, std::move(jb));
            res.jackSpotRecord = static_cast<int>(rec);
        } else {
            Log("    all of car %u's jack spots are taken, so this car isn't parked anywhere", donor);
        }
    }

    // copy the entry of the car whose races it gets, in every list that one's in. These get written with the gameplay file
    std::map<u32, std::vector<Bytes>> raceAdds;
    const auto copyRaces = [&](u32 from) {
        if (const Resource* lists = gameplay_.Find(kRaceListsRes)) {
            const Bytes& lb = lists->Block(0);
            for (u32 at : RaceListOffsets(lb)) {
                const auto es = RaceEntries(lb, at);
                bool listed = false;
                for (const auto& e : es)
                    listed = listed || RdU32(e, 0x0C) == vid;
                if (listed)
                    continue;
                for (auto e : es)
                    if (RdU32(e, 0x0C) == from) {
                        WrU32(e, 0x0C, vid);
                        raceAdds[at].push_back(std::move(e));
                    }
            }
        }
    };
    res.racesOf = spec.racesOf ? spec.racesOf : donor;
    if (spec.races)
        copyRaces(res.racesOf);
    if (raceAdds.empty() && spec.races && res.racesOf != donor) {
        Log("    Races = %u: there's no vanilla car with that number that has races, so it gets the original car's", res.racesOf);
        copyRaces(res.racesOf = donor);
    }
    res.races = static_cast<int>(raceAdds.size());

    pending_.push_back(entry);
    for (Bytes e : kitEntries) {
        WrU32(e, kEntryPaints, RdU32(entry, kEntryPaints));
        pending_.push_back(std::move(e));   // has to be right after its car, that's where the game looks for a livery
    }
    for (auto& [at, es] : raceAdds)
        for (auto& e : es)
            raceAdds_[at].push_back(std::move(e));
    res.ok = true;
    res.vehicleId = vid;
    res.renumbered = static_cast<int>(car.numbers.size());
    return res;
}

u32 AddonBuild::NewText(const std::string& key, const std::string& utf8)
{
    const std::u16string text = Utf8ToUtf16(utf8);
    for (int salt = 0;; ++salt) {
        const u32 id = Crc32(Fmt("%s_%d", key.c_str(), salt)) & 0x7FFFFFFF;
        const bool used = std::any_of(lang_.begin(), lang_.end(), [&](const LangTable& t) { return t.Find(id) != nullptr; });
        if (used)
            continue;
        for (auto& t : lang_)
            t.Set(id, text);
        return id;
    }
}

// one string id for each menu text
u32 AddonBuild::MenuText(const std::string& utf8)
{
    auto it = menuTexts_.find(utf8);
    if (it == menuTexts_.end())
        it = menuTexts_.emplace(utf8, NewText("addon_menu:" + utf8, utf8)).first;
    return it->second;
}

// A picture for the menu, written with the shared files. The same key always gives you the same picture.
u32 AddonBuild::MenuImage(const std::string& key, const std::function<Bytes()>& rgba)
{
    auto it = menuImages_.find(key);
    if (it == menuImages_.end()) {
        MenuPicture p;
        p.id = MakerId(
            key, "picture",
            [&](u32 v) {
                std::error_code ec;
                return !idx_.takenLows.count(v) && !fs::exists(idx_.game / LogoFile(v), ec);
            },
            true);
        idx_.takenLows.insert(p.id);
        p.rgba = rgba();
        it = menuImages_.emplace(key, std::move(p)).first;
    }
    return it->second.id;
}

u32 AddonBuild::PackId(const std::string& key)
{
    if (packIds_.empty())
        for (const PaintGroup& g : ReadPaintGroups(*gameplay_.Find(kPaintPacksRes))) {
            packIds_.insert(g.id);
            for (const PaintPack& p : g.packs)
                packIds_.insert(p.id);
        }
    return MakerId(key, "pack", [&](u32 v) { return !idx_.takenLows.count(v) && packIds_.insert(v).second; });
}

// a menu item's name (in capitals, like the game does it) and its small picture
std::pair<u32, u32> AddonBuild::MenuItem(const std::string& name, const std::string& key, const fs::path& picture, const Bytes& drawn)
{
    Bytes rgba = drawn;
    std::string why;
    if (!picture.empty() && !LogoRgba(picture, rgba, &why, kThumbW, kThumbH)) {
        Log("    %s: %s (it'll have a plain picture)", name.c_str(), why.c_str());
        rgba.clear();
    }
    return {MenuText(Capitals(name)), rgba.empty() ? MenuImage("swatch:kit", [] { return PaintSwatch(0x8A8F96); })
                                         : MenuImage(key, [&] { return rgba; })};
}

// marks the models of the car's parts with the option they're for. AddParts makes the menu groups next
void AddonBuild::MarkParts(const PartLists& parts, u32 slot, Bundle& hi, Bundle& lo, const char* what) const
{
    for (u32 kind = 0; kind < kPartKindCount; ++kind) {
        const u32 group = PartNumber(slot, kind);
        for (size_t option = 0; option < parts[kind].size(); ++option)
            for (const u32 model : parts[kind][option].models) {
                bool found = false;
                for (Bundle* b : {&hi, &lo})
                    for (Resource& r : b->res) {
                        if (r.type != kModelType || Low(r.id) != model || r.Block(0).size() < kModelMark + 2)
                            continue;
                        Bytes body = r.Block(0);
                        WrU16(body, kModelMark, PartMark(group, static_cast<u32>(option)));
                        r.SetBlock(0, std::move(body));
                        found = true;
                    }
                if (!found)
                    Log("    %s \"%s\": %s has no model %02X_%02X_%02X_%02X", kPartKinds[kind].one, parts[kind][option].name.c_str(),
                        what, model & 255, model >> 8 & 255, model >> 16 & 255, model >> 24);
            }
    }
}

void AddonBuild::AddParts(const AddonSpec& spec, const ConvertedCar& car, AddonResult& res)
{
    const u32 vid = car.vehicleId;
    PartLists parts = spec.parts;
    parts[kRims] = RimParts(spec.rims, car);
    for (u32 kind = 0; kind < kPartKindCount; ++kind) {
        if (parts[kind].empty())
            continue;
        AddPartList(vid, kind, PartNumber(car.partSlot, kind), parts[kind]);
        res.parts[kind] = static_cast<int>(parts[kind].size());
    }
}

// the stock rims plus the ones the car got, or nothing if it didn't get any
std::vector<PartSpec> AddonBuild::RimParts(const std::vector<RimSource>& sources, const ConvertedCar& car) const
{
    if (car.rims.empty())
        return {};
    std::vector<PartSpec> out = {{"STOCK", {}, {}, car.rims}};
    for (const RimSource& s : sources)
        if (const auto r = rims_.find(s.file); r != rims_.end())
            out.push_back({s.name, {}, s.picture, r->second.picture});
    return out;
}

// the menu list for one kind of part. The car's models are marked with this number
void AddonBuild::AddPartList(u32 car, u32 kind, u32 number, const std::vector<PartSpec>& parts)
{
    PaintGroup menu;
    menu.id = PartGroupId(car, kind);
    for (const PartSpec& part : parts) {
        PaintPack p;
        const std::string key = Fmt("%u:part%u:%s", car, kind + 1, part.name.c_str());
        // use the same picture on every car with these rims
        const std::string shown = part.drawn.empty() || !part.picture.empty() ? key : Fmt("rims:%08x", Crc32(part.drawn.data(), part.drawn.size()));
        std::tie(p.name, p.image) = MenuItem(part.name, shown, part.picture, part.drawn);
        p.id = PackId(key);
        menu.packs.push_back(p);
    }
    partNumbers_[menu.id] = number;
    paintGroups_.push_back(std::move(menu));
}

// every car in the list that has paints to pick from. Police and traffic cars don't have any
std::vector<StockCar> AddonBuild::StockCars() const
{
    std::map<u32, StockCar> cars;
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 count = RdU32(vl, 4), table = RdU32(vl, 12);
    for (u32 k = 0; k < count; ++k) {
        const u32 at = table + kRecord * k, car = RdU32(vl, at), livery = RdU32(vl, at + 4);
        if (!RdU32(vl, at + kEntryPaints))
            continue;
        StockCar& c = cars[car];
        c.car = car;
        const u32 file = livery ? livery : car;
        const auto here = [&](const char* end) { return fs::exists(idx_.game / Fmt("VEHICLES\\VEH_%u_%s.BNDL", file, end)); };
        if (std::find(c.files.begin(), c.files.end(), file) == c.files.end() && here("HI") && here("LO"))
            c.files.push_back(file);
        if (!c.name.empty() || lang_.empty())
            continue;
        for (const auto& e : lang_.front().entries)
            if (e.first == RdU32(vl, at + 8))
                for (const char16_t ch : e.second)
                    if (ch)
                        c.name += ch < 128 ? static_cast<char>(ch) : '?';
    }
    std::vector<StockCar> out;
    for (auto& [car, c] : cars)
        if (!c.files.empty())   // otherwise it's one that was never bought
            out.push_back(std::move(c));
    return out;
}

bool AddonBuild::ConvertStock(const StockCar& stock, u32 n, const std::vector<RimSource>& rims, const fs::path& outRoot,
                              ConvertedCar& car, std::string* err)
{
    const auto noting = NoteIn(car);
    const u16 mark = PartMark(StockNumber(n), 0);
    std::map<u64, u64> marked;   // the models of the stock rims, by contents. Files of other cars might have the
                                 // unmarked ones
    CarRims sets = RimsOf(rims);
    for (const u32 file : stock.files) {
        const std::string rel[2] = {Fmt("VEHICLES\\VEH_%u_HI.BNDL", file), Fmt("VEHICLES\\VEH_%u_LO.BNDL", file)};
        const u64 specs[2] = {Id(0x01010001, file), Id(0x01020001, file)};
        Bundle b[2];
        std::array<RimFit, 2> fits;
        for (int k = 0; k < 2; ++k) {
            if (!b[k].Load(idx_.game / rel[k], err))
                return false;
            if (sets.sets.empty())
                continue;
            if (!MarkOwnRims(b[k], specs[k], mark, fits[k], err))
                return false;
            std::unordered_map<u64, u64> now;
            for (Resource& r : b[k].res)
                if (r.type == kModelType && r.Block(0).size() >= kModelMark + 2 && RdU16(r.Block(0), kModelMark) == mark) {
                    const u64 old = r.id;
                    const auto [id, fresh] = marked.emplace(Signature(r), 0);
                    if (fresh)
                        id->second = FreshId(old, Fmt("%u:own rims", stock.car));
                    GiveNumber(r, id->second);
                    now[old] = r.id;
                }
            for (Resource& r : b[k].res)
                r.RemapImports(now);
        }
        if (!GiveRims(sets, fits, stock.car, file, mark, b[0], b[1], err))
            return false;
        MarkCars(b[0], b[1], file, stock.car);
        if (car.rims.empty() && !sets.sets.empty())
            car.rims = fits[0].picture;
        for (int k = 0; k < 2; ++k) {
            if (!b[k].Save(outRoot / rel[k]))
                return Fail(err, "cannot write " + rel[k]);
            car.files[rel[k]];
        }
    }
    car.vehicleId = stock.car;
    return true;
}

bool AddonBuild::AddStock(const StockCar& stock, u32 n, const std::vector<RimSource>& rims, const fs::path& outRoot, ConvertedCar& car,
                          std::string* err)
{
    if (n >= kMostStock)
        return Fail(err, Fmt("there's only room for %u of the game's cars", kMostStock));
    if (Fits(car)) {
        Keep(car, 0);
    } else {
        car = {};
        if (!ConvertStock(stock, n, rims, outRoot, car, err)) {
            Log("    no other rims: %s", err->c_str());   // a mod can put any model in the game's files
            car = {};
            if (!ConvertStock(stock, n, {}, outRoot, car, err))
                return false;
        }
    }
    if (const auto parts = RimParts(rims, car); !parts.empty())
        AddPartList(stock.car, kRims, StockNumber(n), parts);
    ++stockCars_;
    return true;
}

AddonBuild::CarSculpt AddonBuild::ReadSculpt(const AddonSpec& spec, u32 vid)
{
    CarSculpt out;
    std::vector<fs::path> carFiles = {spec.hi, spec.lo};
    for (const KitSpec& kit : spec.kits)
        carFiles.insert(carFiles.end(), {kit.hi, kit.lo});
    std::vector<std::pair<std::string, u32>> zones;   // in menu order: the ones from addon.ini, then the rest
    std::set<std::string> made, listed;
    for (const fs::path& car : carFiles) {
        std::error_code ec;
        const fs::path path = SculptPath(car);
        if (out.files.count(car) || !fs::exists(path, ec))
            continue;
        SculptFile file;
        std::string why;
        if (!file.Load(path, &why)) {
            Log("    Autosculpt: %s left out: %s", path.u8string().c_str(), why.c_str());
            continue;
        }
        for (const std::string& zone : file.zones)
            if (made.insert(Lower(zone)).second)
                zones.push_back({zone, 0});
        out.files.emplace(car, std::move(file));
    }
    std::vector<std::pair<std::string, u32>> order;
    for (const auto& z : spec.zones)
        if (!made.count(Lower(z.first)))
            Log("    Autosculpt: there's no zone called \"%s\" in any .sculpt file", z.first.c_str());
        else if (listed.insert(Lower(z.first)).second)
            order.push_back(z);
    for (const auto& z : zones)
        if (listed.insert(Lower(z.first)).second)
            order.push_back(z);
    if (order.size() >= kMaxPacks)
        Log("    Autosculpt: the menu only has room for the first %d zones", static_cast<int>(kMaxPacks) - 1);
    for (const auto& [name, start] : order) {
        out.zones[Lower(name)] = static_cast<u32>(sculpt_.zones.size());
        SculptZone z;
        z.pack = PackId(Fmt("%u:zone:%s", vid, Lower(name).c_str()));
        z.car = vid;
        z.start = start;
        sculpt_.zones.push_back(std::move(z));
    }
    return out;
}

void AddonBuild::MarkZones(const CarSculpt& sculpt, const fs::path& file, Bundle& car, u32 vehicle, u32 vid)
{
    const auto it = sculpt.files.find(file);
    if (it == sculpt.files.end())
        return;
    std::vector<u32> zones;
    for (const std::string& name : it->second.zones)
        zones.push_back(sculpt.zones.at(Lower(name)));
    const int n = MarkSculpt(car, it->second, vehicle, vid, zones, sculpt_);
    Log("    Autosculpt: %s: %d mesh(es), %d zone(s)", file.filename().u8string().c_str(), n, static_cast<int>(zones.size()));
}

// the menu list of the car's zones, plus the row that closes the page
void AddonBuild::AddZones(const AddonSpec& spec, u32 vid, const CarSculpt& sculpt, AddonResult& res)
{
    if (sculpt.zones.empty())
        return;
    const u32 plain = MenuImage("swatch:kit", [] { return PaintSwatch(0x8A8F96); });   // these rows don't show a picture
    std::map<u32, std::string> names;   // by their place in the table, which is also the menu order
    for (const auto& [car, file] : sculpt.files)
        for (const std::string& name : file.zones)
            names.emplace(sculpt.zones.at(Lower(name)), name);
    for (const auto& z : spec.zones)    // spelled the way addon.ini has them
        if (const auto it = sculpt.zones.find(Lower(z.first)); it != sculpt.zones.end())
            names[it->second] = z.first;
    PaintGroup menu;
    menu.id = SculptGroupId(vid);
    const auto add = [&](u32 id, const std::string& name) {
        PaintPack p;
        p.id = id;
        p.name = MenuText(name);
        p.image = plain;
        menu.packs.push_back(p);
    };
    for (const auto& [at, name] : names)
        if (menu.packs.size() + 1 < kMaxPacks)
            add(sculpt_.zones[at].pack, Capitals(name));
    res.zones = static_cast<int>(menu.packs.size());
    add(PackId(Fmt("%u:sculpted", vid)), "DONE");
    paintGroups_.push_back(std::move(menu));
}

// the picture of a car's manufacturer, or 0 if it doesn't have one
u32 AddonBuild::MakerLogo(u32 car) const
{
    const Bytes& vl = vehicleList_.Find(kVehicleListRes)->Block(0);
    const u32 count = RdU32(vl, 4), table = RdU32(vl, 12), makers = RdU32(vl, 8), off = RdU32(vl, 16);
    u32 key = 0;
    for (u32 k = 0; k < count && !key; ++k)
        if (RdU32(vl, table + kRecord * k) == car)
            key = RdU32(vl, table + kRecord * k + 20);
    for (const Bytes& entry : pending_)
        if (RdU32(entry, 0) == car)
            key = RdU32(entry, 20);
    for (u32 k = 0; k < makers && off + kMakerRecord * (k + 1) <= vl.size(); ++k)
        if (RdU32(vl, off + kMakerRecord * k) == key)
            return RdU32(vl, off + kMakerRecord * k + 12);
    for (const NewMaker& m : makers_)
        if (m.rec[0] == key)
            return m.rec[3];
    return 0;
}

bool AddonBuild::CopySound(const fs::path& car, const fs::path& to, std::string* err)
{
    Bundle b;
    if (!b.Load(car, err))
        return false;
    if (!KeepSound(b, err))
        return false;
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    return b.Save(to) || Fail(err, "cannot write " + to.u8string());
}

u32 AddonBuild::MakeSound(const AddonSpec& spec, const fs::path& outRoot, std::string* err)
{
    Bundle hi, lo;
    const std::string car = Fmt("VEHICLES\\VEH_%u_", spec.donor);
    if (!hi.Load(idx_.game / (car + "HI.BNDL"), err) || !lo.Load(idx_.game / (car + "LO.BNDL"), err))
        return 0;
    if (!ApplySounds(spec, hi, lo, true)) {
        Fail(err, "its files don't work");
        return 0;
    }
    const u32 number = FreeNumber(spec.folder);
    Numbering numbers;
    int textIds = 0;
    if (!Renumber(hi, lo, spec.donor, number, 0x00C00000 + ((Crc32(Lower(spec.folder)) >> 8) % 0x200000 & ~0x3Fu), nullptr, numbers,
                  textIds, err))
        return 0;
    usedVehicleIds_.insert(number);
    if (!KeepSound(hi, err))
        return 0;
    std::error_code ec;
    fs::create_directories(outRoot / "VEHICLES", ec);
    if (!hi.Save(outRoot / SoundFile(number))) {
        Fail(err, "couldn't write its file");
        return 0;
    }
    return number;
}

// the lists on the TUNING pages, which are the same for every car
void AddonBuild::AddTuning()
{
    const u32 plain = MenuImage("swatch:kit", [] { return PaintSwatch(0x8A8F96); });   // these rows don't show a picture
    const auto add = [&](u32 menu, const auto& sliders) {
        PaintGroup g;
        g.id = menu;
        const auto row = [&](const std::string& key, const char* name) {
            PaintPack p;
            p.id = PackId(Fmt("tune:%u:%s", menu, key.c_str()));
            p.name = MenuText(name);
            p.image = plain;
            g.packs.push_back(p);
        };
        for (const TuneSlider& s : sliders)
            row(s.name, s.name);
        row("stock", "BACK TO STOCK");
        row("done", "DONE");
        paintGroups_.push_back(std::move(g));
    };
    add(kStanceMenu, kStanceSet);
    add(kNoteMenu, kNoteSet);

    PaintGroup g;
    g.id = kSoundMenu;
    const auto sound = [&](const SoundChoice& s) {
        if (g.packs.size() == kMaxPacks)
            return;
        PaintPack p;
        p.livery = s.whose;
        p.id = PackId(Fmt("tune:sound:%u", s.whose));
        std::tie(p.name, p.image) = MenuItem(s.name, Fmt("sound:%u", s.whose), s.picture, SpeakerPicture());
        if (const u32 logo = s.picture.empty() && s.whose ? MakerLogo(s.whose) : 0)
            p.image = logo;
        g.packs.push_back(p);
    };
    sound({"STOCK"});
    for (const SoundChoice& s : sounds_)
        sound(s);
    paintGroups_.push_back(std::move(g));
}

// lets the plugin recognize an addon car's files while the game is running. TUNING needs that
void AddonBuild::MarkCars(Bundle& hi, Bundle& lo, u32 file, u32 vid) const
{
    std::string why;
    if (!MarkCar(hi, Id(0x01010001, file), vid, &why) || !MarkCar(lo, Id(0x01020001, file), vid, &why))
        Log("    TUNING won't do anything for car file %u: %s", file, why.c_str());
}

// Converts the addon's bodykits. Each one is a full pair of car files that the game swaps in, the same way it does
// liveries on the Heroes cars. A kit that doesn't work gets skipped.
void AddonBuild::ConvertKits(const AddonSpec& spec, u32 vid, const Numbering& numbers, const Bundle& carHi, const Bundle& carLo,
                             const CarSculpt& sculpt, CarRims& rims, const fs::path& outRoot, ConvertedCar& car)
{
    for (u32 k = 0; k < spec.kits.size(); ++k) {
        const KitSpec& kit = spec.kits[k];
        std::string why;
        auto add = [&]() {
            Bundle hi, lo;
            const u32 donor = spec.donor;
            if (!hi.Load(kit.hi, &why) || !lo.Load(kit.lo, &why))
                return false;
            if (!hi.Find(Id(0x01010001, donor)) || !lo.Find(Id(0x01020001, donor)) || !hi.Find(Id(0x01000000, donor)) ||
                !lo.Find(Id(0x01000000, donor))) {
                why = Fmt("part of car %u is missing from its files", donor);
                return false;
            }
            const std::string key = spec.folder + "\\kits\\" + kit.name;
            const u32 number = FreeNumber(key);
            ApplySounds(spec, hi, lo, false);
            if (!car.callouts.empty())
                ApplyCallouts(car.callouts, hi, lo, car.vocabularies);
            MarkParts(spec.parts, car.partSlot, hi, lo, kit.name.c_str());
            std::array<RimFit, 2> fits;
            CarRims none, *kitRims = &rims;
            const u16 rimMark = PartMark(PartNumber(car.partSlot, kRims), 0);
            if (!rims.sets.empty() && !(MarkOwnRims(hi, Id(0x01010001, donor), rimMark, fits[0], &why) &&
                                        MarkOwnRims(lo, Id(0x01020001, donor), rimMark, fits[1], &why))) {
                Log("    kit \"%s\": you can't swap its rims: %s", kit.name.c_str(), why.c_str());
                kitRims = &none;
            }
            MarkZones(sculpt, kit.hi, hi, number, vid);
            MarkZones(sculpt, kit.lo, lo, number, vid);
            Numbering own;
            int textIds = 0;
            if (!Renumber(hi, lo, donor, number, 0x00C00000 + ((Crc32(Lower(key)) >> 8) % 0x200000 & ~0x3Fu), &numbers, own,
                          textIds, &why) ||
                !GiveRims(*kitRims, fits, vid, number, rimMark, hi, lo, &why))
                return false;
            MarkCars(hi, lo, number, vid);
            if (!SetLivery(hi, number, vid, number) || !SetLivery(lo, number, vid, number)) {
                why = "unexpected layout of the car's own record";
                return false;
            }
            if (!spec.stats.empty() && fs::exists(spec.stats)) {
                Ini ini;
                std::vector<std::string> changes;
                Bytes scratch(kRecord);   // the car's entry already has these changes
                if (!ini.Load(spec.stats) || !ApplyStatsIni(ini, number, hi, lo, scratch, changes, &why))
                    return false;
            }
            const std::string relHi = Fmt("VEHICLES\\VEH_%u_HI.BNDL", number), relLo = Fmt("VEHICLES\\VEH_%u_LO.BNDL", number);
            if (!hi.Save(outRoot / relHi) || !lo.Save(outRoot / relLo)) {
                why = "couldn't write its files";
                return false;
            }
            int shared = 0;
            for (const auto& r : hi.res)
                shared += !own.renumbered.count(r.id);
            // the menu shows the car's paints, so if a kit is missing one it shows the kit's first paint instead
            size_t missing = 0;
            const auto kitPaints = CarPaints(hi, lo);
            for (const CarPaint& p : CarPaints(carHi, carLo))
                missing += std::none_of(kitPaints.begin(), kitPaints.end(), [&](const CarPaint& kp) { return kp.id == p.id; });
            Log("    kit \"%s\": file number %u, %d of %d resources shared with the car", kit.name.c_str(), number, shared,
                static_cast<int>(hi.res.size()));
            if (missing)
                Log("      %d of the car's paints are missing or different in its files, so those show up as its first paint",
                    static_cast<int>(missing));
            usedVehicleIds_.insert(number);
            car.files[relHi];
            car.files[relLo];
            car.kits.push_back({k, number});
            return true;
        };
        if (car.kits.size() + 1 == kMaxPacks) {
            Log("    kit %s left out: the menu has room for %d", kit.name.c_str(), static_cast<int>(kMaxPacks) - 1);
            break;
        }
        if (!add())
            Log("    kit \"%s\" left out: %s", kit.name.c_str(), why.c_str());
    }
}

// the menu list of the car's bodykits. Returns their car list entries
std::vector<Bytes> AddonBuild::AddKits(const AddonSpec& spec, const ConvertedCar& car, const Bytes& entry, const CarSculpt& sculpt)
{
    std::vector<Bytes> entries;
    if (car.kits.empty() && sculpt.zones.empty())
        return entries;
    PaintGroup menu;
    menu.id = car.vehicleId;   // this is where the plugin looks for the car's kits
    auto addToMenu = [&](const std::string& name, u32 livery, const fs::path& picture) {
        PaintPack p;
        p.livery = livery;
        std::tie(p.name, p.image) = MenuItem(name, Fmt("kit:%u", livery), picture);
        p.id = PackId(Fmt("%u:kit:%u", car.vehicleId, livery));
        menu.packs.push_back(p);
    };
    addToMenu("STOCK", car.vehicleId, spec.stockPicture);
    for (const auto& [k, number] : car.kits) {
        addToMenu(spec.kits.at(k).name, number, spec.kits[k].picture);
        entries.push_back(entry);
        WrU32(entries.back(), 4, number);
    }
    paintGroups_.push_back(std::move(menu));
    return entries;
}

// The car's paints for the menu. Paints from the game keep the game's name and picture, and anything else gets a
// swatch and a name based on its color.
void AddonBuild::AddPaints(const AddonSpec& spec, const ConvertedCar& car, Bytes& entry, AddonResult& res)
{
    const u32 vid = car.vehicleId;
    std::unordered_map<u32, PaintPack> stock;   // by paint
    const u32 donorGroup = RdU32(entry, kEntryPaints);
    const auto groups = ReadPaintGroups(*gameplay_.Find(kPaintPacksRes));
    for (const bool donors : {true, false})   // check the original car's packs first, then any other car's
        for (const PaintGroup& g : groups)
            if ((g.id == donorGroup) == donors)
                for (const PaintPack& p : g.packs)
                    if (p.paint && !p.livery && !car.numbers.count(Id(0x01000000, p.paint)))
                        stock.emplace(p.paint, p);
    PaintGroup menu;
    menu.id = PackId(Fmt("%u:paints", vid));
    std::map<std::string, int> uses;
    int number = 0;
    std::string list;   // the numbers people use for [Paint] and a spot's Colour
    for (const CarPaint& paint : car.paints) {
        ++number;
        list += Fmt("%s%d = #%06X", list.empty() ? "" : ", ", number, paint.rgb);
        if (menu.packs.size() == kMaxPacks)
            break;
        PaintPack p;
        p.paint = paint.id;
        p.id = PackId(Fmt("%u:paint:%d", vid, number));
        if (auto s = stock.find(paint.id); s != stock.end()) {
            p.name = s->second.name;
            p.image = s->second.image;
        } else {
            std::string name = ColourName(paint.rgb);
            if (const int n = ++uses[name]; n > 1)
                name += Fmt(" %d", n);
            p.name = MenuText(name);
            p.image = MenuImage(Fmt("swatch:%06x", paint.rgb), [&] { return PaintSwatch(paint.rgb); });
        }
        if (auto own = spec.paintNames.find(number); own != spec.paintNames.end())
            p.name = MenuText(own->second);
        menu.packs.push_back(p);
    }
    res.paints = static_cast<int>(menu.packs.size());
    if (menu.packs.empty())
        return;
    Log("    paints: %s", list.c_str());
    WrU32(entry, kEntryPaints, menu.id);
    paintGroups_.push_back(std::move(menu));
}

// adds the car's custom jack spots. If one doesn't work it gets skipped, but the car still works
void AddonBuild::AddSpots(const AddonSpec& spec, u32 vid, const std::vector<CarPaint>& carPaints, u32 usualPaint, AddonResult& res)
{
    if (spec.spots.empty())
        return;
    std::string why;
    if (!world_) {
        auto w = std::make_unique<WorldSpots>();
        if (!w->Load(worldFile_, gameplay_.Find(kJackSpotsRes)->Block(0), &why)) {
            Log("    no new jack spots: %s: %s", WorldSpots::kTriggers, why.c_str());
            return;
        }
        w->SetLimit(spotLimit_);
        world_ = std::move(w);
    }
    std::vector<u32> paints;
    for (const CarPaint& p : carPaints)
        paints.push_back(p.id);
    if (paints.empty()) {
        Log("    no new jack spots: there's no paint in the car's files");
        return;
    }
    const u32 usual = std::find(paints.begin(), paints.end(), usualPaint) != paints.end() ? usualPaint : paints.front();
    for (const SpotSpec& s : spec.spots) {
        if (s.colour < 0 || s.colour > static_cast<int>(paints.size())) {
            Log("    [Spot%d] left out: Colour = %d, but the car has %d paints", s.number, s.colour, static_cast<int>(paints.size()));
            continue;
        }
        if (!world_->Add(s, vid, s.colour ? paints[s.colour - 1] : usual, &why)) {
            Log("    [Spot%d] left out: %s", s.number, why.c_str());
            continue;
        }
        if (!s.place.empty())
            world_->SetLastPlace(NewText(Fmt("%u_spot%d_place", vid, s.number), s.place));
        ++res.newSpots;
    }
}

// Adds the menu pages to both files or to neither. If another mod changed the menu's layout, we leave it alone.
bool AddonBuild::SaveMenu(const fs::path& outRoot, std::vector<std::string>* written, std::string* err)
{
    // the game puts these marks around its page names
    const char *const kMark = "\xEF\x80\x80", *const kMarkEnd = "\xEF\x80\x81";
    CustomizeTexts texts;
    const auto name = [&](std::string s) {
        for (char& c : s)
            c = static_cast<char>(std::toupper(static_cast<u8>(c)));
        return MenuText(kMark + s + kMarkEnd);
    };
    texts.bodykit = name("bodykit");
    texts.bodykits = name("bodykits");
    for (u32 k = 0; k < kPartKindCount; ++k) {
        texts.part[k] = name(kPartKinds[k].one);
        texts.parts[k] = name(kPartKinds[k].section);
    }
    texts.body = name("body parts");
    texts.sculpt = name("autosculpt");
    texts.tune = name("tuning");
    texts.stance = name("stance");
    texts.sound = name("engine sound");
    texts.note = name("exhaust note");
    texts.locked = MenuText("You can't change bodykits, parts or paint during an event or a pursuit.");
    texts.noPublic = MenuText("Switch to a vanilla car before joining pubs.");
    std::error_code ec;
    const auto save = [&](const Bundle& bundle, const std::string& rel) {
        fs::create_directories((outRoot / rel).parent_path(), ec);
        if (!bundle.Save(outRoot / rel)) {
            if (err)
                *err = "cannot write " + rel;
            return false;
        }
        if (written)
            written->push_back(rel);
        return true;
    };
    Bundle freeRoam, states;
    std::string why;
    if (!freeRoam.Load(menuScreens_[0], &why) || !states.Load(menuStates_, &why) ||
        !AddCustomizePages(freeRoam, kFreeRoamScreen, freeRoam, texts, &why) || !AddCustomizeStates(states, &why)) {
        Log("  no BODYKIT, parts and PAINT in Customize Car: %s", why.c_str());
        return true;
    }
    if (!save(freeRoam, ScreenFile(kFreeRoamScreen)) || !save(states, kGameModes))
        return false;
    for (size_t k = 1; k < kCustomizeScreens.size(); ++k) {
        Bundle screen;
        if (!screen.Load(menuScreens_[k], &why) || !AddCustomizePages(screen, kCustomizeScreens[k], freeRoam, texts, &why))
            Log("  no BODYKIT and parts in this online menu: %s", why.c_str());
        else if (!save(screen, ScreenFile(kCustomizeScreens[k])))
            return false;
    }
    return true;
}

bool AddonBuild::WriteShared(const fs::path& outRoot, std::vector<std::string>* written, std::string* err)
{
    Resource* vr = vehicleList_.Find(kVehicleListRes);
    const Bytes& body = vr->Block(0);
    const u32 ver = RdU32(body, 0), count = RdU32(body, 4), makerCount = RdU32(body, 8), table = RdU32(body, 12),
              tail = RdU32(body, 16);
    const size_t makersEnd = tail + kMakerRecord * makerCount;
    if (table + count * kRecord != tail || makersEnd > body.size()) {
        if (err)
            *err = "unexpected car list layout";
        return false;
    }
    std::vector<Bytes> records;
    for (u32 i = 0; i < count; ++i)
        records.emplace_back(body.begin() + table + i * kRecord, body.begin() + table + (i + 1) * kRecord);
    for (const auto& p : pending_)
        records.push_back(p);
    std::stable_sort(records.begin(), records.end(), [](const Bytes& a, const Bytes& b) { return RdU32(a, 0) < RdU32(b, 0); });
    Bytes out(body.begin(), body.begin() + table);
    WrU32(out, 0, ver);
    WrU32(out, 4, static_cast<u32>(records.size()));
    WrU32(out, 8, static_cast<u32>(makerCount + makers_.size()));
    WrU32(out, 12, table);
    WrU32(out, 16, static_cast<u32>(tail + kRecord * pending_.size()));
    for (const auto& r : records)
        out.insert(out.end(), r.begin(), r.end());
    // the manufacturers, with the new ones at the end
    out.insert(out.end(), body.begin() + tail, body.begin() + makersEnd);
    for (const auto& m : makers_)
        for (u32 v : m.rec) {
            out.resize(out.size() + 4);
            WrU32(out, out.size() - 4, v);
        }
    out.insert(out.end(), body.begin() + makersEnd, body.end());
    vr->SetBlock(0, std::move(out));

    if (Resource* lists = gameplay_.Find(kRaceListsRes); lists && !ApplyRaceLists(*lists, raceAdds_)) {
        if (err)
            *err = "unexpected layout of the race lists in the gameplay file";
        return false;
    }
    if (!pending_.empty() || stockCars_)
        AddTuning();
    if (!paintGroups_.empty() && !AddPaintGroups(*gameplay_.Find(kPaintPacksRes), paintGroups_)) {
        if (err)
            *err = "unexpected layout of the paint lists in the gameplay file";
        return false;
    }
    const bool newSpots = world_ && world_->Added();
    if (newSpots && !(world_->ApplyRecords(*gameplay_.Find(kJackSpotsRes), err) &&
                      world_->SaveTriggers(outRoot / WorldSpots::kTriggers, err)))
        return false;
    bool ok = vehicleList_.Save(outRoot / kVehicleList) && gameplay_.Save(outRoot / kGameplay);
    if (written) {
        written->push_back(kVehicleList);
        written->push_back(kGameplay);
        if (newSpots)
            written->push_back(WorldSpots::kTriggers);
    }
    if (!rims_.empty()) {
        ok = textures_.Save(outRoot / kTextures) && ok;
        if (written)
            written->push_back(kTextures);
    }
    if (callouts_ && callouts_->Added()) {
        ok = callouts_->Save(outRoot / Callouts::kSpeech) && ok;
        if (written)
            written->push_back(Callouts::kSpeech);
    }
    // pictures use a stock logo's layout, with a new number, size and pixels
    auto picture = [&](u32 id, const Bytes& rgba, int w, int h) {
        Bundle b;
        std::string why;
        if (!b.Load(idx_.game / LogoFile(kLogoTemplate), &why) || b.res.empty()) {
            if (err)
                *err = "picture template " + LogoFile(kLogoTemplate) + ": " + why;
            return false;
        }
        Resource& r = b.res[0];
        Bytes head = r.Block(0);
        WrU16(head, 0x24, static_cast<u16>(w));
        WrU16(head, 0x26, static_cast<u16>(h));
        r.SetBlock(0, std::move(head));
        r.SetBlock(1, Bc3(rgba, w, h));
        r.id = Id(0x01000000, id);
        const std::string rel = LogoFile(id);
        std::error_code ec;
        fs::create_directories((outRoot / rel).parent_path(), ec);
        ok = b.Save(outRoot / rel) && ok;
        if (written)
            written->push_back(rel);
        return true;
    };
    for (const auto& m : makers_) {
        Bytes rgba(static_cast<size_t>(kLogoW) * kLogoH * 4, 0);
        std::string why;
        if (!m.logo.empty() && !LogoRgba(m.logo, rgba, &why)) {
            Log("  logo of %s: %s (left empty)", m.name.c_str(), why.c_str());
            rgba.assign(static_cast<size_t>(kLogoW) * kLogoH * 4, 0);
        }
        if (!picture(m.rec[3], rgba, kLogoW, kLogoH))
            return false;
        Log("  new manufacturer %s: key %08x, logo %s%s", m.name.c_str(), m.rec[0], LogoFile(m.rec[3]).c_str(),
            m.logo.empty() ? " (empty: no logo picture)" : "");
    }
    for (const auto& [key, p] : menuImages_)
        if (!picture(p.id, p.rgba, kThumbW, kThumbH))
            return false;
    if (!menuStates_.empty() && !paintGroups_.empty() && !SaveMenu(outRoot, written, err))
        return false;
    for (size_t k = 0; k < lang_.size(); ++k) {
        langBundles_[k].res[0].SetBlock(0, lang_[k].Build());
        ok = langBundles_[k].Save(outRoot / LanguageFile(static_cast<int>(k) + 1)) && ok;
        if (written)
            written->push_back(LanguageFile(static_cast<int>(k) + 1));
    }
    if (!ok && err)
        *err = "couldn't write the merged files";
    return ok;
}
