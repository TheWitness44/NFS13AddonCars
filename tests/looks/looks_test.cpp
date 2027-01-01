// Tests what cars look like every way they can get into the world and after a pursuit, duplicates at jack
// spots, the online rules, other players' builds, customizing online, and which menu pictures get loaded, all on
// made-up game data. Build it with the plugin's sources except dllmain.cpp and customize.cpp, at a fixed base away from
// 0x400000.
// usage: looks_test.exe <memory image of the game>
#include "../../src/customize.cpp"

#include <cstdio>
#include <vector>

namespace {

int g_failed = 0;
void Check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_failed += !ok;
}

struct Call {
    std::string what;
    std::vector<u32> values;
    bool operator==(const Call& o) const { return what == o.what && values == o.values; }
};
std::vector<Call> g_calls;
std::vector<Call> Calls() { return std::exchange(g_calls, {}); }

constexpr u32 kStockCar = 100, kKitCar = 200, kPaintCar = 300, kPlainCar = 400;   // the last three are add-on cars
constexpr u32 kKit = 1, kKitFile = 2001, kKitPaint = 11, kKitPaintLook = 5011, kPaint = 12, kPaintLook = 5012, kDefaultRollout = 77;
constexpr int kOwnVehicle = 3;

std::vector<u8> g_game(200000), g_profiles(60000), g_rollouts(60000), g_spotData(60000), g_session(60000), g_progress(16),
    g_vehicleData(kVehicleBase + kMostVehicles * kVehicleSize);
u8 *g_context[4], *g_manager[4], *g_options[4], g_optionsRes[64], g_optionsData[256];
u32 g_carEntry[3][16];
std::set<u32> g_unfound;

struct Packs {
    std::vector<Pack> packs;
    std::vector<Pack*> list;
    Group group = {};
    Packs(u32 id, std::vector<Pack> p) : packs(std::move(p))
    {
        for (Pack& q : packs)
            list.push_back(&q);
        group.id = id;
        group.packs = list.data();
        group.count = static_cast<u8>(list.size());
    }
};
Packs g_kits(kKitCar, {{{}, 0, 0, kKit, 0, kKitFile, 0}}), g_kitPaints(901, {{{}, 0, kKitPaintLook, kKitPaint, 0, 0, 0}}),
    g_paints(902, {{{}, 0, kPaintLook, kPaint, 0, 0, 0}});
Packs g_spoilers(PartGroupId(kKitCar, 0), {{{}, 0, 0, 21, 0, 0, 0}, {{}, 0, 0, 22, 0, 0, 0}});
Group* g_groups[] = {&g_kits.group, &g_kitPaints.group, &g_paints.group, &g_spoilers.group};
u8 g_packList[32], g_packRes[64];

u32* __fastcall EntryOf(void*, void*, u32 car)
{
    return car == kKitCar ? g_carEntry[0] : car == kPaintCar ? g_carEntry[1] : nullptr;
}
int __stdcall Paint(int v, u32 paint) { g_calls.push_back({"paint", {u32(v), paint}}); return 1; }
int __stdcall Swap(int v, u32 car, u32) { g_calls.push_back({"swap", {u32(v), car}}); return 1; }
int __stdcall SwapLivery(int v, u32 car, u32 livery, u32) { g_calls.push_back({"swap", {u32(v), car, livery}}); return 1; }
char __fastcall First(u8*, void*, u32 car, u32 livery, const void*, const void*) { g_calls.push_back({"first", {car, livery}}); return 1; }
u32* __fastcall Taken(void*, void*, u32* out) { *out = 999; return out; }
char __fastcall Allowed(u8* spot, void*, u8*) { return spot[kSpotAllowed] = 1; }
void* __fastcall Find(void*, void*, u32 id) { return id ? reinterpret_cast<void*>(id) : nullptr; }
char __fastcall Found(void*, void*, void* spot) { return !g_unfound.count(reinterpret_cast<u32>(spot)); }
int __fastcall Search(u8*, void*) { g_calls.push_back({"search", {}}); return 0; }
int __cdecl Party() { g_calls.push_back({"party", {}}); return 0; }
int __fastcall OnlineCars(u8*, void*) { return 5; }

bool g_cops = false;
u32 g_paintNow[64];   // what the car has on, where VehiclePaint points
u8 g_paintRes[64];
int __cdecl Chase(void*, u8* out) { return *out = g_cops, 1; }
DataRef* __stdcall PaintNow(DataRef* out, int) { return *out = {g_paintRes, 0}, out; }
u32 __fastcall Select(u8*, void*, u32 id) { g_calls.push_back({"select", {id}}); return 1; }

u32& Car() { return Field<u32>(g_rollouts.data(), kChosenCar); }
u32& Livery() { return Field<u32>(g_rollouts.data(), kChosenLivery); }
u32 __fastcall Take(u8*, void*, u32 id)
{
    g_calls.push_back({"take", {id}});
    Car() = kStockCar;
    Livery() = 5;
    return 1;
}

