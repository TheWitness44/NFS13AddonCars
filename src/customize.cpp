#include "customize.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdlib>
#include <functional>

#include "carbuild.hpp"
#include "custmenu.hpp"
#include "exhaustnote.hpp"
#include "lobby.hpp"
#include "paintpacks.hpp"
#include "sculptlive.hpp"
#include "soundswap.hpp"
#include "spotlist.hpp"
#include "stance.hpp"

// How the game does it (addresses for NFS13.exe 1.5, image base 0x400000):
//
// The lists: 0x68BDB0 registers RolloutManager's properties. NumAvailablePaints and AvailablePaintData give you the
// packs in the paint group that the car's list entry names. Bodykits are a second group with the car's number as its
// id (paintpacks.hpp).
//
// Picking something: SelectPaintPackFromEasyDrive ends in 0x68C480(pack id). A pack with a livery swaps the car
// through 0x8445D0, and one with a paint repaints it through 0x844660.
//
// Swapping: 0x844580(vehicle, car) and 0x8445D0(vehicle, car, livery or paint) load a car into a vehicle. Everything
// goes through these two (jack spots, events, loading into the game), so this is where a car gets the look you
// picked. If a paint gets sent right after, it's applied once the car has loaded.
//
// Parked cars: 0x7615F0 looks for jack spots near you every frame and loads or removes the cars there. It pauses
// while you're changing cars. The car you get out of gets loaded by the call at 0x75918D, and one that comes into
// range by the request that the call at 0x75D46C fills in.
//
// The first car: 0x6CD550 loads your car when you enter the world, without using the two swap functions.
//
// Duplicates: 0x742400 says whether a jack spot can have its car. The game asks for one spot per frame, and removes
// the car once the answer is no.
//
// Online: everybody gets told the car's number, and waits for it if they don't have it (lobby.hpp). 0x8134C0 lists
// the cars you can pick, 0x75C5D0 is the public match search when you're alone, and 0x6747D0 is the one for a party.
// Every player has a profile with the number of their vehicle, and their cars go through the same swap functions as
// yours. What they picked comes through the lobby (carbuild.hpp), and then it's on their vehicle and not on the car,
// since two people can drive the same one.
//
// Parts: 0x8E9C00 draws a car by going through every body model in its files. Spoilers and hoods are separate models
// that the converter marked (paintpacks.hpp), so we make that loop skip all of them except the one you picked.
//
// Autosculpt: a mesh gets its buffers from 0x9E3CD0 and gives them back in 0x9E3DB0. A zone moves points of the
// meshes the converter marked (sculptlive.hpp). Picking a bodykit or part with zones opens their slider page.
//
// Sliders: Easy Drive (the menu) gets its buttons in 0x8179D0. Normally right picks the item and left goes back a
// page, but on a slider page they pull the zone instead. 0x7F50E0 turns buttons into those events, and there's a byte
// in a button's data that makes it repeat while you hold it.
//
// Pictures: 0x799350 loads the ones the screen's lists ask for. It has 22 slots, and asking for more at once makes it
// write past its list. 0x8183B0 updates Easy Drive every frame, so that's where we see which list is open.
//
// Stance: 0x8E14C0 gets where each wheel is on the car every frame, for drawing (stance.hpp).
//
// Exhaust note: cars get their sound volumes from 0x5A2260... and 0x575130, and their filter settings from 0x575200
// (exhaustnote.hpp).
//
// The menu: a state enters through 0x7760B0, which looks up its entry points.

