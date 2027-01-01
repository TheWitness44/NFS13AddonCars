#include "loader.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "convert.hpp"
#include "custmenu.hpp"
#include "dropin.hpp"
#include "enginesound.hpp"
#include "induction.hpp"
#include "modmenu.hpp"
#include "soundlist.hpp"
#include "soundswap.hpp"

constexpr u32 kSoundDonor = 122773;   // the SLS AMG, which we use for everything else in a sound folder's car

const char* kAddonCarsVersion = "1.28.0";
// The last version that changed what's in a converted car. Updates keep any car converted since then. tests\format
// fails when this has to go up.
constexpr const char* kCarsSince = "1.22.1";

namespace {

// kits\<name>\ in a car's folder, which is a bodykit for it
struct FoundKit {
    std::string name;
    std::map<u32, fs::path> his, los;
    std::string problem;
    fs::path picture;
};

using RimList = std::map<std::string, RimSource>;   // by lower case name

struct Found {
    std::string folder;
    fs::path dir, hi, lo, ini, stats, logo;
    std::vector<fs::path> sounds;   // the engine sounds from its "sound" folder
    std::vector<fs::path> whines;   // and the ones for the turbo, supercharger and blow-offs
    std::map<std::string, FoundKit> kits;   // by lower case name
    std::array<std::map<std::string, fs::path>, kPartKindCount> partPictures;   // spoilers\<name>.png and so on, by kind
                                                                                // and lower case name
    RimList ownRims;                        // from its "rims" folder
    std::vector<RimSource> rims;            // all the rims you can pick on it
    fs::path stockPicture;                  // kits\stock.png, the menu's picture for the car without a bodykit
    u32 donor = 0;
    bool stockLo = false;   // the mod doesn't have an LO file, so we use the original car's
};

bool IsPicture(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".tga" || ext == ".bmp"; }

// Splits a file's path from the car's folder into steps. k is which one is the folder with this name. False if none
// of them are.
bool Inside(const fs::path& dir, const fs::path& p, const char* folder, std::vector<fs::path>& parts, size_t& k)
{
    parts.clear();
    for (const auto& part : p.lexically_relative(dir))
        parts.push_back(part);
    k = 0;
    while (k < parts.size() && Lower(NameOf(parts[k])) != folder)
        ++k;
    return k + 1 < parts.size();
}

// Adds a file from a rims folder: rims\<name>\...\VEH_<number>_HI.BNDL, with rims\<name>.png or a preview.png next to
// the car file for the menu. False if it's not in one.
bool AddRimFile(RimList& rims, const fs::path& dir, const fs::path& p)
{
    std::vector<fs::path> parts;
    size_t k;
    if (!Inside(dir, p, "rims", parts, k))
        return false;
    const bool picture = IsPicture(Lower(p.extension().u8string()));
    if (k + 2 == parts.size()) {
        if (picture)
            rims[Lower(p.stem().u8string())].picture = p;
        return true;
    }
    RimSource& rim = rims[Lower(NameOf(parts[k + 1]))];
    if (const u32 car = DonorOf(p, "_HI.BNDL")) {
        if (const std::string why = BundleProblem(p); !why.empty()) {
            Log("  rims \"%s\": %s is %s", NameOf(parts[k + 1]).c_str(), NameOf(p).c_str(), why.c_str());
        } else if (rim.file.empty() || p < rim.file) {
            rim.name = NameOf(parts[k + 1]);
            rim.file = p;
            rim.car = car;
        }
    } else if (picture && Lower(p.stem().u8string()) == "preview" && rim.picture.empty()) {
        rim.picture = p;
    }
    return true;
}

// the rims from the game's cars that you can put on any car. If the game doesn't have one (because it's DLC), it's
// left out
RimList GameRims(const fs::path& game)
{
    constexpr std::pair<u32, const char*> kCars[] = {
        {1085698, "4C CONCEPT"}, {1085830, "918 CONCEPT"}, {589261, "AGERA R"},     {392074, "AVENTADOR"},
        {1160025, "BAC MONO"},   {122701, "CORVETTE ZR1"}, {2196529, "DB5"},        {122757, "GRANTURISMO"},
        {435169, "GT-R EGOIST"}, {535435, "HUAYRA"},       {393276, "M3 GTR"},      {2076524, "SKYLINE GT-R"},
    };
    RimList out;
    std::error_code ec;
    for (const auto& [car, name] : kCars)
        if (const fs::path p = game / "VEHICLES" / Fmt("VEH_%u_HI.BNDL", car); fs::exists(p, ec))
            out[Lower(name)] = {name, p, car, {}};
    return out;
}

RimList SharedRims(const fs::path& addons)
{
    RimList out;
    std::error_code ec;
    const fs::path dir = addons / "_parts";
    for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec)
            break;
        if (it->is_regular_file())
            AddRimFile(out, dir, it->path());
    }
    return out;
}

// The rims you can pick on a car: the ones in its folder, the ones for every car, then the game's. If two have the
// same name, the first one wins.
std::vector<RimSource> ChooseRims(const Found& car, const RimList& shared, const RimList& game)
{
    Ini ini;
    ini.Load(car.ini);
    const std::string offer = Lower(ini.Get("Rims", "Offer", "all"));
    std::vector<RimSource> out;
    if (offer == "none")
        return out;
    std::set<std::string> names = {"stock"};
    for (const RimList* list : {&car.ownRims, &shared, &game})
        for (const auto& [key, rim] : *list) {
            if (rim.file.empty() || (list != &car.ownRims && offer == "own") || !names.insert(key).second)
                continue;
            if (out.size() + 1 == kMaxOptions) {
                Log("  %s: rims \"%s\" left out: a car can only have %d", car.folder.c_str(), rim.name.c_str(), static_cast<int>(kMaxOptions) - 1);
                continue;
            }
            out.push_back(rim);
        }
    return out;
}

// for a vanilla car: everything except the rims it already has
std::vector<RimSource> StockRims(const StockCar& car, const RimList& shared, const RimList& game)
{
    Found f;
    f.folder = car.name;
    std::vector<RimSource> out = ChooseRims(f, shared, game);
    out.erase(std::remove_if(out.begin(), out.end(), [&](const RimSource& r) {
        const auto own = game.find(Lower(r.name));
        return r.car == car.car && own != game.end() && own->second.file == r.file;
    }), out.end());
    return out;
}

