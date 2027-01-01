// The menu's paints and liveries, which are Gameplay paint packs (GAMELOGIC\GAMEPLAY.BNDL). A car list entry names a
// group (word 13). Each pack in it has a name, a small picture, and either a paint or (on Heroes cars) a livery. A
// livery is the car list entry (word 1) whose files replace the car's.
#pragma once

#include "bundle.hpp"

struct PaintPack {
    u32 paint = 0;    // the paint resource's number, or
    u32 livery = 0;   // the livery's number
    u32 id = 0;       // its number (GameChangerID), and no other pack can have the same one
    u32 image = 0;    // UI\IMAGES\STREAMED\<image>.BNDL
    u32 name = 0;     // string id
};

struct PaintGroup {
    u32 id = 0;
    std::vector<PaintPack> packs;   // the game counts these in a byte
};

// A car's spoilers, hoods and so on are body models in its files, and the game only shows one of them
// (customize.cpp). What you pick from in the menu is a group of packs too, with one for each option. They're in the
// order of the marks on the models, which go in a word that's 0 in every file from the game.
// n is the group's number, starting at 1. Every car has a slot with a number for each kind (AddonBuild), and the
// plugin gets a table of them.
struct PartKind {
    const char* section;        // for addon.ini and the folder with its pictures. In capitals, it's the title of its page
    const char* one;            // in capitals, it's the link on the first page
    const char* token;          // what the state machine calls the page
    const char *count, *data, *sculpts;   // the page's list, and which items in it have Autosculpt zones (custmenu.hpp)
};
// add new kinds at the end, because the looks file and the groups depend on the order
constexpr PartKind kPartKinds[] = {
    {"spoilers", "spoiler", "TO_SPOIL", "NumAvailableAddons", "AvailableAddonData", "CanSculptAddons"},
    {"hoods", "hood", "TO_HOOD", "NumAvailableBonnet", "AvailableHoodsData", "CanSculptBonnet"},
    {"rims", "rims", "TO_RIMS", "NumAvailableWheels", "AvailableWheelData", "CanSculptWheels"},
    // the links for everything from here on are on the BODY PARTS page, since a page only has room for 8 (the tier's
    // sources, 252 bytes each at +2100)
    {"front bumpers", "front bumper", "TO_FRONT", "NumAvailableFBumps", "AvailableFrontData", "CanSculptFronts"},
    {"rear bumpers", "rear bumper", "TO_REAR", "NumAvailableRBumps", "AvailableRearsData", "CanSculptRears"},
    {"skirts", "skirts", "TO_SKIRTS", "NumAvailableSkirts", "AvailableSkirtData", "CanSculptSkirts"},
    {"roofs", "roof", "TO_ROOF", "NumAvailableRoofed", "AvailableRoofsData", "CanSculptRoofs"},
    {"roof scoops", "roof scoop", "TO_SCOOP", "NumAvailableScoops", "AvailableScoopData", "CanSculptScoops"},
    {"trunks", "trunk", "TO_TRUNK", "NumAvailableTrunks", "AvailableTrunkData", "CanSculptTrunks"},
    {"mirrors", "mirrors", "TO_MIRRORS", "NumAvailableMirror", "AvailableMirrsData", "CanSculptMirrors"},
    {"exhausts", "exhaust", "TO_EXHAUST", "NumAvailableExhaus", "AvailableExhstData", "CanSculptExhausts"},
};
constexpr u32 kPartKindCount = static_cast<u32>(std::size(kPartKinds));
constexpr u32 kRims = 2;   // these come from other cars (rims.hpp) and not from the car's models
constexpr u32 kFirstPageKinds = 3;   // the kinds that have a link on the first page
static_assert(kPartKindCount - kFirstPageKinds <= 8, "there's no room left on the BODY PARTS page");
constexpr u32 kPartGroups = 0x80000000;   // higher than any number the game and the converter use
constexpr u32 PartGroupId(u32 car, u32 kind) { return kPartGroups | (kind + 1) << 24 | car; }   // car numbers are 24 bits
constexpr u32 PartGroupCar(u32 group) { return group & 0xFFFFFF; }
constexpr u32 PartGroupKind(u32 group) { return (group >> 24 & 0x7F) - 1; }
constexpr size_t kModelMark = 0x1A, kMaxOptions = 32, kMaxPartGroups = 2047;
constexpr u32 kMostStock = 100;   // vanilla cars only have rims to pick from. They get one number each, at the very end
constexpr u32 kPartSlots = (kMaxPartGroups - kMostStock) / kPartKindCount;
constexpr u32 PartNumber(u32 slot, u32 kind) { return slot * kPartKindCount + kind + 1; }
constexpr u32 StockNumber(u32 n) { return kMaxPartGroups - n; }   // n: from 0
constexpr u16 PartMark(u32 n, u32 option) { return static_cast<u16>(n * kMaxOptions + option); }

// The Autosculpt list: a car's zones, then the row that closes the page. It uses 0, since none of the kinds of parts
// do.
constexpr u32 SculptGroupId(u32 car) { return kPartGroups | car; }
constexpr u32 kSculptStep = 5;   // percent per button press

constexpr u64 kPaintPacksRes = 0x010000000017D1C0ull;
constexpr size_t kMaxPacks = 255;

std::vector<PaintGroup> ReadPaintGroups(const Resource& r);
// false if the resource isn't laid out like the game's
bool AddPaintGroups(Resource& r, const std::vector<PaintGroup>& groups);

// for paints the game doesn't have a pack for: a picture like the game's (kThumbW x kThumbH RGBA) and a name
Bytes PaintSwatch(u32 rgb);
Bytes SpeakerPicture();   // for an engine sound
std::string ColourName(u32 rgb);
