// NFS13AddonCars.exe does the same conversion as the plugin, but from the command line.
//
//   NFS13AddonCars.exe --game <game folder> [--addons <folder>] [--out <folder>] [--lang-base <folder>] [--force]
//                      [--stock-cars] [--test-redirect <game-relative path>]
//   NFS13AddonCars.exe --list-cars | --new-car <name> --from <car number or file> | --check-car <car folder>
//   NFS13AddonCars.exe --sculpt <car file> --zone <name> <car file with it pulled> [--zone ...]
//   NFS13AddonCars.exe --check-damage <car file> [<car file> ...]
//   NFS13AddonCars.exe --wire-damage <car file or folder> [...] [--dents-only] [--game <game folder>]
//
// Without --out it works like the plugin does with NFS13Fix, so the cars go into <game>\mods. With --out they go
// there instead and it only builds on the game's files, which is for testing and packaging.
// --stock-cars gives vanilla cars rims and tuning too, same as StockCars = 1.
// The second line is for car makers (carmaker.hpp).
// --sculpt makes the Autosculpt zones for a car file, as a .sculpt next to it (sculpt.hpp).
// --check-damage looks for places that would stretch into spikes in a crash (damage.hpp).
// --wire-damage makes car files break like the vanilla car with the same number (damagewire.hpp). The old file stays
// next to it as <car file>.before_damage, and its .sculpt file gets updated too. --dents-only keeps the car's shape
// and only shows the dents and scratches the game draws on the paint, for cars with nothing modeled under the panels.
// You only need --game if neither the tool nor the car is in the game's folder.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include <cmath>
#include <cstdio>

#include "carmaker.hpp"
#include "damage.hpp"
#include "damagewire.hpp"
#include "loader.hpp"
#include "sculpt.hpp"
#include "redirect.hpp"
#include "setupwindow.hpp"

// the game reads the mods folder while it's running, so don't change files under it
static bool GameRunning()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W pe = {sizeof(pe)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
        found = _wcsicmp(pe.szExeFile, L"NFS13.exe") == 0;
    CloseHandle(snap);
    return found;
}

static int MakeSculptFile(const fs::path& path, const std::vector<std::pair<std::string, fs::path>>& zones)
{
    Bundle car;
    SculptFile file;
    std::string why;
    if (!car.Load(path, &why) || !MakeSculpt(car, zones, file, &why)) {
        Log("couldn't make the .sculpt file: %s", why.c_str());
        return 1;
    }
    const fs::path out = SculptPath(path);
    if (!file.Save(out)) {
        Log("couldn't write %s", out.u8string().c_str());
        return 1;
    }
    Log("%s: %d zone(s) on %d mesh(es)", out.u8string().c_str(), static_cast<int>(file.zones.size()), static_cast<int>(file.parts.size()));
    return 0;
}

static int CheckDamageOf(const std::vector<fs::path>& cars)
{
    int bad = 0;
    for (const fs::path& path : cars) {
        Bundle car;
        DamageReport report;
        std::string why;
        if (!car.Load(path, &why) || !CheckDamage(car, report, &why)) {
            Log("%s: couldn't check it: %s", path.u8string().c_str(), why.c_str());
            ++bad;
            continue;
        }
        const auto piece = [&](u32 bone) {
            const auto it = report.pieces.find(bone);
            return it == report.pieces.end() ? std::string("the car itself")
                                             : Fmt("bone %u (comes off at %u %% %s damage)", bone, it->second.percent, DamageZone(it->second.zone));
        };
        const bool clean = report.faults.empty();
        Log("%s: %s", path.u8string().c_str(), !clean ? "it'll stretch when it crashes" : report.loose ? "comes apart cleanly" : "keeps its shape, nothing comes off");
        bad += !clean;
        for (const auto& [key, f] : report.faults)
            Log("    model %08X: %u points and %u edges between %s and %s, around %.2f left, %.2f up, %.2f forward",
                    static_cast<u32>(key.first), f.points, f.edges, piece(key.second.first).c_str(), piece(key.second.second).c_str(), f.at[0], f.at[1], f.at[2]);
    }
    return bad ? 1 : 0;
}

