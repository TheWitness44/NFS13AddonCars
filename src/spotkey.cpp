#include "spotkey.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>

#pragma comment(lib, "user32.lib")

namespace {

SpotKeyConfig g_cfg;

constexpr u32 kImageBase = 0x400000;
u8* At(u32 va) { return reinterpret_cast<u8*>(GetModuleHandleW(nullptr)) + (va - kImageBase); }
template <class T> const T& Field(const void* base, u32 off) { return *reinterpret_cast<const T*>(static_cast<const u8*>(base) + off); }

// the gameplay context ([2] = the game) and the car manager ([1] = the cars)
constexpr u32 kGameplayContext = 0x10EDAD0, kCarManager = 0x10EDAE4;
// The game: +0x2F3DC profiles (2032 bytes each from +16, and the local one's index at +42676), +0x2F404 the cars
// people picked (216 bytes per player from +33404, with the car's number in word 12).
constexpr u32 kGameProfiles = 0x2F3DC, kGameChosen = 0x2F404, kLocalProfile = 42676, kProfileBase = 16,
              kProfileSize = 2032;
constexpr u32 kChosen = 33404, kChosenSize = 216, kChosenCar = 48;
constexpr u32 kProfilePlayer = 152, kProfileCar = 160;
// A car: 0x1C40 bytes from +0x3050, +0x19 if it's in use. Its first virtual function gives you its model matrix (rows
// are side, up, forward, position). The origin is on the ground under the car.
constexpr u32 kCarStride = 0x1C40, kCarBase = 0x3050, kCarInUse = 0x19;
constexpr int kMaxCars = 64, kMaxPlayers = 12;
// The function that finds the local profile, with the three numbers from above in it. If they're different, it's not
// the same build of the game.
constexpr u32 kProfileFn = 0x6BF330;
constexpr u8 kProfileCode[17] = {0x8B, 0x81, 0xB4, 0xA6, 0x00, 0x00, 0x69, 0xC0, 0xF0,
                                  0x07, 0x00, 0x00, 0x8D, 0x44, 0x08, 0x10, 0xC3};

struct Parked {
    u32 car;            // the car's number
    float matrix[16];
};

enum class Read { Ok, NotDriving, OtherGame };

// reads the game's data straight from this plugin's thread, so a pointer can go stale in between
Read ReadCar(Parked& out)
{
    __try {
        if (std::memcmp(At(kProfileFn), kProfileCode, sizeof(kProfileCode)) != 0)
            return Read::OtherGame;
        const u8* context = Field<const u8*>(At(kGameplayContext), 0);
        const u8* game = context ? Field<const u8*>(context, 8) : nullptr;
        const u8* profiles = game ? Field<const u8*>(game, kGameProfiles) : nullptr;
        const u8* chosen = game ? Field<const u8*>(game, kGameChosen) : nullptr;
        const u8* manager = Field<const u8*>(At(kCarManager), 0);
        const u8* cars = manager ? Field<const u8*>(manager, 4) : nullptr;
        if (!profiles || !chosen || !cars)
            return Read::NotDriving;
        const int index = Field<int>(profiles, kLocalProfile);
        if (index < 0 || index >= kMaxPlayers)
            return Read::NotDriving;
        const u8* profile = profiles + kProfileBase + kProfileSize * index;
        const int player = Field<int>(profile, kProfilePlayer), id = Field<int>(profile, kProfileCar);
        if (player < 0 || player >= kMaxPlayers || id < 0 || id >= kMaxCars)
            return Read::NotDriving;
        u8* car = const_cast<u8*>(cars) + kCarStride * id + kCarBase;
        if (!car[kCarInUse])
            return Read::NotDriving;
        using MatrixFn = const float*(__fastcall*)(u8*, void*);
        const float* m = (**reinterpret_cast<MatrixFn**>(car))(car, nullptr);
        if (!m)
            return Read::NotDriving;
        std::memcpy(out.matrix, m, sizeof(out.matrix));
        out.car = Field<u32>(chosen, kChosen + kChosenSize * player + kChosenCar);
        return Read::Ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Read::NotDriving;
    }
}

void Say(bool ok, const std::string& text)
{
    LogOpen(g_cfg.log, true);
    Log("%s", text.c_str());
    LogClose();
    // Nothing shows on screen, so you get a sound instead: two rising notes if it saved, or one long low one if it
    // didn't.
    if (ok) {
        Beep(880, 120);
        Beep(1320, 180);
    } else {
        Beep(220, 700);
    }
}

void PlaceSpot()
{
    Parked a, b;
    const Read first = ReadCar(a);
    if (first == Read::OtherGame)
        return Say(false, "jack spot key: this mod doesn't work with this version of NFS13.exe, so the key is off");
    if (first == Read::Ok)
        Sleep(150);
    if (first != Read::Ok || ReadCar(b) != Read::Ok || a.car != b.car)
        return Say(false, "jack spot key: you're not driving a car");
    const float* m = b.matrix;
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(m[i]))
            return Say(false, "jack spot key: couldn't tell where the car is");
    if (std::hypot(std::hypot(m[12] - a.matrix[12], m[13] - a.matrix[13]), m[14] - a.matrix[14]) > 0.05f)
        return Say(false, "jack spot key: stop the car first");
    if (m[5] < 0.8f)
        return Say(false, "jack spot key: it's too steep here");
    constexpr float kDegrees = 57.2957795f;
    const float heading = std::atan2(m[8], m[10]) * kDegrees;
    const float pitch = std::asin(std::clamp(m[9], -1.0f, 1.0f)) * kDegrees;
    auto own = g_cfg.cars.find(b.car);
    const fs::path& to = own != g_cfg.cars.end() ? own->second : g_cfg.elsewhere;
    const int n = AppendSpot(to, m + 12, heading, pitch);
    if (!n)
        return Say(false, "jack spot key: couldn't write " + to.u8string());
    Say(true, Fmt("jack spot key: [Spot%d] at %.2f, %.2f, %.2f, heading %.1f, written to %s%s", n, m[12], m[13], m[14], heading,
                  to.u8string().c_str(), own != g_cfg.cars.end() ? "" : " (you're not in an addon car, so move this into an addon car's addon.ini)"));
}

