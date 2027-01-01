// The Customize Car menu (UI\SCREENS2). The game has the mod classes TIRES, NITROUS, CHASSIS, BODY and TRANSMISSION,
// and this adds more after them.
#pragma once

#include "bundle.hpp"

// the screens with the menu in them, and each one has a separate copy (game-relative paths)
extern const char* const kModMenuScreens[];
extern const size_t kModMenuScreenCount;

struct MenuClass {
    u32 nameId;           // string id of its name
    std::string rpc;      // its internal name
    std::string speech;   // its speech command
};

// Adds the classes after TRANSMISSION in order, so they're classes 6, 7 and so on. changed is false if the bundle
// doesn't have this menu or already has the classes. You get false + why if the menu isn't laid out like the game's.
bool AddModClasses(Bundle& b, const std::vector<MenuClass>& classes, bool& changed, std::string* why);

// gets a widget's text (type 0x70: u32 length, the text, a 0, padding to 16)
bool JsonText(const Resource& r, std::string& text);
void SetJsonText(Resource& r, const std::string& text);