// gives a mesh's new points their .sculpt offsets, blended from the points they were made from
static bool CarrySculpt(const fs::path& path, const WireReport& report, std::string* why)
{
    SculptFile file;
    if (!file.Load(path, why))
        return false;
    for (SculptPart& part : file.parts)
        for (const auto& [where, added] : report.added) {
            if (static_cast<u32>(where.first) != part.id || where.second >= part.meshes.size())
                continue;
            const u32 first = part.meshes[where.second].vertices;
            for (SculptPull& pull : part.pulls) {
                if (pull.mesh != where.second)
                    continue;
                std::map<u32, SculptPoint> points;
                for (const SculptPoint& p : pull.points)
                    points[p.vertex] = p;
                for (u32 k = 0; k < added.size(); ++k) {
                    float move[3] = {}, turn[4] = {};
                    bool any = false;
                    for (const AddedPoint::Source& s : added[k].from) {
                        const auto it = points.find(s.vertex);
                        if (it == points.end())
                            continue;
                        any = true;
                        for (int c = 0; c < 3; ++c)
                            move[c] += s.share * it->second.move[c];
                        for (int c = 0; c < 4; ++c)
                            turn[c] += (s.flipped ? -s.share : s.share) * it->second.turn[c];
                    }
                    SculptPoint p = {static_cast<u16>(first + k), {}, {}};
                    for (int c = 0; c < 3; ++c)
                        p.move[c] = static_cast<i16>(std::lround(move[c]));
                    for (int c = 0; c < 4; ++c)
                        p.turn[c] = static_cast<i16>(std::lround(turn[c]));
                    if (any)
                        pull.points.push_back(p);
                }
            }
            part.meshes[where.second].vertices += static_cast<u32>(added.size());
        }
    if (file.Save(path))
        return true;
    *why = "it can't be written";
    return false;
}

static fs::path GameAbove(const fs::path& start)   // the game folder this is inside of, or nothing
{
    std::error_code ec;
    for (fs::path p = fs::absolute(start, ec); p.has_relative_path(); p = p.parent_path())
        if (fs::exists(p / L"NFS13.exe", ec))
            return p;
    return {};
}

static bool KeepOld(const fs::path& path)   // only keep the first one, since that's the car before we touched it
{
    std::error_code ec;
    const fs::path old = path.wstring() + L".before_damage";
    return fs::exists(old, ec) || fs::copy_file(path, old, ec);
}

static bool KeepShapeOf(const fs::path& path)
{
    Bundle car;
    std::string why;
    bool ok = car.Load(path, &why) && KeepShape(car, &why);
    if (ok && !(ok = KeepOld(path) && car.Save(path)))
        why = "it can't be written";
    Log("%s: %s", path.u8string().c_str(), ok ? "dents and scratches only" : ("didn't change it: " + why).c_str());
    return ok;
}