// adds a file from a car's kits folder, false if it's not in one
bool AddKitFile(Found& f, const fs::path& p)
{
    std::vector<fs::path> parts;
    size_t k;
    if (!Inside(f.dir, p, "kits", parts, k))
        return false;
    const std::string stem = Lower(p.stem().u8string()), ext = Lower(p.extension().u8string());
    if (k + 2 == parts.size()) {   // right inside kits
        if (stem == "stock" && IsPicture(ext) && f.stockPicture.empty())
            f.stockPicture = p;
        return true;
    }
    FoundKit& kit = f.kits[Lower(NameOf(parts[k + 1]))];
    kit.name = NameOf(parts[k + 1]);
    const u32 hiId = DonorOf(p, "_HI.BNDL"), loId = DonorOf(p, "_LO.BNDL");
    if (hiId || loId) {
        const std::string why = BundleProblem(p);
        if (!why.empty())
            kit.problem = NameOf(p) + " is " + why;
        else
            (hiId ? kit.his : kit.los).emplace(hiId ? hiId : loId, p);
    } else if (stem == "preview" && IsPicture(ext) && kit.picture.empty()) {
        kit.picture = p;
    }
    return true;
}

// explains why a folder has no usable car, based on what's in it
std::string WhyNoCar(const std::vector<std::string>& problems, const CarPaths& his, const CarPaths& los,
                     const std::vector<std::string>& archives, bool mw2005,
                     const std::vector<std::string>& names)
{
    if (!problems.empty()) {
        std::string s = problems.front();
        for (size_t k = 1; k < problems.size() && k < 3; ++k)
            s += "; " + problems[k];
        return s;
    }
    if (!his.empty() && !los.empty())
        return Fmt("VEH_%u_HI.BNDL and VEH_%u_LO.BNDL are for different cars", his.begin()->first, los.begin()->first);
    if (!los.empty())
        return Fmt("there's only a VEH_%u_LO.BNDL. The HI file (the car you drive) is missing", los.begin()->first);
    if (!his.empty())
        return Fmt("VEH_%u_HI.BNDL is for a car the game doesn't have", his.begin()->first);
    if (!archives.empty())
        return "it's got a " + archives.front() + " in it. Unpack that into this folder first";
    if (mw2005)
        return "this looks like a car for Need for Speed: Most Wanted (2005) (GEOMETRY.BIN/TEXTURES.BIN); "
               "only Most Wanted (2012) cars (VEH_<number>_HI.BNDL) work here";
    if (names.empty())
        return "the folder is empty";
    std::string s = "there's no VEH_<number>_HI.BNDL in it (it has " + names.front();
    for (size_t k = 1; k < names.size() && k < 5; ++k)
        s += ", " + names[k];
    return s + (names.size() > 5 ? ", ...)" : ")");
}

// says why this version is too old for a car (Requires in addon.ini), empty if it's fine
std::string TooOldFor(const fs::path& addonIni)
{
    Ini ini;
    ini.Load(addonIni);
    const std::string wants = ini.Get("Addon", "Requires");
    std::array<int, 3> need = {}, have = {};
    std::sscanf(wants.c_str(), "%d.%d.%d", &need[0], &need[1], &need[2]);
    std::sscanf(kAddonCarsVersion, "%d.%d.%d", &have[0], &have[1], &have[2]);
    return need > have ? Fmt("it needs NFS13 Add-on Cars %s or newer and you have %s, so update the mod", wants.c_str(), kAddonCarsVersion) : "";
}

std::vector<Found> Scan(const fs::path& addons, const fs::path& game, Problems& skipped)
{
    std::vector<Found> out;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(addons, ec)) {
        if (!d.is_directory())
            continue;
        const std::string name = NameOf(d.path());
        if (name.empty() || name[0] == '_' || name[0] == '.')
            continue;
        Found f;
        f.folder = name;
        f.dir = d.path();
        CarPaths his, los;
        std::vector<std::string> problems, archives, names;
        bool mw2005 = false;
        for (auto it = fs::recursive_directory_iterator(d.path(), ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec)
                break;
            if (!it->is_regular_file())
                continue;
            const auto& p = it->path();
            if (AddKitFile(f, p) || AddRimFile(f.ownRims, f.dir, p))
                continue;
            const std::string fname = NameOf(p), ln = Lower(fname);
            names.push_back(fname);
            const u32 hiId = DonorOf(p, "_HI.BNDL"), loId = DonorOf(p, "_LO.BNDL");
            if (hiId || loId) {
                const std::string why = BundleProblem(p);
                if (!why.empty())
                    problems.push_back(fname + " is " + why);
                else
                    (hiId ? his[hiId] : los[loId]).push_back(p);
            }
            const std::string ext = Lower(p.extension().u8string());
            for (u32 kind = 0; kind < kPartKindCount; ++kind)
                if (Lower(NameOf(p.parent_path())) == kPartKinds[kind].section && IsPicture(ext))
                    f.partPictures[kind].emplace(Lower(p.stem().u8string()), p);
            if (ext == ".zip" || ext == ".rar" || ext == ".7z")
                archives.push_back(fname);
            if (Lower(NameOf(p.parent_path())) == "sound" && (ext == ".wav" || ext == ".gin")) {
                if (IsEngineSoundFile(p))
                    f.sounds.push_back(p);
                else if (IsInductionSoundFile(p))
                    f.whines.push_back(p);
                else
                    Log("  %s: sound\\%s left out. Name it full, part, off or idle, then the revs "
                        "(full_1000-7000.wav, off_2500.wav, idle.wav, full.gin), with engine_ or exhaust_ in front if it's only "
                        "for one of them. Or use turbo.wav, supercharger.wav, blowoff.wav or spool.wav", name.c_str(), fname.c_str());
            }
            if (ln == "geometry.bin" || ln == "textures.bin")
                mw2005 = true;
            if (ln == "addon.ini" && f.ini.empty())
                f.ini = p;
            if (ln == "stats.ini" && f.stats.empty())
                f.stats = p;
            if ((ln == "logo.png" || ln == "logo.jpg" || ln == "logo.tga" || ln == "logo.bmp") && f.logo.empty())
                f.logo = p;
        }
        std::sort(f.sounds.begin(), f.sounds.end());
        std::sort(f.whines.begin(), f.whines.end());
        const std::vector<CarFiles> found = PickCars(his, los, game);
        if (found.empty()) {
            const std::string why = WhyNoCar(problems, his, los, archives, mw2005, names);
            Log("  %s: skipped: %s", name.c_str(), why.c_str());
            skipped.emplace(name, why);
            continue;
        }
        if (const std::string why = TooOldFor(f.ini); !why.empty()) {
            Log("  %s: skipped: %s", name.c_str(), why.c_str());
            skipped.emplace(name, why);
            continue;
        }
        const CarFiles& car = found[0];
        f.donor = car.donor;
        f.hi = car.hi;
        f.lo = car.lo;
        f.stockLo = car.stockLo;
        if (car.versions > 1)
            Log("  %s: it has %d versions of VEH_%u_HI.BNDL, so it uses %s. Delete the others, or put each one in a separate folder",
                name.c_str(), static_cast<int>(car.versions), car.donor, car.hi.lexically_relative(addons).u8string().c_str());
        out.push_back(f);
    }
    std::sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return Lower(a.folder) < Lower(b.folder); });
    return out;
}