namespace {

CustomizeConfig g_cfg;

std::map<u32, Look> g_looks;   // by car
std::map<u32, u32> g_pulled;   // how far each zone you've touched is pulled, in percent, by pack id

std::map<u32, Tuning> g_tunings;   // by car

constexpr u32 kImageBase = 0x400000;
u8* At(u32 va) { return reinterpret_cast<u8*>(GetModuleHandleW(nullptr)) + (va - kImageBase); }
template <class T> T& Field(void* base, u32 off) { return *reinterpret_cast<T*>(static_cast<u8*>(base) + off); }

void Say(const std::string& line)
{
    LogOpen(g_cfg.log, true);
    Log("%s", line.c_str());
    LogClose();
}

// the game's data
constexpr u32 kGameplayContext = 0x10EDAD0, kCarManager = 0x10EDAE4, kOnlineManager = 0x10EDB58;
constexpr u32 kGameProfiles = 0x2F3DC, kGameNetwork = 0x2F3FC, kGameRollouts = 0x2F404;
constexpr u32 kLocalProfile = 42676, kProfileInUse = 42448, kProfileBase = 16, kProfileSize = 2032, kProfileVehicle = 160;
constexpr u32 kMaxPlayers = 12;
constexpr u32 kGameProgress = 85568, kGameOptions = 0x10EDAC0, kGameVisibility = 174564, kPublic = 4;
constexpr u32 kChosenCar = 33404 + 48, kChosenLivery = kChosenCar + 4, kChosenSize = 216, kPackData = 0x1B0, kCarList = 36768;
constexpr u32 kVehicleBase = 12368, kVehicleLoaded = 24, kVehicleCar = 352;
constexpr u32 kPaintId = 116;
constexpr u32 kSpots = 80, kSpotSize = 160, kSpotId = 96, kSpotCar = 100, kSpotVehicle = 116, kSpotState = 120, kSpotRequest = 128,
              kSpotAllowed = 152;
constexpr u32 kSpotTaken = 56, kSwapStep = 176, kSpotLeft = 200;   // these come after the number of spots: the spot
                                                                   // being swapped with, how far along that is, and
                                                                   // where the last car was left
constexpr u32 kSpotEmpty = 0, kSpotLoading = 2;
constexpr u32 kLeftCarReturn = 0x759192, kSpotCarReturn = 0x75D471;   // right after the two calls for parked cars

struct DataRef {   // a place in a resource: its data starts at Field(res, 40)
    void* res;
    u32 off;
};

struct Pack {
    u32 head[3], metallic, gloss, id, image, livery, name;
    u32 Paint() const { return metallic ? metallic : gloss; }
    u32 Look() const { return livery ? livery : Paint(); }   // on Heroes cars, each of the paints is a livery
};

struct Group {
    u32 head[3], id;
    Pack** packs;
    u8 count;
};

using CarEntryFn = u32*(__fastcall*)(void* carList, void*, u32 car);                       // 0x42E1B0
using SetPaintFn = int(__stdcall*)(int vehicle, u32 paint);                                 // 0x844660
using VehiclePaintFn = DataRef*(__stdcall*)(DataRef* out, int vehicle);                     // 0x83BD80
using InChaseFn = int(__cdecl*)(void* player, u8* out);                                     // 0x6DD4B0
using FindSpotFn = void*(__fastcall*)(void* progress, void*, u32 id);                       // 0x6FA850
using SpotFoundFn = char(__fastcall*)(void* progress, void*, void* spot);                   // 0x6FD0A0
using TakeCarFn = u32(__fastcall*)(u8* rollouts, void*, u32 id);                            // 0x68BBF0
using AddPropertyFn = int(__fastcall*)(void* registry, void*, const char* owner, const char* name, const char* type,
                                       void* get, int count, int kind, int flags, const char* text);   // 0xA4E350
CarEntryFn CarEntry;
SetPaintFn SetPaint;
VehiclePaintFn VehiclePaint;
InChaseFn InChase;
FindSpotFn FindSpot;
SpotFoundFn SpotFound;
TakeCarFn TakeCar;
AddPropertyFn AddProperty;

u8* Game()
{
    void* context = Field<void*>(At(kGameplayContext), 0);
    return context ? Field<u8*>(context, 8) : nullptr;
}

u8* Rollouts()
{
    u8* game = Game();
    return game ? Field<u8*>(game, kGameRollouts) : nullptr;
}

u8* Profiles()
{
    u8* game = Game();
    return game ? Field<u8*>(game, kGameProfiles) : nullptr;
}

// a player's profile, or null if nobody has that number. Online everybody has one
u8* ProfileOf(u32 number)
{
    u8* profiles = Profiles();
    return profiles && number < kMaxPlayers && Field<u32>(profiles, kProfileInUse + 4 * number)
               ? profiles + kProfileBase + kProfileSize * number : nullptr;
}

// your profile and its number, or null if there isn't one
u8* Player(u32* index = nullptr)
{
    u8* profiles = Profiles();
    const u32 k = profiles ? Field<u32>(profiles, kLocalProfile) : kMaxPlayers;
    u8* profile = ProfileOf(k);
    if (profile && index)
        *index = k;
    return profile;
}

u8* Session()
{
    void* manager = Field<void*>(At(kOnlineManager), 0);
    return manager ? Field<u8*>(manager, 4) : nullptr;
}

bool Online()
{
    u8* game = Game();
    u8* network = game ? Field<u8*>(game, kGameNetwork) : nullptr;
    u8* state = network ? Field<u8*>(network, 4) : nullptr;
    return (state && state[232]) || InLobby(Session());
}

// the car you have, or 0 without one
u32 OwnCar(u8* rollouts)
{
    u32 k = 0;
    return rollouts && Player(&k) ? Field<u32>(rollouts, kChosenCar + kChosenSize * k) : 0;
}

// same, but 0 if it has nothing to customize or you're online
u32 ChosenCar(u8* rollouts)
{
    const u32 car = Online() ? 0 : OwnCar(rollouts);
    return g_cfg.cars.count(car) ? car : 0;
}

bool IsAddon(u32 car) { return g_cfg.cars.count(car) && !g_cfg.stock.count(car); }

// Goes through every pack group until use(group, where its data starts for a DataRef) returns true. False if there
// aren't any.
template <class Use> bool EachGroup(u8* rollouts, Use use)
{
    void* res = rollouts ? Field<void*>(rollouts, kPackData) : nullptr;
    u8* data = res ? Field<u8*>(res, 40) : nullptr;
    if (!data)
        return false;
    u8* list = data + Field<u32>(rollouts, kPackData + 4);
    Group** groups = Field<Group**>(list, 16);
    for (u32 k = 0; k < Field<u16>(list, 20); ++k)
        if (groups[k] && use(*groups[k], DataRef{res, reinterpret_cast<u32>(data)}))
            break;
    return true;
}

const Group* FindGroup(u8* rollouts, u32 id, DataRef* base = nullptr)
{
    const Group* found = nullptr;
    if (id)
        EachGroup(rollouts, [&](const Group& g, const DataRef& at) {
            if (g.id != id)
                return false;
            found = &g;
            if (base)
                *base = at;
            return true;
        });
    return found;
}

const Group* Kits(u8* rollouts, u32 car) { return FindGroup(rollouts, car); }

const Group* Parts(u8* rollouts, u32 car, u32 kind) { return car ? FindGroup(rollouts, PartGroupId(car, kind)) : nullptr; }

const Group* Paints(u8* rollouts, u32 car)
{
    void* list = rollouts ? Field<void*>(rollouts, kCarList) : nullptr;
    const u32* entry = list ? CarEntry(list, nullptr, car) : nullptr;
    return entry ? FindGroup(rollouts, entry[13]) : nullptr;
}

template <class Match> const Pack* FindPack(const Group* g, Match match)
{
    for (u32 k = 0; g && k < g->count; ++k)
        if (g->packs[k] && match(*g->packs[k]))
            return g->packs[k];
    return nullptr;
}

const Pack* PackById(const Group* g, u32 id)
{
    return id ? FindPack(g, [&](const Pack& p) { return p.id == id; }) : nullptr;
}

// the looks
void LoadLooks()
{
    Ini ini;
    if (!ini.Load(g_cfg.looks))
        return;
    for (const auto& [sec, kvs] : ini.ordered)
        for (const auto& [k, v] : kvs) {
            const u32 id = std::strtoul(k.c_str(), nullptr, 10);
            char* rest = nullptr;
            const u32 first = std::strtoul(v.c_str(), &rest, 10);
            const auto next = [&](u32 none) { return *rest == ',' ? std::strtoul(rest + 1, &rest, 10) : none; };
            const auto percents = [&](auto& out) {
                out[0] = std::min(first, 100u);
                for (size_t n = 1; n < out.size(); ++n)
                    out[n] = std::min<u32>(next(out[n]), 100);
            };
            if (sec == "looks") {
                Look& look = g_looks[id];
                look.kit = first;
                look.paint = next(0);
                for (u32& part : look.parts)
                    part = next(0);
            } else if (sec == "autosculpt") {
                g_pulled[id] = std::min(first, 100u);
            } else if (sec == "stance") {
                percents(g_tunings[id].stance);
            } else if (sec == "exhaust note") {
                percents(g_tunings[id].note);
            } else if (sec == "engine sound") {
                g_tunings[id].sound = first;
            }
        }
}

bool g_online = false;

void Tune(u32 key, const Tuning& t)
{
    SetStance(key, StanceOf(t.stance));
    SetNote(key, NoteOf(t.note));
    SetSound(key, t.sound);
}
void Tune(u32 car) { Tune(car, g_tunings[car]); }

DWORD g_saveDue = 0;   // when to save what the sliders changed, so it's not on every step

void SaveLooks()
{
    std::string s = "; Everything you picked in Customize Car for each car.\r\n"
                    "; If you delete a line, that car goes back to stock.\r\n[Looks]\r\n";
    for (const auto& [car, look] : g_looks) {
        s += Fmt("%u = %u,%u", car, look.kit, look.paint);
        for (const u32 part : look.parts)
            s += Fmt(",%u", part);
        s += "\r\n";
    }
    if (!g_pulled.empty())
        s += "\r\n; how far the Autosculpt zones are pulled, in percent\r\n[Autosculpt]\r\n";
    for (const auto& [zone, percent] : g_pulled)
        s += Fmt("%u = %u\r\n", zone, percent);
    const auto percents = [&](const char* section, const auto& sliders, auto Tuning::*set) {
        s += Fmt("\r\n[%s]\r\n;", section);
        for (const TuneSlider& t : sliders)
            s += Fmt(" %s (%u),", t.name, t.stock);
        s.back() = '\r';
        s += '\n';
        for (const auto& [car, tuning] : g_tunings) {
            std::string list;
            for (const u32 percent : tuning.*set)
                list += Fmt(",%u", percent);
            s += Fmt("%u = %s\r\n", car, list.c_str() + 1);
        }
    };
    if (!g_tunings.empty()) {
        percents("Stance", kStanceSet, &Tuning::stance);
        percents("Exhaust Note", kNoteSet, &Tuning::note);
        s += "\r\n; the number of the car it gets its engine sound from, 0 = stock\r\n[Engine Sound]\r\n";
        for (const auto& [car, tuning] : g_tunings)
            s += Fmt("%u = %u\r\n", car, tuning.sound);
    }
    g_saveDue = 0;
    if (!WriteWholeFile(g_cfg.looks, Bytes(s.begin(), s.end())))
        Say("customize: couldn't write " + g_cfg.looks.u8string());
}

// parts
// By part group number. It's the first option until the game's data is there.
using ShownOptions = std::array<u8, kMaxPartGroups + 1>;
ShownOptions g_shownOption, g_shownOn[kMostVehicles], g_shownStock;   // what you picked, online by vehicle, and stock
// what the drawing code uses for each vehicle, then for anything that isn't one
const u8* g_shownRows[kMostVehicles + 1];
bool g_partsKnown = false;

// Fills in which parts to show. lookOf(car) gives the look that has them, or null for stock.
template <class LookOf> bool ChooseParts(ShownOptions& out, LookOf lookOf)
{
    return EachGroup(Rollouts(), [&](const Group& g, const DataRef&) {
        if (!(g.id & kPartGroups) || g.id == SculptGroupId(PartGroupCar(g.id)))
            return false;
        const auto n = g_cfg.partNumbers.find(g.id);
        if (n == g_cfg.partNumbers.end() || n->second > kMaxPartGroups)
            return false;
        const Look* look = lookOf(PartGroupCar(g.id));
        const u32 kind = PartGroupKind(g.id);
        u8 shown = 0;
        for (u8 k = 0; look && kind < kPartKindCount && k < g.count; ++k)
            if (g.packs[k] && g.packs[k]->id == look->parts[kind])
                shown = k;
        out[n->second] = shown;
        return false;
    });
}

const Look* LookOf(u32 car)
{
    const auto it = g_looks.find(car);
    return it != g_looks.end() ? &it->second : nullptr;
}

void ShowParts() { g_partsKnown = ChooseParts(g_shownOption, LookOf); }

// whether the drawing code goes by vehicle
void ShowByVehicle(bool on)
{
    for (u32 k = 0; k < kMostVehicles; ++k)
        g_shownRows[k] = on ? g_shownOn[k].data() : g_shownOption.data();
    g_shownRows[kMostVehicles] = on ? g_shownStock.data() : g_shownOption.data();
}

void* g_drawModel;   // runs the instructions we replaced, then carries on with the model
void* g_nextModel;   // 0x8EA8BA, where the loop goes to the next model

// Inside the loop over a car's body models. edx is the model, ebx what's being drawn (its vehicle is at +29Ch), and
// eax, ecx and the flags are free here.
__declspec(naked) void DrawModelHook()
{
    static_assert(kModelMark == 0x1A && kMaxOptions == 32 && kMostVehicles == 16, "the code below counts on these");
    __asm {
        movzx ecx, word ptr [edx + 1Ah]
        test ecx, ecx
        jz draw
        mov eax, [ebx + 29Ch]
        cmp eax, 16
        jb known
        mov eax, 16
    known:
        mov eax, g_shownRows[eax * 4]
        shr ecx, 5
        mov al, [eax + ecx]
        mov cl, [edx + 1Ah]
        and cl, 31
        cmp al, cl
        jne skip
    draw:
        jmp dword ptr [g_drawModel]
    skip:
        jmp dword ptr [g_nextModel]
    }
}

void* g_drawWheel;   // same thing for the loop over a wheel's models, which continues at 0x8E5C21
void* g_nextWheel;

// esi is the model, [ebp + 8] what's being drawn, and edx and the flags are free here
__declspec(naked) void DrawWheelHook()
{
    __asm {
        movzx edx, word ptr [esi + 1Ah]
        test edx, edx
        jz draw
        push eax
        mov eax, [ebp + 8]
        mov eax, [eax + 29Ch]
        cmp eax, 16
        jb known
        mov eax, 16
    known:
        mov eax, g_shownRows[eax * 4]
        shr edx, 5
        mov al, [eax + edx]
        mov dl, [esi + 1Ah]
        and dl, 31
        cmp al, dl
        pop eax
        jne skip
    draw:
        jmp dword ptr [g_drawWheel]
    skip:
        jmp dword ptr [g_nextWheel]
    }
}

// Autosculpt
u32 g_sculptPage = 0;   // which page the sliders are for (ListedGroup): the bodykit or part you picked last

u32 PercentOf(const SculptZone& z)
{
    const auto it = g_pulled.find(z.pack);
    return it != g_pulled.end() ? it->second : z.start;
}

void Pull(const SculptZone& z, u32 percent) { PullZone(static_cast<size_t>(&z - g_cfg.sculpt.zones.data()), percent / 100.0f); }
void Pull(const SculptZone& z) { Pull(z, PercentOf(z)); }

// the file a car with this look is using, either the car's or its kit's
u32 CarFile(u8* rollouts, u32 car, const Look* look)
{
    const Pack* kit = look ? PackById(Kits(rollouts, car), look->kit) : nullptr;
    return kit ? kit->livery : car;
}
u32 CarFile(u8* rollouts, u32 car) { return CarFile(rollouts, car, LookOf(car)); }

// whether a zone is for the kit or one of the parts that a look has on
bool IsOn(const SculptZone& z, const Look& look, const ShownOptions& shown)
{
    const u32 file = CarFile(Rollouts(), z.car, &look);
    if (z.shows.count({file, u16{0}}))
        return true;
    for (u32 kind = 0; kind < kPartKindCount; ++kind)
        if (const auto n = g_cfg.partNumbers.find(PartGroupId(z.car, kind)); n != g_cfg.partNumbers.end() && n->second <= kMaxPartGroups)
            if (z.shows.count({file, PartMark(n->second, shown[n->second])}))
                return true;
    return false;
}

// The zones for what a page lists. Page 0 is the car's kits, and the others are options for one kind of part.
std::vector<const SculptZone*> ZonesOf(u8* rollouts, u32 car, u32 page, u32 option)
{
    std::pair<u32, u16> place = {0, 0};
    if (page) {
        const auto n = g_cfg.partNumbers.find(PartGroupId(car, page - 1));
        if (n == g_cfg.partNumbers.end())
            return {};
        place = {CarFile(rollouts, car), PartMark(n->second, option)};
    } else if (const Group* kits = Kits(rollouts, car); kits && option < kits->count && kits->packs[option]) {
        place.first = kits->packs[option]->livery;
    }
    std::vector<const SculptZone*> out;
    for (const SculptZone& z : g_cfg.sculpt.zones)
        if (car && z.car == car && z.shows.count(place))
            out.push_back(&z);
    return out;
}

// the zones on the Autosculpt page, which are the ones for the kit or part that's on the car
std::vector<const SculptZone*> SliderZones(u8* rollouts)
{
    const u32 car = ChosenCar(rollouts), file = CarFile(rollouts, car);
    u32 option = 0;
    if (g_sculptPage) {
        const auto n = g_cfg.partNumbers.find(PartGroupId(car, g_sculptPage - 1));
        option = n != g_cfg.partNumbers.end() ? g_shownOption[n->second] : 0;
    } else if (const Group* kits = Kits(rollouts, car)) {
        while (option < kits->count && !(kits->packs[option] && kits->packs[option]->livery == file))
            ++option;
    }
    return ZonesOf(rollouts, car, g_sculptPage, option);
}

bool InPursuit()
{
    u8 chase = 0;
    if (u8* player = Player())
        InChase(player, &chase);
    return chase != 0;
}

// null if there's no car in it
u8* LoadedVehicle(int vehicle)
{
    void* manager = Field<void*>(At(kCarManager), 0);
    u8* vehicles = manager ? Field<u8*>(manager, 4) : nullptr;
    if (!vehicles || vehicle < 0 || vehicle >= static_cast<int>(kMostVehicles))
        return nullptr;
    u8* v = vehicles + kVehicleBase + kVehicleSize * vehicle;
    return v[kVehicleLoaded] ? v : nullptr;
}
bool IsLoaded(int vehicle) { return LoadedVehicle(vehicle) != nullptr; }

u32 VehicleCar(int vehicle)
{
    u8* v = LoadedVehicle(vehicle);
    return v ? Field<u32>(v, kVehicleCar) : 0;
}

// the paint on a loaded vehicle, 0 if we can't tell
u32 PaintOf(int vehicle)
{
    if (!IsLoaded(vehicle))
        return 0;
    DataRef ref = {};
    VehiclePaint(&ref, vehicle);
    u8* data = ref.res ? Field<u8*>(ref.res, 40) : nullptr;
    return data ? Field<u32>(data + ref.off, kPaintId) : 0;
}

// hooks
using SwapCarFn = int(__stdcall*)(int vehicle, u32 car, u32 flag);                    // 0x844580
using SwapLiveryFn = int(__stdcall*)(int vehicle, u32 car, u32 livery, u32 flag);     // 0x8445D0
using SelectPackFn = u32(__fastcall*)(u8* rollouts, void*, u32 id);                    // 0x68C480
using RegisterFn = int(__fastcall*)(void* self, void*, u8* registry);                  // 0x68BDB0
using LiveriesFn = int(__fastcall*)(u8* rollouts, void*);                              // 0x684710
using EnterFn = void(__fastcall*)(u8* state, void*);                                   // 0x7760B0
using IsNewFn = u32(__fastcall*)(void* progression, void*, u32 id);                    // 0x6FC810
using SpotsFn = char(__fastcall*)(u8* spots, void*);                                    // 0x7615F0
using DriveFn = char(__fastcall*)(u8* drive, void*, const char* event, const char* argument);   // 0x8179D0
using DriveUpdateFn = void(__fastcall*)(u8* drive, void*, int a, float seconds, int b);     // 0x8183B0
using ButtonsFn = u32(__fastcall*)(u8* buttons, void*, void* pads);                     // 0x7F50E0
using TellFn = u32(__fastcall*)(u8* events, void*, u32 widget, const char* event, const char* argument);   // 0x7EE0A0
using HashFn = u32(__cdecl*)(const char* text);                                          // 0x9ED180
using RequestFn = void*(__fastcall*)(void* self, void*, int a, u32 car, u32 livery, const void* b, const void* c,
                                     const void* d, int e, int f, u8* result);         // 0x66BF90
using FirstCarFn = char(__fastcall*)(u8* profile, void*, u32 car, u32 livery, const void* place, const void* direction);   // 0x6CD550
using TakenPaintFn = u32*(__fastcall*)(void* swap, void*, u32* out);                      // 0x742500
using SpotAllowedFn = char(__fastcall*)(u8* spot, void*, u8* game);                       // 0x742400
using StateFn = int(__fastcall*)(u8* state, void*);                                       // 0x7580E0, 0x75C5D0 and 0x8134C0
using PartySearchFn = int(__cdecl*)();                                                    // 0x6747D0
SwapCarFn g_swapCar;
SwapLiveryFn g_swapLivery;
SelectPackFn g_selectPack;
RegisterFn g_register;
LiveriesFn g_liveries;
EnterFn g_enter;
IsNewFn g_isNew;
SpotsFn g_spots;
RequestFn g_request;
FirstCarFn g_firstCar;
TakenPaintFn g_takenPaint;
SpotAllowedFn g_spotAllowed;
StateFn g_startSearch, g_search, g_onlineCars;
PartySearchFn g_partySearch;
DriveFn g_drive;
DriveUpdateFn g_driveUpdate;
ButtonsFn g_buttons;
TellFn TellWidget;
HashFn Hash;

constexpr DWORD kKitLoadTime = 10000;    // ms. The most that parked cars wait for a kit to load
DWORD g_kitChosenAt = 0;
u32 g_firstPaint = 0;                    // for the car you enter the world in, once it's loaded
bool g_firstKit = false;                 // we didn't know the kits yet at that point, so it switches to its kit later
bool g_kitLoading = false;
std::map<u8*, u32> g_spotPaints;         // paints for parked cars that are still loading, by spot

// how to load a car so it looks the way somebody set it up
struct Outfit {
    u32 livery = 0;   // the livery or paint to load it with, 0 for none
    u32 paint = 0;    // the paint to add once it has a vehicle, 0 for none
};

// Everybody you're online with, by number. You're one of them.
struct Driver {
    int vehicle = -1;
    u32 car = 0;
    std::string text;       // what their game said about the car
    CarBuild build;
    bool shown = false;     // it's on their vehicle
    Outfit worn;            // what we last loaded that with
};
std::array<Driver, kMaxPlayers> g_drivers;

const Look kStockLook;

// What a player picked for a car that their vehicle is turning into. Null if it isn't a player's or the car doesn't have
// anything to pick.
const Look* LookFor(int vehicle, u32 car)
{
    if (vehicle < 0 || !g_cfg.cars.count(car))
        return nullptr;
    const auto drives = [&](u8* profile) { return profile && Field<int>(profile, kProfileVehicle) == vehicle; };
    const Look* look = LookOf(car);
    if (drives(Player()))
        return look ? look : &kStockLook;
    for (u32 k = 0; k < kMaxPlayers && Online(); ++k)
        if (drives(ProfileOf(k)))
            return g_drivers[k].build.car == car ? &g_drivers[k].build.look : &kStockLook;
    return nullptr;
}

// asked: the livery or paint the game wants, 0 for none. Only used if nothing was picked
Outfit OutfitOf(const Look& look, u32 car, u32 asked)
{
    u8* rollouts = Rollouts();
    const Group *kits = Kits(rollouts, car), *paints = Paints(rollouts, car);
    const Pack* kit = PackById(kits, look.kit);
    const Pack* paint = PackById(paints, look.paint);
    const bool askedKit = asked && FindPack(kits, [&](const Pack& p) { return p.livery == asked; });
    // somebody's copy of an addon car can have a kit that yours doesn't, and the game would wait for it forever
    if (Online() && IsAddon(car) && !askedKit && !FindPack(paints, [&](const Pack& p) { return p.Look() == asked; }))
        asked = 0;
    const u32 paintId = paint ? paint->Look() : askedKit ? 0 : asked;
    if (kits)
        return {kit ? kit->livery : askedKit ? asked : car, paintId};
    return {paintId, 0};
}

// the kit and paint you picked for a car, null if you didn't
const Look* PickedLook(u32 car)
{
    const Look* look = LookOf(car);
    return look && (look->kit || look->paint) && g_cfg.cars.count(car) ? look : nullptr;
}

int SwapWithLook(const Look& look, int vehicle, u32 car, u32 asked, u32 flag)
{
    u8* player = Player();
    if (player && Field<int>(player, kProfileVehicle) == vehicle) {
        g_firstPaint = 0;
        g_firstKit = false;
    }
    const Outfit o = OutfitOf(look, car, asked);
    for (Driver& d : g_drivers)
        if (d.vehicle == vehicle)
            d.worn = o;
    if (!o.livery)
        return g_swapCar(vehicle, car, flag);
    const int r = g_swapLivery(vehicle, car, o.livery, flag);
    if (o.paint)
        SetPaint(vehicle, o.paint);
    return r;
}

// online
bool IsPublic()
{
    u8* game = Game();
    return game && Field<u32>(game, kGameVisibility) == kPublic;
}

u32 OwnNumber()
{
    u32 k = kMaxPlayers;
    Player(&k);
    return k;
}

// whether everybody you're with has the car
bool MayDrive(u32 car)
{
    return !IsAddon(car) || !InLobby(Session()) || (!IsPublic() && LobbyHas(Session(), OwnNumber(), car));
}

u32 OwnLivery(u8* rollouts) { return Field<u32>(rollouts, kChosenLivery + kChosenSize * OwnNumber()); }

// Switches you to the game's first car if somebody in the lobby doesn't have yours. False if it didn't have to or
// couldn't. The caller loads the car.
bool LeaveAddonCar(u32 car)
{
    if (MayDrive(car))
        return false;
    u8* rollouts = Rollouts();
    const DataRef options = Field<DataRef>(Field<u8*>(Field<u8*>(At(kGameOptions), 0), 40) + Field<u32>(At(kGameOptions), 4), 52);
    TakeCar(rollouts, nullptr, Field<u32>(Field<u8*>(options.res, 40) + options.off, 192));
    const bool done = !IsAddon(OwnCar(rollouts));
    Say(Fmt("online: not everybody here has addon car %u, so you %s %u", car, done ? "get car" : "should change from car", OwnCar(rollouts)));
    return done;
}

// runs every frame, since somebody without the car can join at any time
void WatchLobby()
{
    static DWORD tried = 0;
    u8* session = Session();
    u8* player = Player();
    UpdateLobby(session, OwnNumber());
    const u32 car = OwnCar(Rollouts());
    if (!player || !IsAddon(car) || !InLobby(session) || GetTickCount() - tried < 3000 || (!IsPublic() && LobbySettles()))
        return;
    const int vehicle = Field<int>(player, kProfileVehicle);
    if (!IsLoaded(vehicle) || MayDrive(car))
        return;
    tried = GetTickCount();
    if (!LeaveAddonCar(car))
        return;
    if (const u32 livery = OwnLivery(Rollouts()))
        g_swapLivery(vehicle, OwnCar(Rollouts()), livery, 1);
    else
        g_swapCar(vehicle, OwnCar(Rollouts()), 1);
}

// the list of cars you can pick online, sorted by manufacturer
constexpr u32 kMakerCount = 192, kMakers = 200, kMakerSize = 24, kMakerCars = 8, kMakerCarSize = 56, kMakerCar = 40;

// removes the items from a list that drop(item) says to
template <class Drop> void Shorten(u16& count, u8* items, u32 size, Drop drop)
{
    u16 kept = 0;
    for (u16 k = 0; k < count; ++k)
        if (!drop(items + size * k)) {
            if (kept != k)
                std::memcpy(items + size * kept, items + size * k, size);
            ++kept;
        }
    count = kept;
}

int __fastcall OnlineCarsHook(u8* menu, void*)
{
    const int r = g_onlineCars(menu, nullptr);
    Shorten(Field<u16>(menu, kMakerCount), Field<u8*>(menu, kMakers), kMakerSize, [](u8* maker) {
        Shorten(Field<u16>(maker, 0), Field<u8*>(maker, kMakerCars), kMakerCarSize,
                [](u8* car) { return !MayDrive(Field<u32>(car, kMakerCar)); });
        return Field<u16>(maker, 0) == 0;
    });
    return r;
}

// public matches are full of strangers who won't have the car
bool KeepOutOfPublic()
{
    const u32 car = OwnCar(Rollouts());
    if (!IsAddon(car))
        return false;
    Say(Fmt("online: you can't join a public match in addon car %u", car));
    return true;
}

constexpr u32 kSearchRequest = 80, kSearchResult = 16, kSearchFound = 128, kFailed = 0x117AA58;

int __fastcall StartSearchHook(u8* search, void*) { return KeepOutOfPublic() ? 0 : g_startSearch(search, nullptr); }

int __fastcall SearchHook(u8* search, void*)
{
    if (Field<u32>(search, kSearchRequest) || InLobby(Session()) || !IsAddon(OwnCar(Rollouts())))
        return g_search(search, nullptr);
    Field<u64>(search, kSearchResult) = Field<u64>(At(kFailed), 0);
    search[kSearchFound] = 0;
    return 1;
}

int __cdecl PartySearchHook() { return KeepOutOfPublic() ? 0 : g_partySearch(); }

u8 __cdecl InAddonCar(u8* rollouts, u8* out, int)
{
    *out = IsAddon(OwnCar(rollouts));
    return 1;
}

// the livery of the kit you picked for a car, 0 for stock
u32 ChosenKit(u32 car)
{
    const auto it = g_looks.find(car);
    if (it == g_looks.end() || !g_cfg.cars.count(car) || Online())
        return 0;
    const Pack* kit = PackById(Kits(Rollouts(), car), it->second.kit);
    return kit && kit->livery != car ? kit->livery : 0;
}

int __stdcall SwapCarHook(int vehicle, u32 car, u32 flag)
{
    // the car you get out of keeps its kit. The game already puts the paint back on
    if (_ReturnAddress() == At(kLeftCarReturn))
        if (const u32 kit = ChosenKit(car))
            return g_swapLivery(vehicle, car, kit, flag);
    const Look* look = LookFor(vehicle, car);
    return look ? SwapWithLook(*look, vehicle, car, 0, flag) : g_swapCar(vehicle, car, flag);
}

int __stdcall SwapLiveryHook(int vehicle, u32 car, u32 livery, u32 flag)
{
    const Look* look = LookFor(vehicle, car);
    return look ? SwapWithLook(*look, vehicle, car, livery, flag) : g_swapLivery(vehicle, car, livery, flag);
}

// A parked car that's coming into range. Its paint has to wait until the game has a vehicle for it.
void* __fastcall RequestHook(void* self, void*, int a, u32 car, u32 livery, const void* b, const void* c, const void* d,
                             int e, int f, u8* result)
{
    const Look* look = _ReturnAddress() == At(kSpotCarReturn) && !Online() ? PickedLook(car) : nullptr;
    if (look) {
        const Outfit o = OutfitOf(*look, car, livery);
        g_spotPaints[result - kSpotRequest] = o.paint;
        livery = o.livery;
    }
    return g_request(self, nullptr, a, car, livery, b, c, d, e, f, result);
}

// Your car is gone while its kit loads, and the game can't find all the nearby jack spots without it. It would remove
// the cars parked there and load them again, so we make it wait, same as it does when you change cars.
bool KitLoads()
{
    if (!g_kitLoading)
        return false;
    u8* player = Player();
    if (!player || Online() || GetTickCount() - g_kitChosenAt > kKitLoadTime)
        return g_kitLoading = false;
    return !IsLoaded(Field<int>(player, kProfileVehicle));
}

// the paint the game puts on a car you take from a jack spot. This runs after everything else
u32* __fastcall TakenPaintHook(void* swap, void*, u32* out)
{
    g_takenPaint(swap, nullptr, out);
    const u32 car = ChosenCar(Rollouts());
    if (const Look* look = PickedLook(car))
        if (const Pack* paint = PackById(Paints(Rollouts(), car), look->paint))
            *out = paint->Look();
    return out;
}

// cars at the jack spots
u8* g_spotList = nullptr;   // the car swap behaviour's object

u8* SpotAt(u32 k) { return g_spotList + kSpots + kSpotSize * k; }

// Whether a spot has the car you're driving or just got out of. If you haven't found that spot yet it doesn't count,
// so you still can.
bool IsDuplicate(const u8* spot, u8* game)
{
    if (!g_cfg.hideDuplicates || !g_spotList || Online())
        return false;
    u8* tail = g_spotList + SpotCountOffset();
    const u32 count = Field<u32>(tail, 0), left = Field<u32>(tail, kSpotLeft), car = *reinterpret_cast<const u32*>(spot + kSpotCar);
    if (Field<u32>(tail, kSwapStep) && Field<u32>(tail, kSpotTaken) < count && spot == SpotAt(Field<u32>(tail, kSpotTaken)))
        return false;
    const bool leftHere = left < count && spot == SpotAt(left);
    if (!car || (car != OwnCar(Rollouts()) && (leftHere || left >= count || car != Field<u32>(SpotAt(left), kSpotCar))))
        return false;
    void* progress = Field<void*>(game, kGameProgress);
    void* entry = progress ? FindSpot(progress, nullptr, *reinterpret_cast<const u32*>(spot + kSpotId)) : nullptr;
    return !entry || leftHere || SpotFound(progress, nullptr, entry);
}

char __fastcall SpotAllowedHook(u8* spot, void*, u8* game)
{
    const char allowed = g_spotAllowed(spot, nullptr, game);
    if (!allowed || !IsDuplicate(spot, game))
        return allowed;
    spot[kSpotAllowed] = 0;
    return 0;
}

// Checks every spot at once when you get another car. The game only asks for one per frame, so it'd take seconds.
void SweepSpots(u8* spots)
{
    static std::array<u32, 3> last = {};
    g_spotList = spots;
    u8* tail = spots + SpotCountOffset();
    const u32 count = Field<u32>(tail, 0), left = Field<u32>(tail, kSpotLeft);
    const std::array<u32, 3> now = {OwnCar(Rollouts()), left, left < count ? Field<u32>(SpotAt(left), kSpotCar) : 0};
    if (now == last || !g_cfg.hideDuplicates)
        return;
    last = now;
    for (u32 k = 0; k < count; ++k)
        SpotAllowedHook(SpotAt(k), nullptr, Game());
}

// gives the car you enter the world in its look
char __fastcall FirstCarHook(u8* profile, void*, u32 car, u32 livery, const void* place, const void* direction)
{
    if (profile == Player()) {
        if (!g_partsKnown)   // SpotsHook does this too, but not until the car's been on screen for a bit
            ShowParts();
        if (LeaveAddonCar(car)) {
            car = OwnCar(Rollouts());
            livery = OwnLivery(Rollouts());
        } else if (const Look* look = PickedLook(car)) {
            const Outfit o = OutfitOf(*look, car, livery);
            g_firstPaint = o.paint;
            g_firstKit = look->kit && !Kits(Rollouts(), car);
            livery = o.livery;
            Say(Fmt("customize: entering the world in car %u with livery %u, paint %u%s", car, o.livery, o.paint,
                    g_firstKit ? "; its bodykit follows" : ""));
        }
    } else if (Online() && IsAddon(car)) {
        livery = OutfitOf(kStockLook, car, livery).livery;
    }
    for (u32 k = 0; k < kMaxPlayers; ++k)
        if (profile == ProfileOf(k))
            g_drivers[k] = {}, g_drivers[k].worn.livery = livery;
    return g_firstCar(profile, nullptr, car, livery, place, direction);
}

void FinishFirstCar()
{
    u8* player = g_firstPaint || g_firstKit ? Player() : nullptr;
    const int vehicle = player ? Field<int>(player, kProfileVehicle) : -1;
    const u32 car = player ? ChosenCar(Rollouts()) : 0;
    if (!car || !IsLoaded(vehicle))
        return;
    if (g_firstKit && Kits(Rollouts(), car)) {
        g_kitChosenAt = GetTickCount();
        g_kitLoading = true;
        const Look* look = LookOf(car);
        SwapWithLook(look ? *look : kStockLook, vehicle, car, g_firstPaint, 1);
    } else if (g_firstPaint) {
        SetPaint(vehicle, std::exchange(g_firstPaint, 0));
    }
}

bool g_chased = false;   // the cops were after you since the last time RestorePaint did its thing

// Driving through a repair shop repaints the car. Once the cops are gone this picks your paint again, same as the menu.
void RestorePaint()
{
    u8 *player = g_chased ? Player() : nullptr, *rollouts = Rollouts();
    const u32 now = player && !InPursuit() ? PaintOf(Field<int>(player, kProfileVehicle)) : 0;
    if (!now)
        return;
    g_chased = false;
    const u32 car = ChosenCar(rollouts);
    const auto look = g_looks.find(car);
    const Pack* paint = car && look != g_looks.end() ? PackById(Paints(rollouts, car), look->second.paint) : nullptr;
    if (!paint || paint->livery || paint->Paint() == now)
        return;
    Say(Fmt("customize: the pursuit is over, so car %u gets its paint %u back (it had %u)", car, paint->Paint(), now));
    g_selectPack(rollouts, nullptr, paint->id);
}

char __fastcall SpotsHook(u8* spots, void*)
{
    if (!g_partsKnown)
        ShowParts();
    if (g_saveDue && static_cast<int>(GetTickCount() - g_saveDue) >= 0)
        SaveLooks();
    FinishFirstCar();
    if (KitLoads())
        return 0;
    if (g_cfg.restorePaint)
        RestorePaint();
    SweepSpots(spots);
    const char r = g_spots(spots, nullptr);
    for (auto it = g_spotPaints.begin(); it != g_spotPaints.end();) {
        u8* spot = it->first;
        const bool here = spot >= spots + kSpots && spot < spots + kSpots + kSpotSize * Field<u32>(spots, SpotCountOffset());
        const u32 state = here ? Field<u32>(spot, kSpotState) : kSpotEmpty;
        if (state >= kSpotLoading && it->second)
            SetPaint(Field<int>(spot, kSpotVehicle), it->second);
        it = state == kSpotEmpty || state >= kSpotLoading ? g_spotPaints.erase(it) : std::next(it);
    }
    return r;
}

// which kind of part a pack is for, kPartKindCount if it's not one of the car's
u32 PartKindOf(u8* rollouts, u32 car, u32 id)
{
    u32 kind = 0;
    while (kind < kPartKindCount && !PackById(Parts(rollouts, car, kind), id))
        ++kind;
    return kind;
}

// whether a pack is a row on a slider page
bool IsSlider(u8* rollouts, u32 car, u32 id)
{
    for (const u32 menu : {SculptGroupId(car), kStanceMenu, kNoteMenu})
        if (PackById(FindGroup(rollouts, menu), id))
            return true;
    return false;
}

// runs when you pick a kit, part or paint in the menu
u32 __fastcall SelectPackHook(u8* rollouts, void*, u32 id)
{
    const u32 car = ChosenCar(rollouts);
    if (!car) {
        const u32 own = OwnCar(rollouts);
        if (g_cfg.cars.count(own) && PackById(Paints(rollouts, own), id)) {   // the game's menu for online
            g_looks[own].paint = id;
            SaveLooks();
        }
        return g_selectPack(rollouts, nullptr, id);
    }
    if (IsSlider(rollouts, car, id))
        return 0;   // DriveHook handles it
    if (const Pack* sound = PackById(FindGroup(rollouts, kSoundMenu), id)) {
        if (InPursuit())
            return 0;
        g_tunings[car].sound = sound->livery;
        Tune(car);
        SaveLooks();
        Say(Fmt("customize: car %u gets the engine sound of %u", car, sound->livery));
        return 0;
    }
    const Group *kits = Kits(rollouts, car), *paints = Paints(rollouts, car);
    const Pack* kit = PackById(kits, id);
    const u32 kind = PartKindOf(rollouts, car, id);
    if (!kit && kind == kPartKindCount && !PackById(paints, id))
        return g_selectPack(rollouts, nullptr, id);
    if (InPursuit())
        return 0;   // the menu locks these pages, but one that was already open just does nothing
    if (kit || kind < kPartKindCount)
        g_sculptPage = kit ? 0 : kind + 1;
    Look& look = g_looks[car];
    if (kind < kPartKindCount) {   // only changes what gets drawn, so there's nothing to load
        look.parts[kind] = id;
        SaveLooks();
        ShowParts();
        Say(Fmt("customize: car %u gets %s %u", car, kPartKinds[kind].one, id));
        return 0;
    }
    if (kit) {
        const Pack* now = PackById(kits, look.kit);
        if ((now ? now->livery : car) == kit->livery)
            return 0;   // it's already on, so loading the car again would just waste time
        look.kit = id;
        if (!PackById(paints, look.paint)) {   // keep the car's paint when the kit changes
            const u32 paint = PaintOf(Field<int>(Player(), kProfileVehicle));
            const Pack* p = FindPack(paints, [&](const Pack& q) { return paint && q.Paint() == paint; });
            look.paint = p ? p->id : 0;
        }
    } else {
        look.paint = id;
    }
    SaveLooks();
    Say(Fmt("customize: car %u gets %s %u", car, kit ? "bodykit file" : "paint",
            kit ? kit->livery : PackById(paints, id)->Look()));
    if (kit) {
        g_kitChosenAt = GetTickCount();
        g_kitLoading = true;
    }
    return g_selectPack(rollouts, nullptr, id);
}

// The sliders on a page for the car you have: how far each one is in percent, and how to set it.
struct Slider {
    u32 percent;
    std::function<void(u32 percent)> set;
};

template <class Set> void AddSliders(std::vector<Slider>& out, u32 car, Set Tuning::*set)
{
    const auto it = g_tunings.find(car);
    const Tuning now = it != g_tunings.end() ? it->second : Tuning();
    for (size_t k = 0; k < (now.*set).size(); ++k)
        out.push_back({(now.*set)[k], [=](u32 percent) {
                           (g_tunings[car].*set)[k] = percent;
                           Tune(car);
                       }});
}

std::vector<Slider> SlidersOf(u8* rollouts, u32 page)
{
    std::vector<Slider> out;
    const u32 car = ChosenCar(rollouts);
    if (page == kZoneSliders)
        for (const SculptZone* z : SliderZones(rollouts))
            out.push_back({PercentOf(*z), [=](u32 percent) {
                               g_pulled[z->pack] = percent;
                               Pull(*z);
                           }});
    else if (car && page == kStanceSliders)
        AddSliders(out, car, &Tuning::stance);
    else if (car && page == kNoteSliders)
        AddSliders(out, car, &Tuning::note);
    return out;
}

constexpr u32 kDriveOwner = 0x08, kDriveWidget = 0x10C4, kDriveEvents = 0x288, kDriveItem = 0x10CC, kDriveClosing = 0x1199,
              kDriveSources = 0x1014, kDriveItemType = 0x834 + 0xF4;   // in Easy Drive: the item under the cursor, and
                                                                       // the type of its first source
constexpr u32 kButtonCount = 0x10, kButtonList = 0x18, kButtonSize = 0x10C, kButtonData = 0xF8, kButtonId = 0x2C, kButtonRepeats = 0x35;
constexpr u32 kDriveRight = 1013209, kDriveLeft = 1013236;   // buttons
constexpr DWORD kHoldTime = 500;   // ms. Longer than the game takes to repeat a button (200, then every 100)
DWORD g_holdUntil = 0;             // you moved a slider, so the button repeats until this time
bool g_holding = false;

void MoveSlider(u8* drive, const Slider& s, bool pull)
{
    const u32 now = s.percent, to = pull ? std::min(now + kSculptStep, 100u) : now - std::min(now, kSculptStep);
    g_holding = true;
    g_holdUntil = GetTickCount() + kHoldTime;
    // the menu closes by itself if nothing happens in it for a while
    TellWidget(Field<u8*>(drive, kDriveOwner) + kDriveEvents, nullptr, Field<u32>(drive, kDriveWidget), "OnActivity", nullptr);
    if (to == now)
        return;
    s.set(to);
    g_saveDue = GetTickCount() + 1500;
}

char __fastcall DriveHook(u8* drive, void*, const char* event, const char* argument)
{
    u32 page = 0;
    if (event && !drive[kDriveClosing] && Field<u32>(drive, kDriveSources))
        while (page < kSliderPages && Field<u32>(drive, kDriveItemType) != Hash(kSliderItems[page]))
            ++page;
    else
        page = kSliderPages;
    if (page == kSliderPages)
        return g_drive(drive, nullptr, event, argument);
    const u32 what = Hash(event);
    const bool pull = what == Hash("SelectCurrentItem");
    if (!pull && what != Hash("GoBackTier")) {
        g_holding = false;   // you went to another row, so a button you're still holding stops there
        return g_drive(drive, nullptr, event, argument);
    }
    const int item = Field<int>(drive, kDriveItem);   // -1 right after the cursor moved
    const auto sliders = SlidersOf(Rollouts(), page);
    if (item >= 0 && item < static_cast<int>(sliders.size())) {
        if (!InPursuit())
            MoveSlider(drive, sliders[item], pull);
        return 1;
    }
    if (item < 0 && !sliders.empty())
        return 1;
    g_holding = false;
    if (page != kZoneSliders && pull && item == static_cast<int>(sliders.size())) {   // STOCK
        for (size_t k = 0; k < sliders.size() && !InPursuit(); ++k)
            sliders[k].set(page == kStanceSliders ? kStanceSet[k].stock : kNoteSet[k].stock);
        g_saveDue = GetTickCount() + 1500;
        return 1;
    }
    return g_drive(drive, nullptr, "GoBackTier", nullptr);   // it's the last row, so either button goes back
}

u32 __fastcall ButtonsHook(u8* buttons, void*, void* pads)
{
    if (g_holding && static_cast<int>(GetTickCount() - g_holdUntil) >= 0)
        g_holding = false;
    u8* list = Field<u8*>(buttons, kButtonList);
    for (u32 k = 0; k < Field<u16>(buttons, kButtonCount); ++k) {
        const DataRef& ref = Field<DataRef>(list, kButtonSize * k + kButtonData);
        u8* data = ref.res ? Field<u8*>(ref.res, 40) : nullptr;
        const u32 id = data ? Field<u32>(data + ref.off, kButtonId) : 0;
        if ((id == kDriveRight || id == kDriveLeft) && data[ref.off + kButtonRepeats] != static_cast<u8>(g_holding))
            data[ref.off + kButtonRepeats] = g_holding;
    }
    return g_buttons(buttons, nullptr, pads);
}

// The list that's open in Easy Drive, as the hash of its count property, and the row under the cursor.
// The first source starts at +0x834 with two paths of 0x78 bytes, one for its items and one for how many there are
// (0x817FB0). A path has its names at +0x40, one hash each.
constexpr u32 kDriveLength = 0x834 + 0x78 + 0x40;
u32 g_openList = 0;
int g_openRow = 0;

void __fastcall DriveUpdateHook(u8* drive, void*, int a, float seconds, int b)
{
    g_driveUpdate(drive, nullptr, a, seconds, b);
    const bool open = !drive[kDriveClosing] && Field<u32>(drive, kDriveSources) && Field<u32>(drive, kDriveLength) == Hash("Rollouts");
    const u32 list = open ? Field<u32>(drive, kDriveLength + 4) : 0;
    const int row = Field<int>(drive, kDriveItem);   // -1 right after the cursor moved
    if (list != g_openList || row >= 0)
        g_openRow = std::max(row, 0);
    g_openList = list;
}

const Group* OpenGroup(u8* rollouts)
{
    if (const u32 car = g_openList ? ChosenCar(rollouts) : 0) {
        if (g_openList == Hash(KIT_COUNT_PROPERTY))
            return Kits(rollouts, car);
        if (g_openList == Hash(SOUND_COUNT_PROPERTY))
            return FindGroup(rollouts, kSoundMenu);
        for (u32 kind = 0; kind < kPartKindCount; ++kind)
            if (g_openList == Hash(kPartKinds[kind].count))
                return Parts(rollouts, car, kind);
    }
    return Paints(rollouts, OwnCar(rollouts));
}

// 22 slots minus the 4 that jack spots can use. The menu shows 10 rows, so this always covers them.
constexpr size_t kMaxPictures = 18;
std::vector<u32> g_pictures;

// the game asks for this before the pictures
u8 __cdecl PictureCount(u8* rollouts, int* out, int)
{
    g_pictures.clear();
    const Group* g = OpenGroup(rollouts);
    const int count = g ? g->count : 0, row = std::min(g_openRow, count - 1);
    const auto add = [&](int k) {
        const u32 image = k >= 0 && k < count && g->packs[k] ? g->packs[k]->image : 0;
        if (image && g_pictures.size() < kMaxPictures && std::find(g_pictures.begin(), g_pictures.end(), image) == g_pictures.end())
            g_pictures.push_back(image);
    };
    for (int away = 0; away < count; ++away) {
        add(row - away);
        add(row + away);
    }
    *out = static_cast<int>(g_pictures.size());
    return 1;
}

u8 __cdecl PictureAt(u8*, u32* out, int index)
{
    *out = index >= 0 && index < static_cast<int>(g_pictures.size()) ? g_pictures[index] : 0;
    return 1;
}

constexpr u32 kPaintPictureAt = 0x69B8F0;   // the getter of AvailablePaints
using PictureFn = u8(__cdecl*)(u8* rollouts, u32* out, int index);
PictureFn g_paintPictureAt;

// the same for the game's other screens, which ask for all the paints
u8 __cdecl PaintPictureAt(u8* rollouts, u32* out, int index)
{
    if (index < static_cast<int>(kMaxPictures))
        return g_paintPictureAt(rollouts, out, index);
    *out = 0;
    return 1;
}

// The group a page lists for your car. Page 0 is its kits, and the others are a kind of part each.
template <u32 Page> u32 ListedGroup(u8* rollouts)
{
    const u32 car = ChosenCar(rollouts);
    return car && Page ? PartGroupId(car, Page - 1) : car;
}

// a page with only one thing to pick doesn't show, unless that one has Autosculpt
template <u32 Page> u8 __cdecl ListCount(u8* rollouts, int* out, int)
{
    const Group* g = FindGroup(rollouts, ListedGroup<Page>(rollouts));
    *out = g && (g->count > 1 || !ZonesOf(rollouts, ChosenCar(rollouts), Page, 0).empty()) ? g->count : 0;
    return 1;
}

// how many of the BODY PARTS links go anywhere
template <u32... Kind> int BodyPartLists(u8* rollouts, std::integer_sequence<u32, Kind...>)
{
    int count = 0, links = 0;
    ((ListCount<kFirstPageKinds + Kind + 1>(rollouts, &count, 0), links += count > 0), ...);
    return links;
}

u8 __cdecl BodyPartCount(u8* rollouts, int* out, int)
{
    *out = BodyPartLists(rollouts, std::make_integer_sequence<u32, kPartKindCount - kFirstPageKinds>());
    return 1;
}

template <u32 Page> u8 __cdecl ListSculpts(u8* rollouts, u8* out, int index)
{
    *out = index >= 0 && !InPursuit() && !ZonesOf(rollouts, ChosenCar(rollouts), Page, index).empty();
    return 1;
}

template <u32 Page> u8 __cdecl ListData(u8* rollouts, DataRef* out, int index)
{
    DataRef base = {};
    const Group* g = FindGroup(rollouts, ListedGroup<Page>(rollouts), &base);
    PackOut(out, base, g && index >= 0 && index < g->count ? g->packs[index] : nullptr);
    return 1;
}

void PackOut(DataRef* out, const DataRef& base, const Pack* pack)
{
    *out = pack ? DataRef{base.res, reinterpret_cast<u32>(pack) - base.off} : DataRef{nullptr, 0};
}

// the sliders, plus the row that closes the page
u8 __cdecl ZoneCount(u8* rollouts, int* out, int)
{
    *out = static_cast<int>(SliderZones(rollouts).size()) + 1;
    return 1;
}

u8 __cdecl ZoneData(u8* rollouts, DataRef* out, int index)
{
    const auto zones = SliderZones(rollouts);
    DataRef base = {};
    const Group* g = FindGroup(rollouts, SculptGroupId(ChosenCar(rollouts)), &base);
    const bool last = index == static_cast<int>(zones.size());
    PackOut(out, base, last && g && g->count ? g->packs[g->count - 1]
                       : index >= 0 && index < static_cast<int>(zones.size()) ? PackById(g, zones[index]->pack) : nullptr);
    return 1;
}

u8 __cdecl ZoneShares(u8* rollouts, float* out, int index)
{
    const auto zones = SliderZones(rollouts);
    *out = index >= 0 && index < static_cast<int>(zones.size()) ? PercentOf(*zones[index]) / 100.0f : -1.0f;
    return 1;
}

// The lists every car has: the STANCE and EXHAUST NOTE sliders (plus the rows that reset them and close the page),
// and ENGINE SOUND.
template <u32 Menu> u8 __cdecl TuneCount(u8* rollouts, int* out, int)
{
    const Group* g = ChosenCar(rollouts) ? FindGroup(rollouts, Menu) : nullptr;
    *out = g ? g->count : 0;
    return 1;
}

template <u32 Menu> u8 __cdecl TuneData(u8* rollouts, DataRef* out, int index)
{
    DataRef base = {};
    const Group* g = FindGroup(rollouts, Menu, &base);
    PackOut(out, base, g && index >= 0 && index < g->count ? g->packs[index] : nullptr);
    return 1;
}

template <u32 Page> u8 __cdecl TuneShares(u8* rollouts, float* out, int index)
{
    const auto sliders = SlidersOf(rollouts, Page);
    *out = index >= 0 && index < static_cast<int>(sliders.size()) ? sliders[index].percent / 100.0f : -1.0f;
    return 1;
}

// how many of the TUNING links go anywhere
u8 __cdecl TunePages(u8* rollouts, int* out, int)
{
    int count = 0, links = 0;
    for (const auto page : {&TuneCount<kStanceMenu>, &TuneCount<kSoundMenu>, &TuneCount<kNoteMenu>}) {
        page(rollouts, &count, 0);
        links += count > 0;
    }
    *out = links;
    return 1;
}

// The game has a table for 1108 property getters and uses up to 1103 of them. It looks them up as table[slot] with a
// 32-bit slot and no bounds check, so ours stay in g_getters and use slots that point there. That way the table never
// fills up. The table of names has room for 1810.
constexpr u32 kGetters = 4 * 19980, kGetterCount = 4 * 21088, kNameCount = 4 * 18389, kMaxNames = 1810;
constexpr u32 kListGetters = 3;
constexpr u32 kOtherGetters = 7;
void* g_getters[kListGetters * (4 + kPartKindCount) + kOtherGetters];

constexpr int kBool = 9, kFloat = 8;

// Sends the next getters to these slots, until you set the count back to what this returns.
u32 GettersTo(u8* registry, void** slots)
{
    return std::exchange(Field<u32>(registry, kGetterCount), (reinterpret_cast<u32>(slots) - reinterpret_cast<u32>(registry) - kGetters) / 4);
}

// adds the length of a list, as the same kind of property as NumAvailablePaints
void AddCount(u8* registry, const char* name, void* count)
{
    AddProperty(registry, nullptr, "RolloutManager", name, nullptr, count, 1, 1, 1, name);
}

// adds a list's properties: its length, its items, and one more thing for each item
void AddList(u8* registry, void** slots, const char* countName, const char* dataName, const char* moreName, void* count, void* data,
             void* more, int moreKind)
{
    const u32 kept = GettersTo(registry, slots);
    AddCount(registry, countName, count);
    AddProperty(registry, nullptr, "RolloutManager", dataName, nullptr, data, -1, 26, 2, dataName);   // same as AvailablePaintData
    AddProperty(registry, nullptr, "RolloutManager", moreName, nullptr, more, -1, moreKind, 2, moreName);
    Field<u32>(registry, kGetterCount) = kept;
}

template <u32... Kind> void AddLists(u8* registry, std::integer_sequence<u32, Kind...>)
{
    AddList(registry, g_getters, KIT_COUNT_PROPERTY, KIT_DATA_PROPERTY, KIT_SCULPTS_PROPERTY, (void*)&ListCount<0>, (void*)&ListData<0>,
            (void*)&ListSculpts<0>, kBool);
    (AddList(registry, g_getters + kListGetters * (Kind + 1), kPartKinds[Kind].count, kPartKinds[Kind].data, kPartKinds[Kind].sculpts,
             (void*)&ListCount<Kind + 1>, (void*)&ListData<Kind + 1>, (void*)&ListSculpts<Kind + 1>, kBool), ...);
    AddList(registry, g_getters + kListGetters * (sizeof...(Kind) + 1), ZONE_COUNT_PROPERTY, ZONE_DATA_PROPERTY, ZONE_SHARES_PROPERTY,
            (void*)&ZoneCount, (void*)&ZoneData, (void*)&ZoneShares, kFloat);
    AddList(registry, g_getters + kListGetters * (sizeof...(Kind) + 2), STANCE_COUNT_PROPERTY, STANCE_DATA_PROPERTY, STANCE_SHARES_PROPERTY,
            (void*)&TuneCount<kStanceMenu>, (void*)&TuneData<kStanceMenu>, (void*)&TuneShares<kStanceSliders>, kFloat);
    AddList(registry, g_getters + kListGetters * (sizeof...(Kind) + 3), NOTE_COUNT_PROPERTY, NOTE_DATA_PROPERTY, NOTE_SHARES_PROPERTY,
            (void*)&TuneCount<kNoteMenu>, (void*)&TuneData<kNoteMenu>, (void*)&TuneShares<kNoteSliders>, kFloat);
    const u32 kept = GettersTo(registry, std::end(g_getters) - kOtherGetters);
    AddProperty(registry, nullptr, "RolloutManager", ADDON_PROPERTY, nullptr, (void*)&InAddonCar, 1, kBool, 1, ADDON_PROPERTY);
    AddCount(registry, SOUND_COUNT_PROPERTY, (void*)&TuneCount<kSoundMenu>);
    AddProperty(registry, nullptr, "RolloutManager", SOUND_DATA_PROPERTY, nullptr, (void*)&TuneData<kSoundMenu>, -1, 26, 2, SOUND_DATA_PROPERTY);
    AddCount(registry, PICTURE_COUNT_PROPERTY, (void*)&PictureCount);
    AddProperty(registry, nullptr, "RolloutManager", PICTURES_PROPERTY, nullptr, (void*)&PictureAt, -1, 15, 2, PICTURES_PROPERTY);   // same as AvailablePaints
    AddCount(registry, BODY_COUNT_PROPERTY, (void*)&BodyPartCount);
    AddCount(registry, TUNE_COUNT_PROPERTY, (void*)&TunePages);
    Field<u32>(registry, kGetterCount) = kept;
}

int __fastcall RegisterHook(void* self, void*, u8* registry)
{
    static_assert(sizeof(void*) == 4);
    const int r = g_register(self, nullptr, registry);
    if (Field<u32>(registry, kNameCount) + std::size(g_getters) > kMaxNames) {
        Say("customize: the game ran out of room for the bodykit and part lists, so those pages won't show up");
        return r;
    }
    AddLists(registry, std::make_integer_sequence<u32, kPartKindCount>());
    for (u32 k = 0; k < Field<u32>(registry, kGetterCount); ++k)
        if (void*& getter = Field<void*>(registry, kGetters + 4 * k); getter == At(kPaintPictureAt)) {
            g_paintPictureAt = reinterpret_cast<PictureFn>(getter);
            getter = (void*)&PaintPictureAt;
        }
    Say("customize: the bodykit and part lists are ready");
    return r;
}

// the game thinks kits are liveries, so without this they'd show on the mods page too
int __fastcall LiveriesHook(u8* rollouts, void*)
{
    const u32 car = ChosenCar(rollouts);
    return car && !g_cfg.stock.count(car) ? 0 : g_liveries(rollouts, nullptr);
}

// everything you picked for a car
CarBuild BuildOf(u32 car)
{
    CarBuild b;
    b.car = car;
    if (const Look* look = LookOf(car))
        b.look = *look;
    if (const auto t = g_tunings.find(car); t != g_tunings.end())
        b.tuning = t->second;
    for (const SculptZone& z : g_cfg.sculpt.zones)
        if (const auto p = g_pulled.find(z.pack); z.car == car && p != g_pulled.end() && IsOn(z, b.look, g_shownOption))
            b.pulled.insert(*p);
    return b;
}

// Everybody with the same car and kit shares its meshes, so they can only have one shape. Yours comes first.
void PullForEverybody()
{
    const u32 own = OwnNumber();
    for (const SculptZone& z : g_cfg.sculpt.zones) {
        u32 percent = z.start;
        for (u32 n = 0; n <= kMaxPlayers; ++n) {
            const u32 k = n ? n - 1 : own;
            const Driver* d = k < kMaxPlayers ? &g_drivers[k] : nullptr;
            if (!d || !d->shown || d->car != z.car || d->build.car != z.car || !IsOn(z, d->build.look, g_shownOn[d->vehicle]))
                continue;
            if (const auto p = d->build.pulled.find(z.pack); p != d->build.pulled.end())
                percent = p->second;
            break;
        }
        Pull(z, percent);
    }
}

// puts a build on a vehicle, all except its kit and paint. Null for stock. False if the game's data isn't there yet
bool ShowOn(u32 vehicle, const CarBuild* b)
{
    if (!ChooseParts(g_shownOn[vehicle], [&](u32 car) { return b && b->car == car ? &b->look : nullptr; }))
        return false;
    Tuning t = b ? b->tuning : Tuning{};
    if (!FindPack(FindGroup(Rollouts(), kSoundMenu), [&](const Pack& p) { return p.livery == t.sound; }))
        t.sound = 0;
    Tune(kVehicleKeys + vehicle, t);
    return true;
}

// loads the kit and paint of a build that got here after the car
void Dress(Driver& d, const Look& look)
{
    u8* rollouts = Rollouts();
    const bool kits = Kits(rollouts, d.car) != nullptr;
    const Outfit worn = d.worn;
    const u32 had = kits ? worn.paint : worn.livery;
    const Outfit o = d.worn = OutfitOf(look, d.car, had);
    const u32 paint = kits ? o.paint : o.livery;
    const bool swap = kits ? o.livery != (worn.livery ? worn.livery : d.car)
                           : paint != had && FindPack(Paints(rollouts, d.car), [&](const Pack& p) { return paint && p.livery == paint; });
    if (swap)
        g_swapLivery(d.vehicle, d.car, o.livery, 1);
    if (paint && (kits ? swap || paint != had : !swap && paint != had))
        SetPaint(d.vehicle, paint);
}

// what the lobby did with what we told it, since that's up to the game's servers
void LogLobby()
{
    static Told last = Told::No;
    const Told now = LobbyTold();
    if (now != last && now != Told::No)
        Say(now == Told::Yes ? "online: the lobby knows your addon cars and your build"
                             : "online: the lobby didn't take your addon cars and your build, so the others can't see them");
    last = now;
}

// runs every frame. Gives everybody's car online what they picked for it, and tells them what you picked
void UpdateDrivers()
{
    static DWORD checked = 0;
    const bool online = Online();
    if (!online) {
        if (std::exchange(g_online, false)) {
            g_byVehicle = false;
            ShowByVehicle(false);
            g_drivers = {};
            for (const SculptZone& z : g_cfg.sculpt.zones)
                Pull(z, PercentOf(z));
        }
        return;
    }
    if (g_online && GetTickCount() - checked < 250)
        return;
    checked = GetTickCount();
    u8 *rollouts = Rollouts(), *session = Session();
    const u32 own = OwnNumber(), ownCar = OwnCar(rollouts);
    const CarBuild mine = BuildOf(ownCar);
    SetLobbyBuild(g_cfg.cars.count(ownCar) ? BuildText(mine) : "");
    LogLobby();
    if (!g_online)
        for (u32 k = 0; k < kMostVehicles; ++k)
            ShowOn(k, nullptr);

    const auto vehicleOf = [](u32 k) {
        u8* profile = ProfileOf(k);
        const int vehicle = profile ? Field<int>(profile, kProfileVehicle) : -1;
        return vehicle < static_cast<int>(kMostVehicles) ? vehicle : -1;
    };
    for (u32 k = 0; k < kMaxPlayers; ++k)   // before anybody else gets those vehicles
        if (Driver& d = g_drivers[k]; d.vehicle >= 0 && d.vehicle != vehicleOf(k)) {
            ShowOn(d.vehicle, nullptr);
            d.shown = false;
        }
    bool changed = false;
    for (u32 k = 0; k < kMaxPlayers; ++k) {
        Driver& d = g_drivers[k];
        d.vehicle = vehicleOf(k);
        if (!ProfileOf(k)) {
            d = {};
            continue;
        }
        const std::string text = k == own ? BuildText(mine) : LobbyBuild(session, k);
        if (CarBuild b; text != d.text && ReadBuild(text, b)) {
            d.build = k == own ? mine : std::move(b);
            d.text = text;
            d.shown = false;
        }
        if (!IsLoaded(d.vehicle))
            continue;
        const u32 car = VehicleCar(d.vehicle);
        if (car != std::exchange(d.car, car))
            d.shown = false;
        if (d.shown)
            continue;
        const bool has = d.build.car == car && g_cfg.cars.count(car);
        if (!ShowOn(d.vehicle, has ? &d.build : nullptr))
            continue;
        d.shown = changed = true;
        if (!has)
            continue;
        if (k == own && !g_online)
            d.worn = OutfitOf(d.build.look, car, 0);   // you already had it on
        else
            Dress(d, d.build.look);
        if (k != own)
            Say(Fmt("online: player %u's car %u has their build on", k, car));
    }
    if (changed || !g_online)
        PullForEverybody();
    if (!std::exchange(g_online, true)) {
        ShowByVehicle(true);
        g_byVehicle = true;
    }
}

// runs every frame that has cars
char __fastcall CarsHook(u8** cars, void*, int player)
{
    UpdateDrivers();
    g_chased = !g_online && (g_chased || InPursuit());
    WatchLobby();
    return CarSoundsHook(cars, nullptr, player);
}

// Free roam's Customize Car. Cars that have our first page go there, and the rest get the game's mods.
void __fastcall EnterHook(u8* state, void*)
{
    u8* record = Field<u8*>(state, 0x30);
    if (record && Field<u32>(record, 4) == kCustomizeState) {
        u8* rollouts = Rollouts();
        const u32 car = ChosenCar(rollouts);
        u8* start = Field<u8*>(Field<u8*>(record, 8), 12);   // the first entry point's
        Field<u32>(start, 8) = car && FindGroup(rollouts, kStanceMenu) ? kFirstPageState : kModClassState;
    }
    g_enter(state, nullptr);
}

// the game puts a mark on anything you haven't seen yet, and it'd do that to these every time you play
u32 __fastcall IsNewHook(void* progression, void*, u32 id)
{
    u8* rollouts = Rollouts();
    if (const u32 car = ChosenCar(rollouts))
        if (IsSlider(rollouts, car, id) || PackById(FindGroup(rollouts, kSoundMenu), id) || PackById(Kits(rollouts, car), id) ||
            PartKindOf(rollouts, car, id) < kPartKindCount || PackById(Paints(rollouts, car), id))
            return 0;
    return g_isNew(progression, nullptr, id);
}

// installing
struct Patch {
    const char* name;
    u32 va;
    u8 len;                // whole instructions, at least 5 bytes, and nothing relative. It can also be a single call,
                           // which then goes to the hook instead
    u8 code[12];
    void* detour;          // null: we only call this function, so just check it
    void** original;
};

#define GAIN_CODE 0x8B, 0x44, 0x24, 0x04, 0x83, 0xB8, 0xA8, 0x01, 0x00, 0x00, 0xFF
Patch g_patches[] = {
    {"SwapCar", 0x844580, 7, {0x83, 0xEC, 0x18, 0x8B, 0x4C, 0x24, 0x1C}, (void*)&SwapCarHook, (void**)&g_swapCar},
    {"SwapLivery", 0x8445D0, 7, {0x83, 0xEC, 0x18, 0x8B, 0x4C, 0x24, 0x20}, (void*)&SwapLiveryHook, (void**)&g_swapLivery},
    {"SelectPack", 0x68C480, 5, {0x8B, 0x54, 0x24, 0x04, 0x53}, (void*)&SelectPackHook, (void**)&g_selectPack},
    {"Register", 0x68BDB0, 5, {0x56, 0x8B, 0x74, 0x24, 0x08}, (void*)&RegisterHook, (void**)&g_register},
    {"Liveries", 0x684710, 5, {0x51, 0x53, 0x56, 0x8B, 0xF1}, (void*)&LiveriesHook, (void**)&g_liveries},
    {"Enter", 0x7760B0, 5, {0x53, 0x56, 0x8B, 0x71, 0x30}, (void*)&EnterHook, (void**)&g_enter},
    {"IsNew", 0x6FC810, 7, {0x51, 0x8B, 0x81, 0xA4, 0x00, 0x00, 0x00}, (void*)&IsNewHook, (void**)&g_isNew},
    {"Spots", 0x7615F0, 6, {0x81, 0xEC, 0xD8, 0x00, 0x00, 0x00}, (void*)&SpotsHook, (void**)&g_spots},
    {"Request", 0x66BF90, 6, {0x8B, 0x54, 0x24, 0x04, 0x8B, 0xC1}, (void*)&RequestHook, (void**)&g_request},
    {"FirstCar", 0x6CD550, 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0}, (void*)&FirstCarHook, (void**)&g_firstCar},
    {"TakenPaint", 0x742500, 5, {0x8B, 0x41, 0x08, 0x85, 0xC0}, (void*)&TakenPaintHook, (void**)&g_takenPaint},
    {"SpotAllowed", 0x742400, 6, {0x51, 0xA1, 0xB4, 0x5B, 0x0C, 0x01}, (void*)&SpotAllowedHook, (void**)&g_spotAllowed},
    {"StartSearch", 0x7580E0, 6, {0x81, 0xEC, 0x24, 0x02, 0x00, 0x00}, (void*)&StartSearchHook, (void**)&g_startSearch},
    {"Search", 0x75C5D0, 6, {0x51, 0x53, 0x55, 0x56, 0x8B, 0xF1}, (void*)&SearchHook, (void**)&g_search},
    {"PartySearch", 0x6747D0, 6, {0x8B, 0x0D, 0x58, 0xDB, 0x0E, 0x01}, (void*)&PartySearchHook, (void**)&g_partySearch},
    {"OnlineCars", 0x8134C0, 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8}, (void*)&OnlineCarsHook, (void**)&g_onlineCars},
    {"Drive", 0x8179D0, 10, {0x56, 0x8B, 0xF1, 0x80, 0xBE, 0x99, 0x11, 0x00, 0x00, 0x01}, (void*)&DriveHook, (void**)&g_drive},
    {"DriveUpdate", 0x8183B0, 5, {0x80, 0x7C, 0x24, 0x04, 0x00}, (void*)&DriveUpdateHook, (void**)&g_driveUpdate},
    {"Buttons", 0x7F50E0, 5, {0x83, 0xEC, 0x34, 0x53, 0x55}, (void*)&ButtonsHook, (void**)&g_buttons},
    {"LoadMesh", 0x9E3CD0, 7, {0x83, 0xEC, 0x0C, 0x8B, 0x4C, 0x24, 0x10}, (void*)&LoadMeshHook, (void**)&g_loadMesh},
    {"FreeMesh", 0x9E3DB0, 5, {0x53, 0x8B, 0x5C, 0x24, 0x08}, (void*)&FreeMeshHook, (void**)&g_freeMesh},
    // Hooks the two calls to 0x476F20 and not the function itself, because NFSMW2012 HD Effects writes into its first
    // instructions.
    {"DrawFrame", 0x427ED6, 5, {0xE8, 0x45, 0xF0, 0x04, 0x00}, (void*)&DrawFrameHook, (void**)&g_drawFrame},
    {"LastFrame", 0x427EEA, 5, {0xE8, 0x31, 0xF0, 0x04, 0x00}, (void*)&DrawFrameHook, (void**)&g_drawFrame},
    {"DrawModel", 0x8E9EE3, 7, {0x8A, 0x4A, 0x19, 0x89, 0x54, 0x24, 0x14}, (void*)&DrawModelHook, &g_drawModel},
    {"NextModel", 0x8EA8BA, 6, {0x8B, 0x83, 0x60, 0x02, 0x00, 0x00}, nullptr, &g_nextModel},
    {"DrawWheel", 0x8E556A, 9, {0x8A, 0x56, 0x19, 0x84, 0x97, 0x98, 0x01, 0x00, 0x00}, (void*)&DrawWheelHook, &g_drawWheel},
    {"NextWheel", 0x8E5C21, 6, {0x8A, 0x44, 0x24, 0x17, 0xFE, 0xC0}, nullptr, &g_nextWheel},
    {"PlaceWheel", 0x8E14C0, 6, {0x8B, 0x91, 0x7C, 0x02, 0x00, 0x00}, (void*)&WheelHook, (void**)&g_wheel},
    {"PopGain", 0x5A2260, 11, {GAIN_CODE}, (void*)&GainHook<kPopGain>, (void**)&g_gain[kPopGain]},
    {"GurgleGain", 0x5A22A0, 11, {GAIN_CODE}, (void*)&GainHook<kGurgleGain>, (void**)&g_gain[kGurgleGain]},
    {"TurboGain", 0x5A2320, 11, {GAIN_CODE}, (void*)&GainHook<kTurboGain>, (void**)&g_gain[kTurboGain]},
    {"BlowOffGain", 0x5A2360, 11, {GAIN_CODE}, (void*)&GainHook<kBlowOffGain>, (void**)&g_gain[kBlowOffGain]},
    {"EngineGain", 0x575130, 6, {0x51, 0xA1, 0x08, 0xDB, 0x0E, 0x01}, (void*)&EngineGainHook, (void**)&g_engineGain},
    {"SetFilter", 0x575200, 7, {0x83, 0xEC, 0x08, 0x8B, 0x54, 0x24, 0x0C}, (void*)&SetFilterHook, (void**)&g_setFilter},
    {"Mix", 0x4BAD6B, 5, {0xE8, 0x10, 0xD8, 0xFF, 0xFF}, (void*)&MixHook, (void**)&g_mix},
    {"ChannelOf", 0xAB6720, 7, {0x8B, 0x54, 0x24, 0x04, 0x56, 0x8B, 0xF1}, nullptr, (void**)&ChannelOf},
    {"CarSounds", 0x5951C0, 6, {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0}, (void*)&CarsHook, (void**)&g_carSounds},
    {"StartSound", 0x58C3F0, 5, {0x83, 0xEC, 0x08, 0x53, 0x55}, nullptr, (void**)&StartSound},
    {"StopSound", 0x57D920, 5, {0x53, 0x55, 0x56, 0x8B, 0xF1}, nullptr, (void**)&StopSound},
    {"NewLoad", 0xAD8C70, 5, {0x33, 0xC0, 0xC7, 0x41, 0x04}, nullptr, (void**)&Bundles.newLoad},
    {"AskBundle", 0xADCE40, 8, {0x8B, 0x44, 0x24, 0x1C, 0x8B, 0x54, 0x24, 0x18}, nullptr, (void**)&Bundles.ask},
    {"TakeStream", 0x5619C0, 7, {0x83, 0xEC, 0x18, 0x55, 0x8D, 0x44, 0x24}, nullptr, (void**)&Bundles.takeStream},
    {"LoadBundle", 0xADB430, 8, {0x56, 0x8B, 0xF1, 0x8D, 0x4E, 0x10, 0xC7, 0x46}, nullptr, (void**)&Bundles.load},
    {"NewUnload", 0xAD7A80, 5, {0x33, 0xC0, 0xC7, 0x41, 0x04}, nullptr, (void**)&Bundles.newUnload},
    {"GiveBundle", 0xADB6C0, 5, {0xE9, 0xDB, 0xDF, 0xFF, 0xFF}, nullptr, (void**)&Bundles.give},
    {"UnloadBundle", 0xAD9770, 6, {0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x46}, nullptr, (void**)&Bundles.unload},
    {"CarEntry", 0x42E1B0, 7, {0x51, 0x8B, 0x81, 0x00, 0x01, 0x00, 0x00}, nullptr, (void**)&CarEntry},
    {"SetPaint", 0x844660, 7, {0x83, 0xEC, 0x10, 0x8B, 0x4C, 0x24, 0x18}, nullptr, (void**)&SetPaint},
    {"VehiclePaint", 0x83BD80, 6, {0x8B, 0x44, 0x24, 0x08, 0x8B, 0x0D}, nullptr, (void**)&VehiclePaint},
    {"FindSpot", 0x6FA850, 5, {0x83, 0xEC, 0x08, 0x53, 0x55}, nullptr, (void**)&FindSpot},
    {"SpotFound", 0x6FD0A0, 7, {0x51, 0x53, 0x8B, 0x5C, 0x24, 0x0C, 0x55}, nullptr, (void**)&SpotFound},
    {"TakeCar", 0x68BBF0, 7, {0x51, 0x53, 0x8B, 0xD9, 0x8B, 0x43, 0x04}, nullptr, (void**)&TakeCar},
    {"SendOnline", 0x4C59D0, 9, {0x8B, 0x44, 0x24, 0x0C, 0x53, 0x8B, 0x5C, 0x24, 0x08}, nullptr, (void**)&Lobby.send},
    {"PollOnline", 0x4C4B30, 4, {0x56, 0x8B, 0xF1, 0xE8}, nullptr, (void**)&Lobby.poll},
    {"ResetOnline", 0x4C2870, 5, {0x33, 0xC0, 0x89, 0x41, 0x08}, nullptr, (void**)&Lobby.reset},
    {"InChase", 0x6DD4B0, 10, {0x8B, 0x4C, 0x24, 0x04, 0x8B, 0x91, 0x98, 0x00, 0x00, 0x00}, nullptr, (void**)&InChase},
    {"TellWidget", 0x7EE0A0, 8, {0x56, 0x0F, 0xB7, 0x71, 0x24, 0x33, 0xC0, 0x57}, nullptr, (void**)&TellWidget},
    {"Hash", 0x9ED180, 7, {0x56, 0x8B, 0x74, 0x24, 0x08, 0x8B, 0xC6}, nullptr, (void**)&Hash},
    {"AddProperty", 0xA4E350, 7, {0x8B, 0x54, 0x24, 0x04, 0x53, 0x55, 0x56}, nullptr, (void**)&AddProperty},
};