static bool WireDamageOf(const fs::path& path, const fs::path& game)
{
    const std::string name = path.u8string();
    const auto fail = [&](const std::string& text) {
        Log("%s: didn't change it: %s", name.c_str(), text.c_str());
        return false;
    };
    Bundle car, stock;
    WireReport report;
    std::string why;
    const fs::path stockPath = game / L"VEHICLES" / path.filename();
    std::error_code ec;
    if (!fs::exists(stockPath, ec))
        return fail("the game has no " + stockPath.filename().u8string() + ". The number in the name has to be the vanilla car it was made from");
    if (!stock.Load(stockPath, &why))
        return fail("the vanilla car: " + why);
    if (!car.Load(path, &why) || !WireDamage(car, stock, report, &why))
        return fail(why);
    DamageRig rig;
    ReadDamageRig(stock, rig, &why);
    const fs::path sculpt = SculptPath(path);
    const bool sculpted = fs::exists(sculpt, ec);
    if (!KeepOld(path) || (sculpted && !KeepOld(sculpt)))
        return fail("couldn't make a backup of it first");
    if (!car.Save(path))
        return fail("it can't be written");
    Log("%s: %u models wired, %u points added along the cuts", name.c_str(), report.models, report.points);
    for (const WiredPiece& p : report.pieces) {
        if (!p.bone)
            continue;
        std::string what;
        for (const auto& [bone, joint] : rig.joints)
            if (bone == p.bone)
                what = " " + joint;
        const auto it = rig.pieces.find(p.bone);
        what += it == rig.pieces.end() ? "" : Fmt(" (comes off at %u %% %s damage)", it->second.percent, DamageZone(it->second.zone));
        if (p.area > 0)
            Log("    bone %2u%s: %.2f m2, %.2f on the vanilla car", p.bone, what.c_str(), p.area, p.stockArea);
        else
            Log("    bone %2u%s: not found on this car", p.bone, what.c_str());
    }
    if (sculpted) {
        if (!CarrySculpt(sculpt, report, &why)) {
            Log("    %s: %s. Make it again", sculpt.filename().u8string().c_str(), why.c_str());
            return false;
        }
        Log("    %s brought along", sculpt.filename().u8string().c_str());
    }
    return true;
}