std::string Stamp(const fs::path& p)
{
    std::error_code ec;
    if (p.empty() || !fs::exists(p, ec))
        return "-";
    const auto size = fs::file_size(p, ec);
    const auto time = fs::last_write_time(p, ec).time_since_epoch().count();
    return Fmt("%llu:%lld", static_cast<unsigned long long>(size), static_cast<long long>(time));
}

std::string FileCrc(const fs::path& p)
{
    Bytes b;
    if (!ReadWholeFile(p, b))
        return "";
    return Fmt("%zu:%08x", b.size(), Crc32(b.data(), b.size()));
}

u32 ParseNum(const std::string& s)
{
    if (s.empty())
        return 0;
    return static_cast<u32>(std::strtoul(s.c_str(), nullptr, 0));
}

std::vector<std::string> SharedFiles()
{
    std::vector<std::string> v = {AddonBuild::kVehicleList, AddonBuild::kGameplay, AddonBuild::kTextures, WorldSpots::kTriggers, kGameModes,
                                  Callouts::kSpeech};
    for (const u32 screen : kCustomizeScreens)
        v.push_back(ScreenFile(screen));
    for (int k = 1; k <= 14; ++k)
        v.push_back(AddonBuild::LanguageFile(k));
    return v;
}

// reads the [Spot], [Spot2]... sections of an addon.ini, which are custom jack spots
std::vector<SpotSpec> ReadSpots(const Ini& ini)
{
    std::vector<SpotSpec> out;
    std::set<int> used;
    for (const auto& [sec, kvs] : ini.ordered) {
        if (sec.rfind("spot", 0) != 0)
            continue;
        const std::string digits = sec.substr(4);
        SpotSpec s;
        s.number = digits.empty() ? 1 : std::atoi(digits.c_str());
        if (s.number < 1 || digits.find_first_not_of("0123456789 ") != std::string::npos || !used.insert(s.number).second) {
            Log("  [%s] left out: jack spots have to be called [Spot1], [Spot2] and so on", sec.c_str());
            continue;
        }
        if (std::sscanf(ini.Get(sec, "Position").c_str(), " %f , %f , %f", &s.pos[0], &s.pos[1], &s.pos[2]) != 3) {
            Log("  [%s] left out: it needs Position = x, y, z", sec.c_str());
            continue;
        }
        s.heading = static_cast<float>(std::atof(ini.Get(sec, "Heading", "0").c_str()));
        s.pitch = static_cast<float>(std::atof(ini.Get(sec, "Pitch", "0").c_str()));
        s.colour = std::atoi(ini.Get(sec, "Colour", ini.Get(sec, "Color", "0")).c_str());
        s.place = ini.Get(sec, "Place");
        const std::string side = Lower(ini.Get(sec, "SwapOtherSide", "no"));
        s.otherSide = side == "yes" || side == "1" || side == "true" || side == "on";
        out.push_back(s);
    }
    return out;
}

// Reads [Spoilers], [Hoods], [Front Bumpers]... from addon.ini: "Name = models", with the model numbers the way
// Blender shows them (AA_BB_CC_DD). If there's only one line there's nothing to pick.
PartLists ReadParts(const Ini& ini, const decltype(Found::partPictures)& pictures)
{
    PartLists out;
    std::set<u32> used;
    for (const auto& [sec, kvs] : ini.ordered) {
        u32 kind = 0;
        while (kind < kPartKindCount && sec != kPartKinds[kind].section)
            ++kind;
        if (kind == kPartKindCount || kind == kRims)
            continue;
        for (const auto& [name, models] : kvs) {
            if (out[kind].size() == kMaxOptions) {
                Log("  [%s] %s left out: a car can only have %d", sec.c_str(), name.c_str(), static_cast<int>(kMaxOptions));
                continue;
            }
            PartSpec part;
            part.name = name;
            if (const auto p = pictures[kind].find(Lower(name)); p != pictures[kind].end())
                part.picture = p->second;
            for (size_t at = 0; at < models.size();) {
                const size_t end = std::min(models.find(',', at), models.size());
                const std::string text = models.substr(at, end - at);
                at = end + 1;
                if (text.find_first_not_of(" \t") == std::string::npos)
                    continue;
                unsigned b[4];
                char more;
                if (std::sscanf(text.c_str(), " %2x_%2x_%2x_%2x %c", &b[0], &b[1], &b[2], &b[3], &more) != 4)
                    Log("  [%s] %s: \"%s\" isn't a model's ID (AA_BB_CC_DD)", sec.c_str(), name.c_str(), text.c_str());
                else if (const u32 id = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24; used.insert(id).second)
                    part.models.push_back(id);
                else
                    Log("  [%s] %s: a part above it already uses model %s", sec.c_str(), name.c_str(), text.c_str());
            }
            out[kind].push_back(std::move(part));
        }
    }
    for (auto& parts : out)
        if (parts.size() == 1)
            parts.clear();
    return out;
}

// Reads [Autosculpt] from addon.ini: "Zone = percent". That's the menu order for the zones in the car's .sculpt
// files, and where each one starts.
std::vector<std::pair<std::string, u32>> ReadZones(const Ini& ini)
{
    std::vector<std::pair<std::string, u32>> out;
    for (const auto& [sec, kvs] : ini.ordered)
        for (const auto& [name, start] : kvs)
            if (sec == "autosculpt")
                out.push_back({name, (std::min(ParseNum(start), 100u) + kSculptStep / 2) / kSculptStep * kSculptStep});
    return out;
}

