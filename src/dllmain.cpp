// NFS13AddonCars.asi turns the replacer cars you drop into <game>\addons into addon cars when the game starts.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdlib>

#include "customize.hpp"
#include "loader.hpp"
#include "memory.hpp"
#include "redirect.hpp"
#include "setupwindow.hpp"
#include "spotkey.hpp"

namespace {

fs::path ExePath()
{
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    return fs::path(std::wstring(buf, n));
}

bool HavePlugin(const fs::path& game, const wchar_t* name)
{
    for (const wchar_t* sub : {L"", L"scripts", L"plugins", L"update"})
        if (fs::exists(game / sub / name))
            return true;
    return false;
}

bool HaveNfs13FixModLoader(const fs::path& game)
{
    if (!HavePlugin(game, L"NFS13Fix.asi"))
        return false;
    Ini ini;
    if (ini.Load(game / L"NFS13Fix.ini"))
        return ini.Get("Fix", "ModLoader", "1") != "0";
    return true;   // NFS13Fix only makes its ini on the first start, and the mod loader is on by default
}

// The download doesn't come with a settings file, because updating would overwrite yours.
void WriteDefaultSettings(const fs::path& path)
{
    std::error_code ec;
    if (fs::exists(path, ec))
        return;
    Bytes text;
    for (const char c : std::string(
#include "default_settings.inc"
             )) {
        if (c == '\n')
            text.push_back('\r');
        text.push_back(static_cast<u8>(c));
    }
    WriteWholeFile(path, text);
}

// shows what's wrong with the cars you dropped in. It only shows once, until something about it changes
void Tell(SetupWindow& window, const Problems& problems, const fs::path& toldPath)
{
    constexpr size_t kMost = 8;   // what fits on a small screen
    std::string all, message;
    size_t k = 0;
    for (const auto& [what, why] : problems) {
        all += what + ": " + why + "\n";
        if (k++ < kMost)
            message += "\n" + what + "\n    " + why + "\n";
    }
    Bytes told;
    ReadWholeFile(toldPath, told);
    if (all == std::string(told.begin(), told.end()))
        return;
    if (problems.size() > kMost)
        message += Fmt("\nand %d more\n", static_cast<int>(problems.size() - kMost));
    if (!all.empty() && !window.Finish("These didn't work as addon cars:\n" + message +
                                       "\nThe game launches without them. addons\\NFS13AddonCars.log has the details."))
        return;   // nobody saw it, so show it again next time
    WriteWholeFile(toldPath, Bytes(all.begin(), all.end()));
}

void Start()
{
    const fs::path exe = ExePath();
    if (Lower(exe.filename().string()) != "nfs13.exe")
        return;
    const fs::path game = exe.parent_path();
    const fs::path settingsPath = game / L"NFS13AddonCars.ini";
    WriteDefaultSettings(settingsPath);
    Ini settings;
    settings.Load(settingsPath);
    if (settings.Get("AddonCars", "Enabled", "1") == "0")
        return;
    const fs::path addons = game / fs::u8path(settings.Get("AddonCars", "Folder", "addons"));
    LogOpen(addons / L"NFS13AddonCars.log");
    Log("NFS13AddonCars %s", kAddonCarsVersion);

    const std::string mode = Lower(settings.Get("AddonCars", "Mode", "auto"));
    const bool nfs13fix = mode == "nfs13fix" || (mode == "auto" && HaveNfs13FixModLoader(game));
    LoaderOptions opt;
    opt.game = game;
    opt.addons = addons;
    opt.gameRims = settings.Get("Rims", "GameRims", "1") != "0";
    opt.stockCars = settings.Get("AddonCars", "StockCars", "1") != "0";
    opt.gameSounds = settings.Get("Sounds", "GameSounds", "1") != "0";
    opt.force = settings.Get("AddonCars", "AlwaysRebuild", "0") == "1";
    if (nfs13fix) {
        opt.outRoot = game / L"mods";
        opt.mergeWithMods = true;
        Log("mode: NFS13Fix (the cars are served from the mods folder)");
        if (GetModuleHandleW(L"NFS13Fix.asi"))
            Log("note: NFS13Fix loaded before this mod, so if a new car is missing, launch the game one more time");
    } else {
        opt.outRoot = addons / L"_generated";
        opt.mergeWithMods = false;
        Log("mode: without NFS13Fix (the game's file reads are redirected)");
    }
    opt.spots = GrowSpotList();
    if (opt.spots == kMostSpots)
        Log("jack spots: the game has room for %d", opt.spots);
    else
        Log("jack spots: this mod doesn't work with this version of NFS13.exe, so there's only room for %d", opt.spots);
    SetupWindow window(game / L"NFS13AddonCars.exe");
    const bool windows = settings.Get("AddonCars", "Window", "1") != "0";
    if (windows)
        opt.progress = [&](const std::string& what) { window.Say(what); };
    LoaderResult r;
    try {
        r = RunAddons(opt);
    } catch (const std::exception& e) {
        Log("something went wrong: %s. The game launches without addon cars", e.what());
    } catch (...) {
        Log("something went wrong, no idea what. The game launches without addon cars");
    }
    if (windows)
        Tell(window, r.problems, addons / L"_cache" / L"told.txt");
    window.Finish("");
    if (!nfs13fix && r.ok && !r.files.empty())
        InstallRedirects(game, r.files);
    // Addon cars are often a few times bigger than stock ones, and they add to the game's rules and text. The game
    // reads its memory map after this.
    if (r.cars > 0 || !r.stock.empty()) {
        auto mb = [&](const char* key, const char* usual) {
            return static_cast<u32>(std::strtoul(settings.Get("Memory", key, usual).c_str(), nullptr, 10));
        };
        Log("%s", RaiseCarMemory(mb("CarGraphicsMB", "128"), mb("CarMainMB", "0")).c_str());
        Log("%s", RaiseSharedMemory(mb("RulesMB", "8"), mb("TextMB", "2"), mb("RulesResources", "2000")).c_str());
        Log("%s", RaiseSpeechMemory(2, 400).c_str());
        // NFS13Unlimiter raises these two itself, and it won't raise anything if they've already been changed
        if (HavePlugin(game, L"NFS13Unlimiter.asi")) {
            Log("menu and car behaviour memory: left to NFS13Unlimiter");
        } else {
            Log("%s", RaiseMenuMemory(mb("MenuMB", "6"), mb("MenuResources", "5120"), 4000).c_str());
            const std::string behaviour = RaiseCarBehaviourMemory(128);
            if (!behaviour.empty()) {
                Log("%s", behaviour.c_str());
                GrowCarLocators();
            }
        }
        Log("%s", RaiseCarSoundMemory(mb("CarSoundMB", "44"), 2400).c_str());
    }
    SpotKeyConfig key;
    key.key = std::atoi(settings.Get("Spots", "Key", "122").c_str());
    key.cars = r.inis;
    key.elsewhere = addons / L"spots.txt";
    key.log = addons / L"NFS13AddonCars.log";
    StartSpotKey(key);
    LogClose();
    CustomizeConfig customize;
    for (const auto& [car, ini] : r.inis)
        customize.cars.insert(car);
    customize.cars.insert(r.stock.begin(), r.stock.end());
    customize.stock = std::move(r.stock);
    customize.looks = addons / L"looks.ini";
    customize.log = key.log;
    customize.hideDuplicates = settings.Get("AddonCars", "HideDuplicates", "1") != "0";
    customize.restorePaint = settings.Get("AddonCars", "RestorePaint", "1") != "0";
    customize.sculpt = std::move(r.sculpt);
    customize.partNumbers = std::move(r.partNumbers);
    StartCustomize(std::move(customize));
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        Start();
    }
    return TRUE;
}