bool CodeMatches()
{
    for (const Patch& p : g_patches)
        if (std::memcmp(At(p.va), p.code, p.len) != 0)
            return false;
    return true;
}

bool Install(Patch& p)
{
    u8* target = At(p.va);
    if (!p.detour) {
        *p.original = target;
        return true;
    }
    auto go = [](u8 how, u8* from, const void* to) {
        from[0] = how;
        const int32_t by = static_cast<int32_t>(reinterpret_cast<intptr_t>(to) - reinterpret_cast<intptr_t>(from + 5));
        std::memcpy(from + 1, &by, 4);
    };
    constexpr u8 kCall = 0xE8, kJump = 0xE9;
    const bool call = p.code[0] == kCall;
    if (call) {
        int32_t by;
        std::memcpy(&by, target + 1, 4);
        *p.original = target + 5 + by;
    } else {
        // the trampoline is the instructions we replaced, then a jump back to right after them
        auto* tramp = static_cast<u8*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!tramp)
            return false;
        std::memcpy(tramp, target, p.len);
        go(kJump, tramp + p.len, target + p.len);
        *p.original = tramp;
    }
    DWORD old;
    if (!VirtualProtect(target, p.len, PAGE_EXECUTE_READWRITE, &old))
        return false;
    std::memset(target, 0x90, p.len);
    go(call ? kCall : kJump, target, p.detour);
    VirtualProtect(target, p.len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, p.len);
    return true;
}