// a made-up lobby
struct Attributes {
    std::vector<std::pair<std::string, std::string>> all;
    std::vector<std::array<u32, 6>> list;
    u8 player[64] = {};
    void Show()
    {
        list.clear();
        for (auto& [k, v] : all)
            list.push_back({reinterpret_cast<u32>(k.c_str()), 0, 0, reinterpret_cast<u32>(v.c_str()), 0, 0});
        Field<void*>(player, 0x24) = Lobby.attributeTable;
        Field<void*>(player, 0x28) = list.data();
        Field<void*>(player, 0x2C) = list.data() + list.size();
    }
};
Attributes g_me, g_other;
int g_sent = 0;
bool __fastcall Send(u32* request, void*, const LobbyMessage* m, u32 size, void*, void*)
{
    ++g_sent;
    Check(size == 540 && m->type == 51 && m->request == request[0] && m->player == 0 && m->count <= 10, "the message to the lobby");
    for (u32 k = 0; k < m->count; ++k) {
        const auto& a = m->attributes[k];
        Check(std::strlen(a.name) < 16 && std::strlen(a.value) < 32, "an attribute that fits");
        const auto old = std::find_if(g_me.all.begin(), g_me.all.end(), [&](const auto& p) { return p.first == a.name; });
        if (old != g_me.all.end())
            // the real lobby cuts a longer value to the length of the one it had
            old->second = std::string(a.value).substr(0, old->second.size());
        else
            g_me.all.push_back({a.name, a.value});
    }
    g_me.Show();
    request[2] = 2;
    return true;
}
int __fastcall Nothing(u32*, void*) { return 0; }

void Seat(u32 slot, u8* player, u32 number)
{
    Field<u8*>(g_session.data(), 28824 + 1632 * slot) = player;
    Field<u32>(g_session.data(), 28824 + 1632 * slot + 368) = number;
}

u8* Spot(u32 k, u32 car)
{
    u8* spot = g_spotData.data() + kSpots + kSpotSize * k;
    Field<u32>(spot, kSpotId) = k + 1;
    Field<u32>(spot, kSpotCar) = car;
    Field<u32>(spot, kSpotState) = 2;
    return spot;
}
bool Shown(u32 k) { return g_spotData[kSpots + kSpotSize * k + kSpotAllowed] != 0; }
u32& Tail(u32 off) { return Field<u32>(g_spotData.data() + SpotCountOffset(), off); }

void Lay()
{
    Field<u8*>(At(kGameplayContext), 0) = reinterpret_cast<u8*>(g_context);
    g_context[2] = g_game.data();
    Field<u8*>(At(kOnlineManager), 0) = reinterpret_cast<u8*>(g_manager);
    g_manager[1] = g_session.data();
    Field<u8*>(g_game.data(), kGameProfiles) = g_profiles.data();
    Field<u8*>(g_game.data(), kGameRollouts) = g_rollouts.data();
    Field<u8*>(g_game.data(), kGameProgress) = g_progress.data();
    Field<u32>(g_profiles.data(), kProfileInUse) = 1;
    Field<int>(g_profiles.data() + kProfileBase, kProfileVehicle) = kOwnVehicle;
    Field<void*>(g_rollouts.data(), kCarList) = g_carEntry;
    g_carEntry[0][13] = 901;
    g_carEntry[1][13] = 902;
    Field<Group**>(g_packList, 16) = g_groups;
    Field<u16>(g_packList, 20) = static_cast<u16>(std::size(g_groups));
    Field<u8*>(g_packRes, 40) = g_packList;
    static u8 res[64], *manager[2] = {nullptr, g_vehicleData.data()};
    Field<void*>(At(kCarManager), 0) = manager;
    g_vehicleData[kVehicleBase + kVehicleSize * kOwnVehicle + kVehicleLoaded] = 1;
    Field<u8*>(At(kGameOptions), 0) = res;
    Field<u32>(At(kGameOptions), 4) = 0;
    Field<u8*>(res, 40) = g_optionsData;
    Field<void*>(g_optionsData, 52) = g_optionsRes;
    Field<u8*>(g_optionsRes, 40) = g_optionsData;
    Field<u32>(g_optionsData, 56) = 16;
    Field<u32>(g_optionsData, 16 + 192) = kDefaultRollout;
    CarEntry = EntryOf, SetPaint = Paint, g_swapCar = Swap, g_swapLivery = SwapLivery, g_firstCar = First, g_takenPaint = Taken;
    g_spotAllowed = Allowed, FindSpot = Find, SpotFound = Found, g_startSearch = g_search = Search, g_partySearch = Party;
    g_onlineCars = OnlineCars, TakeCar = Take;
    InChase = Chase, VehiclePaint = PaintNow, g_selectPack = Select;
    Field<u32*>(g_paintRes, 40) = g_paintNow;
    static u32 next = 1;
    Lobby = {Send, Nothing, Nothing, &next, At(0xFA7518)};
    g_cfg.cars = {kStockCar, kKitCar, kPaintCar, kPlainCar};
    g_cfg.stock = {kStockCar};
    g_looks[kKitCar].kit = kKit;
    g_looks[kKitCar].paint = kKitPaint;
    g_looks[kPaintCar].paint = kPaint;
    g_looks[kKitCar].parts[0] = 22;
    g_cfg.partNumbers[PartGroupId(kKitCar, 0)] = 5;
}
void PacksThere(bool there) { Field<void*>(g_rollouts.data(), kPackData) = there ? g_packRes : nullptr; }

