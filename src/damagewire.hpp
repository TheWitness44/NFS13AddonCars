// Sets up crash damage for a car that doesn't have any, or where it's broken. It figures out which part of the body
// is which piece of the stock car it's based on, cuts the meshes where two pieces meet, and copies the bones and
// weights over one piece at a time. The rule it has to follow is in damage.hpp.
//
// The car doesn't need separate meshes for this. Anything that's separate (a mirror, the glass on a light, a door)
// goes to one piece as a whole, and a one-mesh body gets cut into its bumpers and corners. Only things that swing
// (the doors, hood and trunk) have to be separate. If a door is connected to the body, it just stays on.
#pragma once

#include "bundle.hpp"

struct WiredPiece {
    u32 bone = 0;
    float stockArea = 0, area = 0;   // m2, on the model that has the most of it
};

struct AddedPoint {   // a point on a cut, or the copy of one for the other side
    struct Source {
        u32 vertex;
        float share;
        bool flipped;   // its tangent frame counts as negative
    };
    std::vector<Source> from;
};

struct WireReport {
    std::vector<WiredPiece> pieces;
    u32 models = 0, boneless = 0, points = 0;   // models we set up, models without bones (they can't bend), points we
                                                // added
    std::map<std::pair<u64, u32>, std::vector<AddedPoint>> added;   // by model and mesh. They come after the points the
                                                                    // mesh already had
};

bool WireDamage(Bundle& car, const Bundle& stock, WireReport& out, std::string* why);