// NFS13 Car Performance Mods adds its classes to the Customize Car screens too
bool HavePerformanceMods(const fs::path& game)
{
    std::error_code ec;
    bool asi = false;
    for (const char* sub : {"", "scripts", "plugins", "update"})
        asi = asi || fs::exists(game / sub / "NFS13CarPerformanceMods.asi", ec);
    Ini ini;
    ini.Load(game / "NFS13CarPerformanceMods.ini");
    return asi && ini.Get("Mods", "Enabled", "1") != "0";
}

bool HasModClasses(const fs::path& screen)
{
    Bundle b;
    std::string text;
    if (b.Load(screen))
        for (const auto& r : b.res)
            if (r.type == 0x70 && JsonText(r, text) && text.find("INDUCTION") != std::string::npos)
                return true;
    return false;
}

// reads [Sound] from addon.ini
void ReadSoundKeys(const Ini& ini, AddonSpec& spec)
{
    const auto dB = [&](const char* key) {
        return std::clamp(static_cast<float>(std::atof(ini.Get("Sound", key, "0").c_str())), -24.0f, 12.0f);
    };
    spec.soundVolume = dB("Volume");
    spec.whine.turbo = ini.Get("Sound", "Turbo");
    spec.whine.blowOff = ini.Get("Sound", "BlowOff");
    spec.whine.turboVolume = dB("TurboVolume");
    spec.whine.blowOffVolume = dB("BlowOffVolume");
}

struct Manifest {
    std::string fingerprint;
    std::map<std::string, std::string> files;   // output rel path -> size:crc (or size for car files)
    std::map<std::string, std::string> bases;    // shared rel path -> base file used
    std::map<std::string, std::string> inis;     // car number -> its addon.ini, relative to the addons folder
    std::map<u32, u32> parts;                    // LoaderResult::partNumbers
    std::set<u32> stock;                         // LoaderResult::stock
    bool Load(const fs::path& p)
    {
        Ini ini;
        if (!ini.Load(p))
            return false;
        fingerprint = ini.Get("Manifest", "Fingerprint");
        for (const auto& [sec, kvs] : ini.ordered)
            for (const auto& [k, v] : kvs) {
                if (sec == "files")
                    files[k] = v;
                else if (sec == "bases")
                    bases[k] = v;
                else if (sec == "cars")
                    inis[k] = v;
                else if (sec == "parts")
                    parts[ParseNum(k)] = ParseNum(v);
                else if (sec == "stock")
                    stock.insert(ParseNum(k));
            }
        return true;
    }
    bool Save(const fs::path& p) const
    {
        std::string s = Fmt("; written by NFS13AddonCars %s - do not edit\r\n[Manifest]\r\nFingerprint = %s\r\n\r\n[Files]\r\n",
                            kAddonCarsVersion, fingerprint.c_str());
        for (const auto& [k, v] : files)
            s += k + " = " + v + "\r\n";
        s += "\r\n[Bases]\r\n";
        for (const auto& [k, v] : bases)
            s += k + " = " + v + "\r\n";
        s += "\r\n[Cars]\r\n";
        for (const auto& [k, v] : inis)
            s += k + " = " + v + "\r\n";
        s += "\r\n[Parts]\r\n";
        for (const auto& [group, number] : parts)
            s += Fmt("%u = %u\r\n", group, number);
        s += "\r\n[Stock]\r\n";
        for (const u32 car : stock)
            s += Fmt("%u = 1\r\n", car);
        return WriteWholeFile(p, Bytes(s.begin(), s.end()));
    }
    // tells the game where to find what we converted
    void Files(const fs::path& outRoot, std::vector<std::pair<std::string, fs::path>>& out) const
    {
        for (const auto& [rel, sig] : files)
            out.push_back({rel, outRoot / rel});
    }
    void CarInis(const fs::path& addons, std::map<u32, fs::path>& out) const
    {
        for (const auto& [k, v] : inis)
            out[ParseNum(k)] = addons / fs::u8path(v);
    }
};

// writes what each addon car comes with (ForcedInduction in addon.ini, or else the original car's) for other mods to
// read
void WriteInduction(const fs::path& path, const std::map<u32, Induction>& cars)
{
    std::string s = "; written by NFS13AddonCars - do not edit: each add-on car's own induction\r\n[Induction]\r\n";
    for (const auto& [car, i] : cars)
        s += Fmt("%u = %s\r\n", car, InductionName(i));
    WriteWholeFile(path, Bytes(s.begin(), s.end()));
}

}  // namespace

std::vector<std::string> UnknownKeys(const fs::path& addonIni)
{
    static const std::map<std::string, std::set<std::string>> known = {
        {"addon", {"name", "requires", "vehicleid", "jackspot", "idbase", "manufacturer", "manufacturercountry", "manufacturermovie", "callouts",
                   "races", "forcedinduction"}},
        {"spot", {"position", "heading", "pitch", "colour", "color", "place", "swapotherside"}},
        {"sound", {"volume", "turbo", "turbovolume", "blowoff", "blowoffvolume"}},
        {"rims", {"offer"}},
        {"paint", {}}, {"autosculpt", {}},   // these take any key
    };
    std::vector<std::string> out;
    Ini ini;
    ini.Load(addonIni);
    for (const auto& [sec, kvs] : ini.ordered) {
        const bool part = std::any_of(std::begin(kPartKinds), std::end(kPartKinds), [&, &s = sec](const PartKind& p) { return s == p.section; });
        const auto it = known.find(sec.rfind("spot", 0) == 0 ? "spot" : sec);
        if (it == known.end() && !part)
            out.push_back("[" + sec + "]");
        else if (it != known.end() && !it->second.empty())
            for (const auto& [key, value] : kvs)
                if (!it->second.count(Lower(key)))
                    out.push_back("[" + sec + "] " + key);
    }
    return out;
}