void Entering()
{
    u8* player = g_profiles.data() + kProfileBase;
    const auto enter = [&](u32 car) {
        Car() = car;
        FirstCarHook(player, nullptr, car, 7, nullptr, nullptr);
        const auto first = Calls();
        FinishFirstCar();
        FinishFirstCar();
        return std::make_pair(first, Calls());
    };
    using C = std::vector<Call>;
    PacksThere(true);
    Check(enter(kKitCar) == std::make_pair(C{{"first", {kKitCar, kKitFile}}}, C{{"paint", {3, kKitPaintLook}}}), "entering the world with a kit and a paint");
    Check(g_shownOption[5] == 1, "and with the spoiler chosen, before the jack spots are looked at");
    Check(enter(kPaintCar) == std::make_pair(C{{"first", {kPaintCar, kPaintLook}}}, C{}), "with a paint alone");
    Check(enter(kPlainCar) == std::make_pair(C{{"first", {kPlainCar, 7}}}, C{}), "with nothing chosen");
    PacksThere(false);
    Car() = kKitCar;
    FirstCarHook(player, nullptr, kKitCar, 7, nullptr, nullptr);
    FinishFirstCar();
    PacksThere(true);
    Calls();
    FinishFirstCar();
    FinishFirstCar();
    const auto late = Calls();
    Check(late == C{{"swap", {3, kKitCar, kKitFile}}, {"paint", {3, kKitPaintLook}}}, "a kit that isn't known yet comes later, once");
    FirstCarHook(player + kProfileSize, nullptr, kKitCar, 7, nullptr, nullptr);
    Check(Calls() == C{{"first", {kKitCar, 7}}}, "another player's car stays");

    u32 paint = 0;
    Car() = kPaintCar;
    TakenPaintHook(nullptr, nullptr, &paint);
    Check(paint == kPaintLook, "a car from a jack spot keeps the paint chosen for it");
    Car() = kPlainCar;
    TakenPaintHook(nullptr, nullptr, &paint);
    Check(paint == 999, "and the spot's own without one");
}

void AfterPursuit()
{
    using C = std::vector<Call>;
    u32& paint = g_paintNow[kPaintId / 4];
    // what the game runs every frame, without the parts this test has no data for
    const auto frame = [] {
        g_chased = !Online() && (g_chased || InPursuit());
        RestorePaint();
        return Calls();
    };
    const auto pursuit = [&](u32 car, u32 shop) {
        Car() = car;
        g_cops = true;
        C during = frame();
        paint = shop;
        for (const Call& c : frame())
            during.push_back(c);
        g_cops = false;
        return std::make_pair(during, frame());
    };
    Calls();
    paint = 777;
    Car() = kPaintCar;
    Check(frame().empty(), "a repair shop without cops keeps its paint");
    Check(pursuit(kPaintCar, 777) == std::make_pair(C{}, C{{"select", {kPaint}}}), "your paint comes back once the pursuit is over");
    Check(frame().empty(), "and only once");
    Check(pursuit(kPaintCar, kPaintLook) == std::make_pair(C{}, C{}), "nothing happens if it never changed");
    Check(pursuit(kKitCar, 777) == std::make_pair(C{}, C{{"select", {kKitPaint}}}), "it works with a bodykit on");
    Check(pursuit(kPlainCar, 777) == std::make_pair(C{}, C{}), "a car you never painted keeps the repair shop's");
    Check(pursuit(kPaintCar, 0) == std::make_pair(C{}, C{}), "a car that's still loading has to wait");
    paint = 777;
    Check(frame() == C{{"select", {kPaint}}}, "and gets its paint after that");
}

