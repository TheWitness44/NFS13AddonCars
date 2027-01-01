// The rows for slider pages. Easy Drive doesn't have any, so these show the item's name, how far it's pulled in
// percent, and a bar like the ones in Settings. They're added to the free roam screen and made from the paint page's
// rows.
#pragma once

#include "bundle.hpp"

// items is the name of the item type that gets these rows instead of plain ones. It has to have "Name" and "Value",
// which is 0 to 1, or below 0 if the row is only a name. This replaces the rows from an earlier version. You get
// false + why if the screen isn't laid out like the game's.
bool AddSliderRows(Bundle& screen, const std::string& items, std::string* why);