LoaderResult RunAddons(const LoaderOptions& opt)
{
    LoaderResult result;
    std::error_code ec;
    fs::create_directories(opt.addons, ec);
    const fs::path cache = opt.addons / "_cache";
    const fs::path manifestPath = cache / (opt.mergeWithMods ? "manifest.ini" : "manifest_out.ini");
    const fs::path sculptPath = cache / (opt.mergeWithMods ? "sculpt.bin" : "sculpt_out.bin");
    Manifest old;
    old.Load(manifestPath);

    TidyAddons(opt.addons, opt.game, result.problems);
    std::vector<Found> cars = Scan(opt.addons, opt.game, result.problems);
    Log("%d addon folder(s) with a car", static_cast<int>(cars.size()));
    const std::vector<SoundFolder> soundFolders = SoundFolders(opt.addons);
    const RimList sharedRims = SharedRims(opt.addons), gameRims = opt.gameRims ? GameRims(opt.game) : RimList();
    for (Found& c : cars)
        c.rims = ChooseRims(c, sharedRims, gameRims);

    // What the shared files get built on: whatever another mod put in the mods folder, otherwise the game's.
    std::map<std::string, fs::path> bases;
    for (const auto& rel : SharedFiles()) {
        fs::path base = opt.game / rel;
        if (!opt.langBase.empty() && rel.rfind("UI\\LANGUAGE\\", 0) == 0)
            base = opt.langBase / fs::path(rel).filename();
        if (opt.mergeWithMods) {
            const fs::path current = opt.outRoot / rel;
            if (fs::exists(current, ec)) {
                auto mine = old.files.find(rel);
                if (mine != old.files.end() && mine->second == FileCrc(current)) {
                    auto b = old.bases.find(rel);
                    if (b != old.bases.end() && fs::exists(fs::path(b->second), ec))
                        base = fs::path(b->second);
                } else {
                    // it's another mod's file, so keep a copy to build on, because ours replaces it
                    const fs::path stash = cache / "base" / rel;
                    fs::create_directories(stash.parent_path(), ec);
                    fs::copy_file(current, stash, fs::copy_options::overwrite_existing, ec);
                    base = stash;
                    Log("  %s from another mod is the base for the merge", rel.c_str());
                }
            }
        }
        // These screens are from NFS13 Car Performance Mods, but that plugin is gone or turned off, so its classes
        // wouldn't do anything.
        const bool screen = std::any_of(kCustomizeScreens.begin(), kCustomizeScreens.end(), [&](u32 k) { return rel == ScreenFile(k); });
        if (screen && base != opt.game / rel && !HavePerformanceMods(opt.game) && HasModClasses(base)) {
            Log("  %s: NFS13 Car Performance Mods left this here but it's off, so the game's version gets used", rel.c_str());
            base = opt.game / rel;
        }
        bases[rel] = base;
    }

    // Everything the result depends on. If a conversion writes any stats.ini files, this has to be worked out again.
    const auto partOf = [](const Found& c) {
        std::string fp = c.folder + "|" + Stamp(c.hi) + "|" + Stamp(c.lo) + "|" + Stamp(SculptPath(c.hi)) + "|" +
                         Stamp(SculptPath(c.lo)) + "|" + Stamp(c.ini) + "|" + Stamp(c.stats) + "|" + Stamp(c.logo) + "|";
        for (const auto* list : {&c.sounds, &c.whines})
            for (const auto& s : *list)
                fp += NameOf(s) + "@" + Stamp(s) + "|";
        for (const RimSource& r : c.rims)
            fp += r.name + "@" + Stamp(r.file) + "|" + Stamp(r.picture) + "|";
        fp += Stamp(c.stockPicture) + "|";
        for (const auto& pictures : c.partPictures)
            for (const auto& [name, p] : pictures)
                fp += name + "@" + Stamp(p) + "|";
        for (const auto& [key, kit] : c.kits) {
            fp += kit.name + "|" + Stamp(kit.picture) + "|";
            for (const auto* files : {&kit.his, &kit.los})
                for (const auto& [id, p] : *files)
                    fp += Fmt("%u@", id) + Stamp(p) + "|" + Stamp(SculptPath(p)) + "|";
        }
        return fp;
    };
    std::string inputs = opt.outRoot.u8string() + "|";
    for (const auto& [rel, base] : bases)
        inputs += rel + "=" + base.u8string() + "@" + Stamp(base) + "|";
    const std::string common = Fmt("v%s|", kAddonCarsVersion) + inputs, carCommon = Fmt("v%s|", kCarsSince) + inputs;
    auto fingerprintOf = [&]() {
        std::string fp = common + Fmt("%d|%d|%d|", opt.spots, opt.gameSounds, opt.stockCars);
        if (opt.stockCars) {
            for (const RimList* rims : {&sharedRims, &gameRims})
                for (const auto& [name, r] : *rims)
                    fp += name + "@" + Stamp(r.file) + "|" + Stamp(r.picture) + "|";
            std::set<fs::path> files;
            for (const auto& e : fs::directory_iterator(opt.game / "VEHICLES", ec))
                files.insert(e.path());
            for (const fs::path& p : files)
                fp += NameOf(p) + "@" + Stamp(p) + "|";
        }
        for (const SoundFolder& f : soundFolders) {
            fp += f.name + "|" + Stamp(f.ini) + "|" + Stamp(f.picture) + "|";
            for (const auto* list : {&f.engine, &f.whine})
                for (const auto& s : *list)
                    fp += NameOf(s) + "@" + Stamp(s) + "|";
        }
        for (const auto& c : cars)
            fp += partOf(c);
        return Fmt("%08x", Crc32(fp));
    };
    const std::string fingerprint = fingerprintOf();

    bool upToDate = !opt.force && old.fingerprint == fingerprint && !old.files.empty();
    if (upToDate)
        for (const auto& [rel, sig] : old.files) {
            const fs::path p = opt.outRoot / rel;
            if (!fs::exists(p, ec)) {
                upToDate = false;
                break;
            }
            // shared files get checked by content, since another mod could've replaced one
            if (sig.find(':') != std::string::npos && FileCrc(p) != sig) {
                upToDate = false;
                break;
            }
        }
    if (upToDate && (!result.sculpt.Load(sculptPath) || result.sculpt.stamp != fingerprint))
        upToDate = false;
    const bool nothing = cars.empty() && !opt.stockCars;
    if (nothing && old.files.empty())
        upToDate = true;
    if (upToDate) {
        Log("nothing changed since the last launch, so the cars are ready as they are");
        old.Files(opt.outRoot, result.files);
        old.CarInis(opt.addons, result.inis);
        result.partNumbers = old.parts;
        result.stock = old.stock;
        result.ok = true;
        result.cars = static_cast<int>(cars.size());
        return result;
    }

    // undoes the last conversion, but only for files that are still exactly how we left them
    const auto isShared = [](const std::string& sig) { return sig.find(':') != std::string::npos; };
    const auto remove = [&](const std::string& rel, const std::string& sig) {
        const fs::path p = opt.outRoot / rel;
        if (!fs::exists(p, ec))
            return;
        const bool shared = isShared(sig);
        const bool unchanged = shared ? FileCrc(p) == sig : Fmt("%llu", static_cast<unsigned long long>(fs::file_size(p, ec))) == sig;
        if (!unchanged)
            return;
        auto b = old.bases.find(rel);
        if (shared && b != old.bases.end() && fs::path(b->second).string().find("_cache") != std::string::npos &&
            fs::exists(fs::path(b->second), ec))
            fs::copy_file(fs::path(b->second), p, fs::copy_options::overwrite_existing, ec);   // put the other mod's
                                                                                               // file back
        else
            fs::remove(p, ec);
    };
    if (!nothing) {   // so if a conversion doesn't finish, it never looks like it did
        old.fingerprint = "unfinished";
        old.Save(manifestPath);
    }
    // keep the car files until we know which ones we need
    for (const auto& [rel, sig] : old.files)
        if (nothing || isShared(sig))
            remove(rel, sig);
    Manifest now;
    now.fingerprint = fingerprint;   // gets replaced below, once the cars are converted
    const fs::path carCache = cache / "cars";
    if (nothing) {
        fs::remove_all(carCache, ec);
        WriteInduction(cache / "induction.ini", {});
        now.Save(manifestPath);
        Log("no addon cars, so the generated files got removed");
        result.ok = true;
        result.rebuilt = true;
        return result;
    }

    Log("setting up what changed (only happens once after you add or change a car)");
    const auto say = [&](const std::string& what) {
        if (opt.progress)
            opt.progress(what);
    };
    say("Reading the game's files...");
    const auto t0 = std::chrono::steady_clock::now();
    auto ms = [&]() {
        return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    };
    GameIndex index;
    std::string err;
    if (!index.Build(opt.game, opt.force ? fs::path() : cache / "index.bin", &err)) {
        Log("couldn't go through the game's files: %s", err.c_str());
        result.problems.emplace("All addon cars", "the game's files can't be read: " + err);
        return result;
    }
    // ids that other mods use count as taken too, so an addon can't clash with them
    if (opt.mergeWithMods)
        for (auto it = fs::recursive_directory_iterator(opt.outRoot, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec || !it->is_regular_file() || Lower(it->path().extension().string()) != ".bndl")
                continue;
            if (old.files.count(it->path().lexically_relative(opt.outRoot).string()))
                continue;   // it's one of our cars
            std::vector<std::pair<u64, u32>> table;
            if (Bundle::ReadTable(it->path(), table))
                for (const auto& [id, type] : table)
                    index.taken.insert(id);
        }
    Log("  %d stock bundles indexed (%lld ms)", static_cast<int>(index.paths.size()), ms());

    AddonBuild build(index);
    std::vector<fs::path> langs;
    for (int k = 1; k <= 14; ++k)
        langs.push_back(bases[AddonBuild::LanguageFile(k)]);
    if (!build.LoadShared(bases[AddonBuild::kVehicleList], bases[AddonBuild::kGameplay], langs, &err)) {
        Log("couldn't read the files to merge into: %s", err.c_str());
        result.problems.emplace("All addon cars", "the game's files can't be read: " + err);
        return result;
    }
    std::array<fs::path, kCustomizeScreens.size()> screens;
    for (size_t k = 0; k < screens.size(); ++k)
        screens[k] = bases[ScreenFile(kCustomizeScreens[k])];
    build.SetMenu(screens, bases[kGameModes]);
    build.SetWorld(bases[WorldSpots::kTriggers], opt.spots);
    build.SetSpeech(bases[Callouts::kSpeech]);
    std::vector<RimSource> rims;
    for (const Found& c : cars)
        rims.insert(rims.end(), c.rims.begin(), c.rims.end());
    if (opt.stockCars)
        for (const RimList* list : {&sharedRims, &gameRims})
            for (const auto& [name, r] : *list)
                if (!r.file.empty())
                    rims.push_back(r);
    build.LoadRims(bases[AddonBuild::kTextures], rims);
    // reuse cars we already converted, if nothing that went into them changed
    const auto keyOf = [&](const Found& c) { return Fmt("%08x|", Crc32(carCommon + index.signature + partOf(c))) + c.folder; };
    const auto keptAs = [&](const Found& c) { return carCache / Fmt("%08x.bin", Crc32(Lower(c.folder))); };
    int todo = 0;
    const auto load = [&](const fs::path& from, const std::string& key) {
        ConvertedCar car;
        if (!opt.force && car.Load(from) && car.key == key &&
            std::all_of(car.files.begin(), car.files.end(),
                        [&](const auto& f) { return Stamp(opt.outRoot / fs::u8path(f.first)) == f.second; }))
            return car;
        ++todo;
        return ConvertedCar{};
    };
    const auto save = [&](ConvertedCar& car, const fs::path& to, const std::string& key) {
        car.key = key;
        for (auto& [rel, stamp] : car.files)
            stamp = Stamp(opt.outRoot / rel);
        if (!car.Save(to))
            Log("    couldn't write %s", to.u8string().c_str());
    };
    std::vector<ConvertedCar> kept;
    for (const Found& c : cars)
        kept.push_back(load(keptAs(c), keyOf(c)));
    struct Stock {
        StockCar car;
        std::vector<RimSource> rims;
        std::string key;
        fs::path cache;
        ConvertedCar kept;
    };
    std::vector<Stock> stock;
    for (StockCar& c : opt.stockCars ? build.StockCars() : std::vector<StockCar>()) {
        Stock s;
        std::string key = carCommon + index.signature + Fmt("|stock %u|%u|", c.car, static_cast<u32>(stock.size()));
        for (const u32 file : c.files)
            key += Fmt("%u|", file);
        s.rims = StockRims(c, sharedRims, gameRims);
        for (const RimSource& r : s.rims)
            key += r.name + "@" + Stamp(r.file) + "|";
        s.key = Fmt("%08x|", Crc32(key)) + c.name;
        s.cache = carCache / Fmt("stock%u.bin", c.car);
        s.kept = load(s.cache, s.key);
        s.car = std::move(c);
        stock.push_back(std::move(s));
    }
    std::map<u32, Induction> induction;
    std::vector<SoundChoice> sounds;
    int at = 0;
    for (size_t k = 0; k < cars.size(); ++k) {
        Found& c = cars[k];
        if (!kept[k].vehicleId)
            say(Fmt("%s (%d of %d)", c.folder.c_str(), ++at, todo));
        Induction carInduction = StockInduction(c.donor);
        AddonSpec spec;
        spec.folder = c.folder;
        spec.hi = c.hi;
        spec.lo = c.lo;
        spec.donor = c.donor;
        spec.name = c.folder;
        spec.stats = c.stats;
        spec.dir = c.dir;
        spec.sounds = c.sounds;
        spec.whine.files = c.whines;
        if (!c.ini.empty()) {
            Ini ini;
            ini.Load(c.ini);
            for (const std::string& key : UnknownKeys(c.ini))
                Log("  %s: addon.ini: %s isn't something this version knows", c.folder.c_str(), key.c_str());
            if (ini.Has("Addon", "Name"))
                spec.name = ini.Get("Addon", "Name");
            spec.vehicleId = ParseNum(ini.Get("Addon", "VehicleId"));
            spec.spots = ReadSpots(ini);
            spec.parts = ReadParts(ini, c.partPictures);
            spec.zones = ReadZones(ini);
            const std::string js = Lower(ini.Get("Addon", "JackSpot", "auto"));
            spec.jackSpot = js == "auto" || js.empty() ? 0 : js == "none" ? -1 : static_cast<int>(ParseNum(js));
            spec.idBase = ParseNum(ini.Get("Addon", "IdBase"));
            spec.manufacturer = ini.Get("Addon", "Manufacturer");
            spec.country = ini.Get("Addon", "ManufacturerCountry");
            spec.movie = ini.Get("Addon", "ManufacturerMovie");
            spec.makerCallouts = Lower(ini.Get("Addon", "Callouts", "maker")) != "original";
            const std::string races = Lower(ini.Get("Addon", "Races", "yes"));
            spec.races = !(races == "no" || races == "none" || races == "0" || races == "false" || races == "off");
            spec.racesOf = spec.races ? ParseNum(races) : 0;
            if (spec.races && !spec.racesOf && races != "yes" && races != "true" && races != "on")
                Log("  %s: Races = %s isn't yes, no or a car's number, so it gets the original car's", c.folder.c_str(), races.c_str());
            ReadSoundKeys(ini, spec);
            for (const auto& [sec, kvs] : ini.ordered)
                for (const auto& [k, v] : kvs)
                    if (sec == "paint" && ParseNum(k) && !v.empty())
                        spec.paintNames[static_cast<int>(ParseNum(k))] = v;
            const std::string fi = ini.Get("Addon", "ForcedInduction");
            if (!fi.empty() && !ParseInduction(fi, carInduction))
                Log("  %s: ForcedInduction = %s isn't turbo, supercharger, natural or none, so it uses the original car's",
                    c.folder.c_str(), fi.c_str());
        }
        spec.rims = c.rims;
        spec.logo = c.logo;
        spec.stockPicture = c.stockPicture;
        for (const auto& [key, kit] : c.kits) {
            const auto hi = kit.his.find(c.donor);
            if (hi == kit.his.end()) {
                Log("  %s: kit \"%s\" left out: %s", c.folder.c_str(), kit.name.c_str(),
                    kit.problem.empty() ? Fmt("it needs a VEH_%u_HI.BNDL", c.donor).c_str() : kit.problem.c_str());
                continue;
            }
            const auto lo = kit.los.find(c.donor);
            spec.kits.push_back({kit.name, hi->second, lo != kit.los.end() ? lo->second : c.lo, kit.picture});
        }
        spec.blown = carInduction == Induction::Turbo || carInduction == Induction::Supercharger;
        Log("  %s: replacement for car %u", c.folder.c_str(), c.donor);
        if (c.stockLo)
            Log("    no VEH_%u_LO.BNDL in the folder, so it uses the original car's (you'll see that one on other racers "
                "and from far away)", c.donor);
        AddonResult r;
        try {
            r = build.Add(spec, opt.outRoot, kept[k]);
        } catch (const std::exception& e) {
            r.ok = false;
            r.error = e.what();
        }
        if (!r.ok) {
            Log("    FAILED: %s (skipped)", r.error.c_str());
            result.problems.emplace(c.folder, r.error);
            continue;
        }
        if (r.kept)
            Log("    didn't change, so it's ready as it is");
        Log("    -> \"%s\" as car %u, %d ids renumbered (%d named in animation text), jack spot record %d (%lld ms)",
            spec.name.c_str(), r.vehicleId, r.renumbered, r.textIds, r.jackSpotRecord, ms());
        if (!spec.spots.empty())
            Log("       new jack spots: %d of %d", r.newSpots, static_cast<int>(spec.spots.size()));
        if (!r.manufacturer.empty())
            Log("       manufacturer: %s%s", r.manufacturer.c_str(), r.newManufacturer ? " (new)" : "");
        Log("       police callouts: %s", r.callouts.empty() ? "the original car's" : r.callouts.c_str());
        std::string parts;
        for (u32 kind = 0; kind < kPartKindCount; ++kind)
            if (r.parts[kind])
                parts += Fmt(", %d %s", r.parts[kind], kPartKinds[kind].section);
        Log("       Customize Car: %d paint(s), %d bodykit(s)%s, %d Autosculpt zone(s)", r.paints, r.kits, parts.c_str(), r.zones);
        Log("       races: %d of car %u's%s", r.races, r.racesOf, spec.races ? "" : " (Races = no)");
        if (r.ownSound)
            sounds.push_back({spec.name, r.vehicleId});
        induction[r.vehicleId] = carInduction;
        now.inis[Fmt("%u", r.vehicleId)] = (c.ini.empty() ? c.dir / "addon.ini" : c.ini).lexically_relative(opt.addons).u8string();
        Log("       induction: %s (FORCED INDUCTION in NFS13 Car Performance Mods)", InductionName(carInduction));
        if (!r.statsWritten.empty()) {
            Log("       made a stats.ini with the car's numbers. Change them in there, then launch the game again");
            c.stats = r.statsWritten;
        }
        for (const auto& f : r.files)
            now.files[f] = Fmt("%llu", static_cast<unsigned long long>(fs::file_size(opt.outRoot / f, ec)));
        if (!r.kept)
            save(kept[k], keptAs(c), keyOf(c));   // includes the stats.ini it just got, which has the values we converted
        ++result.cars;
    }
    for (size_t k = 0; k < stock.size(); ++k) {
        Stock& s = stock[k];
        // in the mods folder, a car's file might be from another mod, so leave it
        const auto theirs = std::find_if(s.car.files.begin(), s.car.files.end(), [&](u32 file) {
            const std::string rel = Fmt("VEHICLES\\VEH_%u_", file);
            return (fs::exists(opt.outRoot / (rel + "HI.BNDL"), ec) && !old.files.count(rel + "HI.BNDL")) ||
                   (fs::exists(opt.outRoot / (rel + "LO.BNDL"), ec) && !old.files.count(rel + "LO.BNDL"));
        });
        if (theirs != s.car.files.end()) {
            Log("  %s: car file %u is from another mod, so you can only change its paint", s.car.name.c_str(), *theirs);
            now.stock.insert(s.car.car);
            continue;
        }
        const bool fresh = !s.kept.vehicleId;
        if (fresh)
            say(Fmt("%s (%d of %d)", s.car.name.c_str(), ++at, todo));
        std::string why;
        try {
            if (!build.AddStock(s.car, static_cast<u32>(k), s.rims, opt.outRoot, s.kept, &why))
                throw std::runtime_error(why);
        } catch (const std::exception& e) {
            Log("  %s: you can only change its paint: %s", s.car.name.c_str(), e.what());
            s.kept = {};
        }
        now.stock.insert(s.car.car);
        for (const auto& [rel, stamp] : s.kept.files)
            now.files[rel] = Fmt("%llu", static_cast<unsigned long long>(fs::file_size(opt.outRoot / rel, ec)));
        if (fresh && s.kept.vehicleId)
            save(s.kept, s.cache, s.key);
    }
    if (!stock.empty())
        Log("  rims, tuning and paint for %d vanilla cars (%lld ms)", static_cast<int>(now.stock.size()), ms());
    say("Finishing...");
    for (const SoundFolder& f : soundFolders) {
        AddonSpec spec;
        spec.folder = "_sounds\\" + f.name;
        spec.donor = kSoundDonor;
        spec.sounds = f.engine;
        spec.whine.files = f.whine;
        Ini ini;
        ini.Load(f.ini);
        ReadSoundKeys(ini, spec);
        std::string why;
        Log("  engine sound \"%s\"", f.name.c_str());
        if (const u32 number = build.MakeSound(spec, opt.outRoot, &why)) {
            now.files[SoundFile(number)] = Fmt("%llu", static_cast<unsigned long long>(fs::file_size(opt.outRoot / SoundFile(number), ec)));
            sounds.push_back({f.name, number, f.picture});
        } else {
            Log("    left out: %s", why.c_str());
            result.problems.emplace("_sounds\\" + f.name, why);
        }
    }
    const size_t ownSounds = sounds.size();
    if (opt.gameSounds)
        for (const GameSound& s : GameSounds(opt.game))
            sounds.push_back({s.name, s.car});
    // copy just that part of the car's file
    sounds.erase(std::remove_if(sounds.begin(), sounds.end(), [&](const SoundChoice& s) {
        const std::string rel = SoundFile(s.whose), car = Fmt("VEHICLES\\VEH_%u_HI.BNDL", s.whose);
        const fs::path from = (now.files.count(car) ? opt.outRoot : opt.game) / car;
        std::string why;
        if (now.files.count(rel))
            return false;
        if (!AddonBuild::CopySound(from, opt.outRoot / rel, &why)) {
            Log("  engine sound \"%s\" left out: %s", s.name.c_str(), why.c_str());
            return true;
        }
        now.files[rel] = Fmt("%llu", static_cast<unsigned long long>(fs::file_size(opt.outRoot / rel, ec)));
        return false;
    }), sounds.end());
    Log("  %d engine sounds to pick from, %d of them custom", static_cast<int>(sounds.size()), static_cast<int>(ownSounds));
    build.SetSounds(std::move(sounds));
    std::vector<std::string> shared;
    if (!build.WriteShared(opt.outRoot, &shared, &err)) {
        Log("couldn't write the merged files: %s", err.c_str());
        result.problems.emplace("All addon cars", "their files can't be written: " + err);
        return result;
    }
    WriteInduction(cache / "induction.ini", induction);
    for (const auto& rel : shared) {
        now.files[rel] = FileCrc(opt.outRoot / rel);
        auto b = bases.find(rel);
        if (b != bases.end())
            now.bases[rel] = b->second.string();   // logos for new manufacturers don't have one
    }
    for (const auto& [rel, sig] : old.files)
        if (!isShared(sig) && !now.files.count(rel))
            remove(rel, sig);
    std::set<fs::path> inUse;
    for (const auto& c : cars)
        inUse.insert(keptAs(c));
    for (const Stock& s : stock)
        inUse.insert(s.cache);
    std::vector<fs::path> gone;
    for (const auto& e : fs::directory_iterator(carCache, ec))
        if (!inUse.count(e.path()))
            gone.push_back(e.path());
    for (const fs::path& p : gone)
        fs::remove(p, ec);
    // A stats.ini we just wrote has exactly the values we converted, so count it as seen.
    now.fingerprint = fingerprintOf();
    result.sculpt = std::move(build.Sculpt());
    result.sculpt.stamp = now.fingerprint;
    if (!result.sculpt.Save(sculptPath))
        Log("couldn't write %s", sculptPath.u8string().c_str());
    result.partNumbers = now.parts = build.PartNumbers();
    result.stock = now.stock;
    now.Save(manifestPath);
    now.Files(opt.outRoot, result.files);
    now.CarInis(opt.addons, result.inis);
    Log("%d addon car(s) ready (%lld ms)", result.cars, ms());
    result.ok = true;
    result.rebuilt = true;
    return result;
}