void Duplicates()
{
    Tail(0) = 5;
    Tail(kSpotLeft) = 0xFFFFFFFF;
    Tail(kSpotTaken) = 0xFFFFFFFF;
    Spot(0, kKitCar), Spot(1, kPaintCar), Spot(2, kKitCar), Spot(3, kStockCar), Spot(4, kPaintCar);
    const auto shown = [] {
        std::string s;
        for (u32 k = 0; k < 5; ++k)
            s += Shown(k) ? '1' : '0';
        return s;
    };
    Car() = kKitCar;
    SweepSpots(g_spotData.data());
    Check(shown() == "01011", "the car the player drives isn't parked anywhere");
    Car() = kStockCar;
    Tail(kSpotLeft) = 1;
    SweepSpots(g_spotData.data());
    Check(shown() == "11100", "nor another of the one left behind, which stays");
    Tail(kSpotLeft) = 0xFFFFFFFF;
    g_unfound = {4};
    Car() = kPlainCar;
    SweepSpots(g_spotData.data());
    Car() = kStockCar;
    SweepSpots(g_spotData.data());
    Check(shown() == "11111", "a spot that isn't found yet stays");
    g_unfound.clear();
    Tail(kSwapStep) = 3;
    Tail(kSpotTaken) = 2;
    Car() = kKitCar;
    SweepSpots(g_spotData.data());
    Check(shown() == "01111", "the car being taken stays until the swap is done");
    Tail(kSwapStep) = 0;
    g_cfg.hideDuplicates = false;
    Check(SpotAllowedHook(Spot(0, kKitCar), nullptr, g_game.data()) == 1, "the setting turns it off");
    g_cfg.hideDuplicates = true;
}

std::vector<u32> Pictures()
{
    int count = 0;
    PictureCount(g_rollouts.data(), &count, 0);
    std::vector<u32> out(count);
    for (int k = 0; k < count; ++k)
        PictureAt(g_rollouts.data(), &out[k], k);
    return out;
}

void __fastcall NoUpdate(u8*, void*, int, float, int) {}
int __fastcall Registered(void*, void*, u8* registry)
{
    Field<void*>(registry, kGetters + 4 * 5) = At(kPaintPictureAt);
    Field<u32>(registry, kGetterCount) = 9;
    return 1;
}
std::set<std::string> g_added;
int __fastcall Added(void*, void*, const char*, const char* name, const char*, void*, int, int, int, const char*) { return g_added.insert(name).second; }

void ListPictures()
{
    std::vector<Pack> sounds, paints;
    for (u32 k = 0; k < 52; ++k)
        sounds.push_back({{}, 0, 0, 3000 + k, 7000 + k, 0, 0});
    for (u32 k = 0; k < 30; ++k)
        paints.push_back({{}, 0, 1, 4000 + k, k == 3 ? 8002 : 8000 + k, 0, 0});
    Packs soundMenu(kSoundMenu, sounds), manyPaints(902, paints);
    Group* groups[] = {&g_spoilers.group, &soundMenu.group, &manyPaints.group};
    Field<Group**>(g_packList, 16) = groups;
    Field<u16>(g_packList, 20) = static_cast<u16>(std::size(groups));
    PacksThere(true);
    Car() = kPaintCar;
    g_driveUpdate = NoUpdate;
    Hash = reinterpret_cast<HashFn>(At(0x9ED180));
    static u8 drive[0x1200];
    const auto open = [&](const char* list, int row) {
        Field<u32>(drive, kDriveSources) = 1;
        // where 0x817FB0 reads them from: the items' path at +0x834, then the length's at +0x8AC
        Field<u32>(drive, 0x834 + 0x40) = Field<u32>(drive, 0x8AC + 0x40) = Hash(list ? "Rollouts" : "Widget");
        Field<u32>(drive, 0x834 + 0x44) = Hash("ItsItems");
        Field<u32>(drive, 0x8AC + 0x44) = Hash(list ? list : "EZTier");
        Field<int>(drive, kDriveItem) = row;
        DriveUpdateHook(drive, nullptr, 1, 0, 0);
    };
    const auto has = [](const std::vector<u32>& all, u32 first, u32 last) {
        for (u32 k = first; k <= last; ++k)
            if (std::find(all.begin(), all.end(), k) == all.end())
                return false;
        return true;
    };
    open(nullptr, 4);
    auto got = Pictures();
    Check(got.size() == kMaxPictures && has(got, 8000, 8002) && !has(got, 8003, 8003), "a car with 30 paints gets 18 pictures, each one once");
    open(SOUND_COUNT_PROPERTY, -1);
    got = Pictures();
    Check(got.size() == kMaxPictures && has(got, 7000, 7017), "ENGINE SOUND starts with the top rows");
    for (int row = 0; row < 52; ++row) {
        open(SOUND_COUNT_PROPERTY, -1);
        open(SOUND_COUNT_PROPERTY, row);
        got = Pictures();
        // 10 rows are on screen, with the cursor one row from the edge until the list ends
        const u32 top = std::min(std::max(row - 8, 0), 42), bottom = std::min(std::max(row - 1, 0), 42);
        if (got.size() != kMaxPictures || !has(got, 7000 + top, 7009 + top) || !has(got, 7000 + bottom, 7009 + bottom))
            Check(false, "every row on screen has its picture");
    }
    Car() = kKitCar;
    open(kPartKinds[0].count, 1);
    Check(Pictures().empty(), "parts without pictures");
    g_spoilers.packs[1].image = 9001;
    Check(Pictures() == std::vector<u32>{9001}, "a part's picture");
    Car() = kPaintCar;
    drive[kDriveClosing] = 1;
    open(SOUND_COUNT_PROPERTY, 5);
    Check(has(Pictures(), 8000, 8002), "the paints' pictures come back when the menu closes");

    static u8 registry[kGetterCount + 64];
    g_register = Registered;
    AddProperty = Added;
    RegisterHook(nullptr, nullptr, registry);
    Check(g_added.count(PICTURES_PROPERTY) && g_added.count(PICTURE_COUNT_PROPERTY) && Field<u32>(registry, kGetterCount) == 9, "the properties");
    const auto paint = reinterpret_cast<PictureFn>(Field<void*>(registry, kGetters + 4 * 5));
    u32 image = 1;
    Check(paint == &PaintPictureAt && paint(nullptr, &image, kMaxPictures) && image == 0, "other screens stop at 18 paints too");
    Field<Group**>(g_packList, 16) = g_groups;
    Field<u16>(g_packList, 20) = static_cast<u16>(std::size(g_groups));
}

