// Customize Car for addon cars in single player. Like the online menu, it starts with a page that has MODS, BODYKIT,
// SPOILER, HOOD, RIMS, BODY PARTS (a page with the other kinds of parts), TUNING (a page with STANCE, ENGINE SOUND
// and EXHAUST NOTE) and PAINT.
//
// That page, the bodykit and part lists, and the Autosculpt page that opens from a bodykit or part with zones are all
// new. They go in the free roam screen (UI\SCREENS2\371621.BNDL), and their states go in the menu's state machine
// (GAMELOGIC\GAMEMODES.BNDL). The mod and paint pages are the game's. It uses that same paint page for the liveries
// on the Heroes cars.
#pragma once

#include "bundle.hpp"
#include "paintpacks.hpp"

extern const char* const kCustomizeScreen;   // game-relative paths
extern const char* const kGameModes;

// string ids
struct CustomizeTexts {
    u32 bodykit = 0;    // the link on the first page
    u32 bodykits = 0;   // the bodykit page's title
    std::array<u32, kPartKindCount> part = {}, parts = {};   // the same for each kind of parts
    u32 body = 0;       // the page with links to the kinds of parts that aren't on the first page
    u32 sculpt = 0;     // title of the Autosculpt page
    u32 tune = 0, stance = 0, sound = 0, note = 0;   // used for both links and titles
    u32 locked = 0;     // why the links don't open during a pursuit
    u32 noPublic = 0;   // why you can't take an addon car to a public match
};

// These replace whatever an earlier version put there. If the file isn't laid out like the game's, you get false +
// why and it stays the way it was.
bool AddCustomizePages(Bundle& screen, const CustomizeTexts& texts, std::string* why);
bool AddCustomizeStates(Bundle& gameModes, std::string* why);

// The states. Free roam opens kCustomizeState, and its ENTER goes to the game's mod class page until the plugin
// points it at the first page (for addon cars).
constexpr u32 kCustomizeState = 9100021, kFirstPageState = 9100022, kKitPageState = 9100023;
constexpr u32 PartPageState(u32 kind) { return 9100024 + kind; }
constexpr u32 kSculptPageState = 9100041, kBodyPageState = 9100042, kTunePageState = 9100043, kStancePageState = 9100044,
              kSoundPageState = 9100045, kNotePageState = 9100046;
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
#define PICTURE_COUNT_PROPERTY "NumListPictures"     // the pictures free roam loads for the open list
#define PICTURES_PROPERTY "ListPictures"

// the item types on the slider pages: Autosculpt, STANCE and EXHAUST NOTE
enum SliderPage : u32 { kZoneSliders, kStanceSliders, kNoteSliders, kSliderPages };
extern const char* const kSliderItems[kSliderPages];

u64 PackName(const std::string& s);   // a state machine name, which is up to 12 of " -/0-9A-Z_" packed into a u64
