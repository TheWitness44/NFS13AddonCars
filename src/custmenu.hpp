// Customize Car's pages. It starts with one that has MODS, BODYKIT, SPOILER, HOOD, RIMS, BODY PARTS (a page with the
// other kinds of parts), TUNING (a page with STANCE, ENGINE SOUND and EXHAUST NOTE) and PAINT.
//
// The bodykit and part lists, the slider pages and the Autosculpt page that opens from a bodykit or part with zones are
// all new. They go in the screens below, and their states go in the menu's state machine (GAMELOGIC\GAMEMODES.BNDL).
// The mod and paint pages are the game's. In free roam the first page is new too, and the paint page is the one it has
// for the liveries on the Heroes cars. Online the game already has a first page, so that one gets the new links.
#pragma once

#include "bundle.hpp"
#include "paintpacks.hpp"

// free roam, free roam online, and the three online events
constexpr u32 kFreeRoamScreen = 371621;
constexpr std::array<u32, 5> kCustomizeScreens = {kFreeRoamScreen, 371720, 371725, 1019407, 1019814};
std::string ScreenFile(u32 screen);     // game-relative paths
extern const char* const kGameModes;

// string ids
struct CustomizeTexts {
    u32 bodykit = 0;    // the link on the first page
    u32 bodykits = 0;   // the bodykit page's title
    std::array<u32, kPartKindCount> part = {}, parts = {};   // the same for each kind of parts
    u32 body = 0;       // the page with links to the kinds of parts that aren't on the first page
    u32 sculpt = 0;     // title of the Autosculpt page
    u32 tune = 0, stance = 0, sound = 0, note = 0;   // used for both links and titles
    u32 locked = 0;     // why the links don't open during an event or a pursuit
    u32 noPublic = 0;   // why you can't take an addon car to a public match
};

// These replace whatever an earlier version put there. If the file isn't laid out like the game's, you get false +
// why and it stays the way it was.
// freeRoam is the free roam screen, because every list copies its rows from there. It can be the same bundle.
bool AddCustomizePages(Bundle& screen, u32 number, const Bundle& freeRoam, const CustomizeTexts& texts, std::string* why);
bool AddCustomizeStates(Bundle& gameModes, std::string* why);

// The states. Free roam opens kCustomizeState, and its ENTER goes to the game's mod class page until the plugin
// points it at the first page (for addon cars). Online, kOnlineState goes where the game's first page was and has that
// page and ours in it.
constexpr u32 kCustomizeState = 9100021, kFirstPageState = 9100022, kKitPageState = 9100023;
constexpr u32 PartPageState(u32 kind) { return 9100024 + kind; }
constexpr u32 kSculptPageState = 9100041, kBodyPageState = 9100042, kTunePageState = 9100043, kStancePageState = 9100044,
              kSoundPageState = 9100045, kNotePageState = 9100046, kOnlineState = 9100047;
constexpr u32 kModClassState = 0x19551F;

// The bodykit and part lists. The game's "Rollouts" doesn't have these properties, so the plugin adds them. They copy
// NumAvailablePaints and AvailablePaintData, and the names have to be the same length so the page's data keeps its
// layout.
#define KIT_COUNT_PROPERTY "NumAvailableShapes"
#define KIT_DATA_PROPERTY "AvailableShapeData"
#define KIT_SCULPTS_PROPERTY "CanSculptShapes"      // for each kit: whether it opens the Autosculpt page
#define BODY_COUNT_PROPERTY "NumAvailableExtras"     // how many of the BODY PARTS links the car has
#define ZONE_COUNT_PROPERTY "NumAvailableSculpt"
#define ZONE_DATA_PROPERTY "AvailableZonesData"
#define ZONE_SHARES_PROPERTY "SculptShares"          // how far each one is pulled, 0 to 1. Below 0 is the row that
                                                     // closes the page
#define TUNE_COUNT_PROPERTY "NumAvailableTuning"     // the links on the TUNING page
#define STANCE_COUNT_PROPERTY "NumAvailableStance"
#define STANCE_DATA_PROPERTY "AvailableStnceData"
#define STANCE_SHARES_PROPERTY "StanceShares"
#define SOUND_COUNT_PROPERTY "NumAvailableEngine"
#define SOUND_DATA_PROPERTY "AvailableEngneData"
#define NOTE_COUNT_PROPERTY "NumAvailableVoices"
#define NOTE_DATA_PROPERTY "AvailableVoiceData"
#define NOTE_SHARES_PROPERTY "VoiceShares"
#define ADDON_PROPERTY "InAddonCar"                  // locks public matches
#define PICTURE_COUNT_PROPERTY "NumListPictures"     // the pictures the screen loads for the open list
#define PICTURES_PROPERTY "ListPictures"

// the item types on the slider pages: Autosculpt, STANCE and EXHAUST NOTE
enum SliderPage : u32 { kZoneSliders, kStanceSliders, kNoteSliders, kSliderPages };
extern const char* const kSliderItems[kSliderPages];

u64 PackName(const std::string& s);   // a state machine name, which is up to 12 of " -/0-9A-Z_" packed into a u64