void OnlineRules()
{
    using C = std::vector<Call>;
    StartLobby({kKitCar, kPaintCar, kPlainCar});
    u8 locked = 0, search[256] = {};
    Car() = kKitCar;
    InAddonCar(g_rollouts.data(), &locked, 0);
    Field<u64>(At(kFailed), 0) = 0x1122334455667788ull;
    StartSearchHook(search, nullptr);
    PartySearchHook();
    Check(locked == 1 && SearchHook(search, nullptr) == 1 && Field<u64>(search, 16) == 0x1122334455667788ull && Calls().empty(),
          "no search for a public match in an add-on car");
    Car() = kStockCar;
    InAddonCar(g_rollouts.data(), &locked, 0);
    StartSearchHook(search, nullptr);
    SearchHook(search, nullptr);
    PartySearchHook();
    Check(locked == 0 && Calls() == C{{"search", {}}, {"search", {}}, {"party", {}}}, "but in the game's own");

    Field<u32>(g_session.data(), 27168) = 1;
    g_me.Show(), g_other.Show();
    Seat(0, g_me.player, 0);
    UpdateLobby(g_session.data(), 0);
    UpdateLobby(g_session.data(), 0);
    Check(g_sent == 1 && g_me.all.size() == 2 && g_me.all[0].second == Fmt("%08X%08X", kKitCar, kPaintCar), "the lobby is told once");
    Check(MayDrive(kKitCar), "alone in a lobby: any car");
    Seat(4, g_other.player, 1);
    Check(!MayDrive(kKitCar) && MayDrive(kStockCar), "with somebody without the plugin: the game's cars");
    g_other.all = {{"ADDONCARS00", Fmt("%08X", kKitCar)}};
    g_other.Show();
    Check(MayDrive(kKitCar) && !MayDrive(kPaintCar), "with somebody who has one car: that one");
    Field<u32>(g_game.data(), kGameVisibility) = kPublic;
    Check(!MayDrive(kKitCar), "in a public match: none");
    Field<u32>(g_game.data(), kGameVisibility) = 3;

    u8 cars[2][3 * 56] = {}, makers[2 * 24] = {}, menu[256] = {};
    const u32 ids[2][3] = {{kPaintCar, kStockCar, kKitCar}, {kPlainCar, kPaintCar, kPaintCar}};
    for (u32 m = 0; m < 2; ++m) {
        Field<u16>(makers, 24 * m) = 3;
        Field<u8*>(makers, 24 * m + 8) = cars[m];
        Field<u32>(makers, 24 * m + 16) = m;
        for (u32 k = 0; k < 3; ++k)
            Field<u32>(cars[m], 56 * k + 40) = ids[m][k];
    }
    Field<u16>(menu, 192) = 2;
    Field<u8*>(menu, 200) = makers;
    Check(OnlineCarsHook(menu, nullptr) == 5 && Field<u16>(menu, 192) == 1 && Field<u16>(makers, 0) == 2 &&
              Field<u32>(cars[0], 40) == kStockCar && Field<u32>(cars[0], 96) == kKitCar, "the online list has the cars everybody has");

    Calls();
    Car() = kPaintCar;
    WatchLobby();
    Check(Calls().empty(), "somebody new gets time to say what they have");
    Sleep(8100);
    WatchLobby();
    WatchLobby();
    Check(Calls() == C{{"take", {kDefaultRollout}}, {"swap", {3, kStockCar, 5}}}, "then the player gets a car that everybody has");
    Car() = kPaintCar;
    FirstCarHook(g_profiles.data() + kProfileBase, nullptr, kPaintCar, 7, nullptr, nullptr);
    Check(Calls() == C{{"take", {kDefaultRollout}}, {"first", {kStockCar, 5}}}, "and enters a lobby with one");
}

int g_drawn = 0;   // 1: the model is drawn, 2: it's skipped
__declspec(naked) void Drawn() { __asm { mov g_drawn, 1
                                         ret } }
__declspec(naked) void Skipped() { __asm { mov g_drawn, 2
                                           ret } }