static int WireDamageOf(const std::vector<fs::path>& paths, const fs::path& game, bool dentsOnly)
{
    std::vector<fs::path> cars;
    std::error_code ec;
    for (const fs::path& path : paths) {
        if (!fs::is_directory(path, ec)) {
            cars.push_back(path);
            continue;
        }
        for (const fs::directory_entry& e : fs::recursive_directory_iterator(path, ec)) {
            const std::string file = Lower(e.path().filename().u8string());
            if (e.is_regular_file() && file.rfind("veh_", 0) == 0 && file.size() > 8 &&
                (file.substr(file.size() - 8) == "_hi.bndl" || file.substr(file.size() - 8) == "_lo.bndl"))
                cars.push_back(e.path());
        }
    }
    if (cars.empty()) {
        Log("there aren't any car files in there (VEH_<number>_HI.BNDL, VEH_<number>_LO.BNDL)");
        return 1;
    }
    bool ok = true;
    for (const fs::path& car : cars)
        ok = (dentsOnly ? KeepShapeOf(car) : WireDamageOf(car, game)) && ok;
    return ok ? CheckDamageOf(cars) : 1;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc == 2 && !wcscmp(argv[1], L"--window"))   // started by the plugin (setupwindow.hpp)
        return RunSetupWindow();
    LoaderOptions opt;
    fs::path sculpt;
    std::vector<std::pair<std::string, fs::path>> zones;
    std::vector<fs::path> damage, wire;
    fs::path testRedirect, newCar, from, checkCar;
    bool listCars = false;
    bool dentsOnly = false;
    bool merge = false;   // treats --out like a mods folder, so files from other mods in it get built on
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        auto next = [&]() { return i + 1 < argc ? fs::path(argv[++i]) : fs::path(); };
        if (a == L"--game") opt.game = next();
        else if (a == L"--addons") opt.addons = next();
        else if (a == L"--out") opt.outRoot = next();
        else if (a == L"--lang-base") opt.langBase = next();
        else if (a == L"--force") opt.force = true;
        else if (a == L"--no-game-rims") opt.gameRims = false;
        else if (a == L"--stock-cars") opt.stockCars = true;
        else if (a == L"--merge") merge = true;
        else if (a == L"--dents-only") dentsOnly = true;
        else if (a == L"--sculpt") sculpt = next();
        else if (a == L"--list-cars") listCars = true;
        else if (a == L"--new-car") newCar = next();
        else if (a == L"--from") from = next();
        else if (a == L"--check-car") checkCar = next();
        else if (a == L"--zone") {
            const std::string name = next().u8string();
            zones.push_back({name, next()});
        }
        else if (a == L"--check-damage" || a == L"--wire-damage") {
            while (i + 1 < argc && wcsncmp(argv[i + 1], L"--", 2))
                (a == L"--wire-damage" ? wire : damage).push_back(next());
        }
        else if (a == L"--test-redirect") testRedirect = next();
        else {
            fwprintf(stderr, L"don't know what %s means\n", a.c_str());
            return 2;
        }
    }
    if (!sculpt.empty())
        return MakeSculptFile(sculpt, zones);
    if (!damage.empty())
        return CheckDamageOf(damage);
    const bool maker = listCars || !newCar.empty() || !checkCar.empty();
    if (opt.game.empty() && (maker || !wire.empty())) {
        wchar_t self[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        opt.game = GameAbove(self);
        for (const fs::path& start : {checkCar, wire.empty() ? fs::path() : wire[0]})
            if (opt.game.empty() && !start.empty())
                opt.game = GameAbove(start);
    }
    if (!opt.game.empty()) {
        if (!wire.empty())
            return WireDamageOf(wire, opt.game, dentsOnly);
        if (listCars)
            return ListCars(opt.game) ? 0 : 1;
        if (!newCar.empty())
            return NewCar(opt.game, opt.addons.empty() ? opt.game / L"addons" : opt.addons, newCar.u8string(), from) ? 0 : 1;
        if (!checkCar.empty())
            return CheckCar(opt.game, checkCar) ? 0 : 1;
    }
    if (opt.game.empty()) {
        fwprintf(stderr, L"usage: NFS13AddonCars.exe --game <game folder> [--addons <folder>] [--out <folder>] [--force] [--no-game-rims]\n"
                         L"       NFS13AddonCars.exe --list-cars [--game <game folder>]\n"
                         L"       NFS13AddonCars.exe --new-car <name> --from <car number or VEH_<number>_HI.BNDL> [--game <game folder>]\n"
                         L"       NFS13AddonCars.exe --check-car <car folder> [--game <game folder>]\n"
                         L"       NFS13AddonCars.exe --sculpt <car file> --zone <name> <car file with it pulled> [--zone ...]\n"
                         L"       NFS13AddonCars.exe --check-damage <car file> [<car file> ...]\n"
                         L"       NFS13AddonCars.exe --wire-damage <car file or folder> [...] [--dents-only] [--game <game folder>]\n");
        return 2;
    }
    if (opt.addons.empty())
        opt.addons = opt.game / L"addons";
    if (opt.outRoot.empty()) {
        if (GameRunning()) {
            fwprintf(stderr, L"the game is running, so close it first\n");
            return 5;
        }
        opt.outRoot = opt.game / L"mods";
        opt.mergeWithMods = true;
    } else {
        opt.mergeWithMods = merge;
    }
    Log("NFS13AddonCars %s (command line)", kAddonCarsVersion);
    LoaderResult r = RunAddons(opt);
    if (!r.ok)
        return 1;
    if (!testRedirect.empty()) {
        if (!InstallRedirects(opt.game, r.files))
            return 3;
        const fs::path probe = opt.game / testRedirect;
        HANDLE h = CreateFileW(probe.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            Log("redirect test: %ls could not be opened", probe.c_str());
            return 4;
        }
        LARGE_INTEGER size;
        GetFileSizeEx(h, &size);
        CloseHandle(h);
        std::error_code ec;
        for (const auto& [rel, target] : r.files)
            if (Lower(rel) == Lower(testRedirect.string()))
                Log("redirect test: opened %lld bytes for %s; the generated file has %llu", size.QuadPart, rel.c_str(),
                    static_cast<unsigned long long>(fs::file_size(target, ec)));
    }
    return 0;
}