DWORD WINAPI KeyThread(void*)
{
    for (bool was = false;; Sleep(30)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(g_cfg.key) & 0x8000);
        if (down && !was)
            PlaceSpot();
        was = down;
    }
}

}  // namespace

int AppendSpot(const fs::path& path, const float pos[3], float heading, float pitch)
{
    Bytes text;
    Ini ini;
    std::error_code ec;
    if (fs::exists(path, ec) && (!ReadWholeFile(path, text) || !ini.Load(path)))
        return 0;   // if we can't read the file, don't write over it
    int n = 1;
    while (ini.sections.count(Fmt("spot%d", n)) || ini.sections.count(Fmt("spot %d", n)) || (n == 1 && ini.sections.count("spot")))
        ++n;
    std::string add = text.empty() || text.back() == '\n' ? "" : "\r\n";
    add += Fmt("\r\n[Spot%d]\r\nPosition = %.2f, %.2f, %.2f\r\nHeading = %.1f\r\n", n, pos[0], pos[1], pos[2], heading);
    if (std::fabs(pitch) >= 0.5f)
        add += Fmt("Pitch = %.1f\r\n", pitch);
    text.insert(text.end(), add.begin(), add.end());
    return WriteWholeFile(path, text) ? n : 0;
}

void StartSpotKey(const SpotKeyConfig& cfg)
{
    if (!cfg.key)
        return;
    g_cfg = cfg;
    if (HANDLE t = CreateThread(nullptr, 0, KeyThread, nullptr, 0, nullptr))
        CloseHandle(t);
}