// whether the drawing code shows a model on a vehicle, for the body's loop and the wheels'
bool Draws(u32 vehicle, u32 number, u32 option)
{
    u8 draw[0x2B0] = {}, model[0x20] = {};
    Field<u32>(draw, 0x29C) = vehicle;
    Field<u16>(model, kModelMark) = PartMark(number, option);
    const u8 *d = draw, *m = model;
    g_drawModel = g_drawWheel = (void*)&Drawn;
    g_nextModel = g_nextWheel = (void*)&Skipped;
    void *body = (void*)&DrawModelHook, *wheel = (void*)&DrawWheelHook;
    __asm {
        push ebx
        mov ebx, d
        mov edx, m
        call body
        pop ebx
    }
    const int first = g_drawn;
    __asm {
        push esi
        mov esi, m
        mov ecx, wheel
        push d
        push 0
        push ebp
        lea ebp, [esp]
        call ecx
        pop ebp
        add esp, 8
        pop esi
    }
    Check(first == g_drawn, "the body and the wheels agree");
    return first == 1;
}

// calls UpdateDrivers the way a few frames would, past its timer
void Later()
{
    Sleep(260);
    UpdateDrivers();
}

void TextOfBuilds()
{
    CarBuild b, r;
    b.car = 0xFFFFFF;
    b.look.kit = 0xFEDCBA98, b.look.paint = 7;
    for (u32 k = 0; k < kPartKindCount; ++k)
        b.look.parts[k] = 0x01020304 * (k + 1);
    for (u32 k = 0; k < kStanceCount; ++k)
        b.tuning.stance[k] = 5 * k;
    b.tuning.note = {0, 100, 35, 90};
    b.tuning.sound = 9716196;
    for (u32 k = 0; k < 20; ++k)
        b.pulled[0xA0000000 + k] = 5 * k;
    const std::string text = BuildText(b);
    const auto same = [&] {
        return r.car == b.car && r.look.kit == b.look.kit && r.look.paint == b.look.paint && std::equal(r.look.parts, std::end(r.look.parts), b.look.parts) &&
               r.tuning.stance == b.tuning.stance && r.tuning.note == b.tuning.note && r.tuning.sound == b.tuning.sound && r.pulled == b.pulled;
    };
    Check(ReadBuild(text, r) && same() && text.size() <= 20 * 31, "a build with everything in it comes out the same and fits");
    Check(ReadBuild(text + "leftovers", r) && same(), "with an older, longer one still behind it");
    bool refused = true;
    for (size_t k = 0; k < text.size(); ++k) {
        std::string bad = text;
        bad[k] = bad[k] == 'A' ? 'B' : 'A';
        refused = refused && !ReadBuild(bad, r) && !ReadBuild(text.substr(0, k), r);
    }
    Check(refused && same(), "broken or cut off ones don't count");
    std::srand(1);
    for (int n = 0; n < 200000; ++n) {
        std::string junk(std::rand() % 120, 0);
        for (char& c : junk)
            c = static_cast<char>(std::rand());
        ReadBuild(junk, r);
    }
    b = {};
    b.car = kStockCar;
    Check(ReadBuild(BuildText(b), r) && same() && BuildText(b).size() < 31, "a stock car takes one attribute");
}

// you're in a lobby in the kit car, with its first kit and second spoiler
void CustomizeOnline()
{
    using C = std::vector<Call>;
    u8* rollouts = g_rollouts.data();
    int count = 0;
    Later();
    Calls();
    Check(ListCount<0>(rollouts, &count, 0) && count == 3, "online: the bodykit page has your car's kits");
    SelectPackHook(rollouts, nullptr, 2);
    SwapLiveryHook(kOwnVehicle, kKitCar, 2002, 1);   // the game does this when you pick it
    Calls();
    Later();
    Check(g_looks[kKitCar].kit == 2 && Calls().empty(), "a kit you pick loads once");
    SelectPackHook(rollouts, nullptr, 21);
    Later();
    Check(Calls().empty() && Draws(kOwnVehicle, 5, 0) && !Draws(kOwnVehicle, 5, 1), "a spoiler you pick shows right away");
    g_cops = true;
    SelectPackHook(rollouts, nullptr, 22);
    SelectPackHook(rollouts, nullptr, kKit);
    Check(Calls().empty() && g_looks[kKitCar].kit == 2 && g_looks[kKitCar].parts[0] == 21, "not in a pursuit though");
    SelectPackHook(rollouts, nullptr, kKitPaint);
    Check(Calls() == C{{"select", {kKitPaint}}}, "except for paint, same as the game");
    g_cops = false;

    const auto told = [&] {
        for (int n = 0; n < 2; ++n) {
            UpdateLobby(g_session.data(), 0);
            Sleep(5100);
        }
        UpdateLobby(g_session.data(), 0);
        CarBuild b;
        return ReadBuild(LobbyBuild(g_session.data(), 0), b) ? b : CarBuild{};
    };
    g_tunings[kKitCar].stance[0] = 65;
    g_saveDue = GetTickCount() + 1500;
    Later();
    const CarBuild before = told();
    Check(before.look.kit == 2 && before.look.parts[0] == 21 && before.tuning.stance[0] == 10, "the lobby gets what you picked, but not every step of a slider");
    SaveLooks();
    Later();
    Check(told().tuning.stance[0] == 65, "it gets where the slider ended up");
    g_tunings[kKitCar].stance[1] = 30;
    SaveLooks();
    Later();
    Check(told().tuning.stance[1] == 30, "and a second slider, which makes your build longer");
    g_tunings[kKitCar].stance[1] = 0;
    SaveLooks();
    Later();
    Check(told().tuning.stance[1] == 0, "or shorter again");

    g_looks[kKitCar].kit = kKit;
    g_looks[kKitCar].parts[0] = 22;
    ShowParts();
}