// do the functions we only call first, since a hook might need them right away
bool InstallAll()
{
    for (const bool hooks : {false, true})
        for (Patch& p : g_patches)
            if ((p.detour != nullptr) == hooks && !Install(p)) {
                Say(Fmt("customize: couldn't patch %s, so bodykits, parts, Autosculpt, tuning and paint won't work right", p.name));
                return false;
            }
    return true;
}

DWORD WINAPI InstallThread(void*)
{
    // the game decrypts its code when it starts, and that can be after plugins load
    const DWORD start = GetTickCount();
    while (!CodeMatches()) {
        if (GetTickCount() - start > 120000) {
            Say("customize: this mod doesn't work with this version of NFS13.exe, so bodykits, parts, Autosculpt, tuning and paint are off");
            return 0;
        }
        Sleep(1);
    }
    if (InstallAll())
        Say(Fmt("customize: bodykits, parts, Autosculpt, tuning and paint are on (%lu ms after start-up)", static_cast<unsigned long>(GetTickCount() - start)));
    return 0;
}

}  // namespace

void StartCustomize(CustomizeConfig cfg)
{
    if (cfg.cars.empty())
        return;
    g_cfg = std::move(cfg);
    LoadLooks();
    std::set<u32> addons;
    std::copy_if(g_cfg.cars.begin(), g_cfg.cars.end(), std::inserter(addons, addons.end()), IsAddon);
    StartLobby(addons);
    Lobby.nextRequest = &Field<u32>(At(0x1105060), 0);
    Lobby.attributeTable = At(0xFA7518);
    Bundles.loadTables[0] = At(0xF99700);
    Bundles.loadTables[1] = At(0xF98EF8);
    Bundles.loadTables[2] = At(0xF98DB0);
    Bundles.unloadTable = At(0xF98DAC);
    for (const u32 car : g_cfg.cars)
        if (g_tunings.count(car))
            Tune(car);
    ShowByVehicle(false);
    StartSculpt(std::move(g_cfg.sculpt.parts), g_cfg.sculpt.zones.size(), At(kDeviceContext));
    for (const SculptZone& z : g_cfg.sculpt.zones)
        Pull(z);
    if (CodeMatches()) {   // usually it's decrypted by now, and this is before the game registers its properties
        if (InstallAll())
            Say("customize: bodykits, parts, Autosculpt, tuning and paint are on");
    } else if (HANDLE t = CreateThread(nullptr, 0, InstallThread, nullptr, 0, nullptr)) {
        CloseHandle(t);
    }
}
