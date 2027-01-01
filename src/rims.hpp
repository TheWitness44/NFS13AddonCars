// Puts rims from other cars on a car.
//
// A wheel in a car file (in the graphics spec's records) is a list of models: the tire, the rim with the brake disc
// in it, and the caliper, which doesn't turn. To add a set of rims, we take another car's, fit them to this car's
// wheels, and put them after the wheel's other models. They're marked with the option they're for like any other part
// (paintpacks.hpp), so the game only draws the one you picked (customize.cpp).
#pragma once

#include <functional>
#include <set>

#include "bundle.hpp"

// how far something goes, away from the axle and along it (up is outwards)
struct WheelExtent {
    float in = 1e9f, out = 0, back = 1e9f, front = -1e9f;
    void Add(const WheelExtent& e);
    bool Empty() const { return back > front; }
};

// The outline of something from the side, in 1 cm rings around the axle. It's how far out it comes, or how far in.
constexpr size_t kRings = 40;
constexpr float kRing = 0.01f;
using WheelOutline = std::array<float, kRings>;

struct WheelShape {
    WheelExtent rim, disc;   // disc: the brake disc that's part of the rim's models
    WheelOutline brakes, spokes;   // the outside of the disc and caliper, and the inside of the rim that has to clear it
    float caliper = 0;       // how far it reaches, which is how we tell a disc from everything else. 0: none
    std::set<u64> metals;    // the rim's materials, because some parts of a rim are as small as a disc
    bool ownDisc = false;    // the car's disc is a separate model, so it stays no matter which rim you pick
};

// what the front and rear wheels in a car file are like
struct RimFit {
    std::array<WheelShape, 2> wheels;
    Bytes picture;   // a picture of its stock front rim for the menu (kThumbW x kThumbH RGBA)
};

struct RimSet {
    struct Model {
        Resource model;
        std::vector<Resource> meshes;   // for close up and far away
    };
    std::string name;
    std::array<std::vector<Model>, 2> rims;   // front, rear
    std::array<WheelShape, 2> wheels;
    std::vector<Resource> materials;   // everything these use except the textures
    std::vector<Resource> textures;
    Bytes picture;
};

// gets the rims from a car file. spec is its graphics spec
bool ReadRims(const Bundle& car, u64 spec, RimSet& out, std::string* why);

// Measures the car's wheels and marks its stock rims. Call it before the car's resources get their numbers, because a
// marked model isn't the original car's anymore.
bool MarkOwnRims(Bundle& car, u64 spec, u16 mark, RimFit& out, std::string* why);

// Gives the car these sets, marked firstMark, firstMark + 1 and so on. number gets you the number for a new resource
// with these contents. The textures aren't included, since those go in the file every car shares.
bool AddRims(Bundle& car, u64 spec, const RimFit& fit, const std::vector<const RimSet*>& sets, u16 firstMark,
             const std::function<u64(const Resource&)>& number, std::string* why);

// writes the car's number and tire sizes into the graphics spec, for the plugin to read in the game (tuning.hpp)
bool MarkCar(Bundle& car, u64 spec, u32 number, std::string* why);

// gives r this number, including anywhere its contents mention it
void GiveNumber(Resource& r, u64 id);