void OtherBuilds()
{
    using C = std::vector<Call>;
    u8* profiles = g_profiles.data();
    const auto vehicle = [&](u32 k, u32 car, bool loaded = true) {
        u8* v = g_vehicleData.data() + kVehicleBase + kVehicleSize * k;
        v[kVehicleLoaded] = loaded;
        Field<u32>(v, kVehicleCar) = car;
    };
    Packs kits(kKitCar, {{{}, 0, 0, 50, 0, kKitCar, 0}, {{}, 0, 0, kKit, 0, kKitFile, 0}, {{}, 0, 0, 2, 0, 2002, 0}}), sounds(kSoundMenu, {{{}, 0, 0, 60, 0, 0, 0}, {{}, 0, 0, 61, 0, 777, 0}});
    Group* groups[] = {&kits.group, &g_kitPaints.group, &g_paints.group, &g_spoilers.group, &sounds.group};
    Field<Group**>(g_packList, 16) = groups;
    Field<u16>(g_packList, 20) = static_cast<u16>(std::size(groups));
    PacksThere(true);

    // you're player 0 in a kit car with the second spoiler, and player 1 has the same car with another build
    Field<u32>(g_game.data(), kGameVisibility) = 3;
    Car() = kKitCar;
    g_looks[kKitCar].paint = kKitPaint;
    g_tunings[kKitCar].stance[0] = 10;
    Tune(kKitCar);
    vehicle(kOwnVehicle, kKitCar);
    Field<u32>(g_session.data(), 27168) = 0;
    UpdateDrivers();
    Check(!g_byVehicle && Draws(kOwnVehicle, 5, 1) && Draws(9, 5, 1) && !Draws(9, 5, 0) && Draws(99, 5, 1) && Draws(9, 0, 0),
          "offline every copy of a car has your parts");

    CarBuild theirs;
    theirs.car = kKitCar;
    theirs.look.kit = 2;
    theirs.look.parts[0] = 21;
    theirs.tuning.stance[0] = 90;
    theirs.tuning.sound = 777;
    std::string text = BuildText(theirs);
    g_other.all = {{"ADDONCARS00", Fmt("%08X", kKitCar)}};
    for (size_t k = 0; k * 31 < text.size(); ++k)
        g_other.all.push_back({Fmt("ADDONBUILD%02u", static_cast<u32>(k)), text.substr(31 * k, 31)});
    g_other.Show();
    Field<u32>(g_session.data(), 27168) = 1;
    Field<u32>(profiles, kProfileInUse + 4) = 1;
    Field<int>(profiles + kProfileBase + kProfileSize, kProfileVehicle) = 6;
    vehicle(6, kKitCar);
    Calls();
    Later();
    Check(g_byVehicle && Calls() == C{{"swap", {6, kKitCar, 2002}}}, "online: another player's car gets their kit, and yours stays the way it is");
    Check(Draws(kOwnVehicle, 5, 1) && !Draws(kOwnVehicle, 5, 0) && Draws(6, 5, 0) && !Draws(6, 5, 1), "the same car has two different spoilers");
    Check(Draws(9, 5, 0) && !Draws(9, 5, 1) && Draws(99, 5, 0), "cars that aren't a player's are stock");
    Later();
    Check(Calls().empty(), "and that's all, until somebody changes something");

    UpdateLobby(g_session.data(), 0);
    Sleep(5100);   // the first message might still wait for its answer
    UpdateLobby(g_session.data(), 0);
    Check(LobbyTold() == Told::Yes, "the lobby took everything");
    std::string mine = LobbyBuild(g_session.data(), 0);
    CarBuild told;
    Check(ReadBuild(mine, told) && told.car == kKitCar && told.look.kit == kKit && told.look.paint == kKitPaint && told.look.parts[0] == 22 &&
              told.tuning.stance[0] == 10, "the others get your build");

    theirs.look.paint = kKitPaint;
    text = BuildText(theirs);
    for (size_t k = 0; k * 31 < text.size(); ++k)
        if (k + 1 < g_other.all.size())
            g_other.all[k + 1].second = text.substr(31 * k, 31);
        else
            g_other.all.push_back({Fmt("ADDONBUILD%02u", static_cast<u32>(k)), text.substr(31 * k, 31)});
    g_other.Show();
    Later();
    Check(Calls() == C{{"paint", {6, kKitPaintLook}}}, "a new paint doesn't load the car again");
    Driver late;
    late.vehicle = 6, late.car = kKitCar, late.worn = {kKitCar, kKitPaintLook};
    Look kitOnly;
    kitOnly.kit = 2;
    Dress(late, kitOnly);
    Check(Calls() == C{{"swap", {6, kKitCar, 2002}}, {"paint", {6, kKitPaintLook}}}, "a kit that gets here late keeps the paint the game gave them");
    SwapCarHook(6, kKitCar, 1);
    Check(Calls() == C{{"swap", {6, kKitCar, 2002}}, {"paint", {6, kKitPaintLook}}}, "when the game loads it, it comes with the kit and paint");
    SwapLiveryHook(6, kPaintCar, 4444, 1);
    Check(Calls() == C{{"swap", {6, kPaintCar}}}, "a livery we don't have is left out, because the game would wait for it forever");
    SwapLiveryHook(6, kStockCar, 4444, 1);
    Check(Calls() == C{{"swap", {6, kStockCar, 4444}}}, "the game's own cars keep what the game says");
    vehicle(6, kStockCar);
    Later();
    Check(Calls().empty() && Draws(6, 5, 0), "a build for another car isn't used");
    vehicle(6, kKitCar);
    Later();
    Calls();

    // player 1 moves to vehicle 7, then leaves
    vehicle(6, 0, false);
    vehicle(7, kKitCar);
    Field<int>(profiles + kProfileBase + kProfileSize, kProfileVehicle) = 7;
    g_other.all[1].second[0] ^= 1;   // half of a new build, so the last one stays
    g_other.Show();
    Later();
    Check(Draws(7, 5, 0), "a player's build follows them to another vehicle");
    Calls();
    Field<u32>(profiles, kProfileInUse + 4) = 0;
    Seat(4, nullptr, 0);
    Later();
    Check(Calls().empty(), "nobody's left to change");

    Car() = kKitCar;
    g_looks[kKitCar].paint = 0;
    SelectPackHook(g_rollouts.data(), nullptr, kKitPaint);
    Check(g_looks[kKitCar].paint == kKitPaint && Calls() == C{{"select", {kKitPaint}}}, "a paint from the online menu is remembered");
    FirstCarHook(profiles + kProfileBase, nullptr, kKitCar, 7, nullptr, nullptr);
    Later();
    Check(Calls() == C{{"first", {kKitCar, kKitFile}}, {"paint", {3, kKitPaintLook}}}, "you enter a lobby in your build");
    CustomizeOnline();

    Field<u32>(g_session.data(), 27168) = 0;
    UpdateDrivers();
    Check(!g_byVehicle && Draws(9, 5, 1) && Draws(kOwnVehicle, 5, 1), "offline again");
    Field<Group**>(g_packList, 16) = g_groups;
    Field<u16>(g_packList, 20) = static_cast<u16>(std::size(g_groups));
}

}  // namespace

// The game's image needs an address that this program might already be using, so start a second process that has it
// free from the beginning.
int main(int argc, char** argv)
{
    constexpr u32 kImageSize = 0xDE0000;
    void* const image = reinterpret_cast<void*>(kImageBase);
    if (argc < 2)
        return std::puts("which image?"), 2;
    if (!GetEnvironmentVariableA("LOOKS_TEST", nullptr, 0)) {
        SetEnvironmentVariableA("LOOKS_TEST", "1");
        STARTUPINFOA si = {sizeof(si)};
        PROCESS_INFORMATION pi;
        DWORD code = 2;
        if (!CreateProcessA(nullptr, GetCommandLineA(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
            return 2;
        if (VirtualAllocEx(pi.hProcess, image, kImageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) == image)
            ResumeThread(pi.hThread);
        else
            std::puts("no room for the image"), TerminateProcess(pi.hProcess, 2);
        if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_TIMEOUT)
            TerminateProcess(pi.hProcess, 2);
        GetExitCodeProcess(pi.hProcess, &code);
        return code;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f || std::fread(image, 1, kImageSize, f) < 0xD00000)
        return std::puts("cannot read the image"), 2;
    std::fclose(f);
    void** peb;
    __asm {
        mov eax, fs:[30h]
        mov peb, eax
    }
    peb[2] = image;   // what GetModuleHandleW(nullptr) returns
    Lay();
    ShowByVehicle(false);
    Entering();
    AfterPursuit();
    Duplicates();
    ListPictures();
    OnlineRules();
    TextOfBuilds();
    OtherBuilds();
    std::printf(g_failed ? "%d FAILED\n" : "all ok\n", g_failed);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_failed != 0);
}
