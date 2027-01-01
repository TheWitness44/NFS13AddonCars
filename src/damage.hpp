// Checks if a car comes apart cleanly in a crash.
//
// Every car file has eight crash clips, one for each side and corner. When a zone takes damage, its clip dents the
// car by moving bones in the skeleton. A piece that comes off (a mirror, a bumper corner, a window) is a bone that
// the clip shrinks down to nothing. So if something is only partly on that bone, or connected to something on another
// bone, it gets dragged into a long spike. Vanilla cars never share a point between two pieces.
#pragma once

#include "bundle.hpp"

struct DamageFault {
    u32 points = 0;      // held by both pieces
    u32 edges = 0;       // edges that connect one to the other
    float at[3] = {};    // the middle of them in meters: left, up, forward
};

struct DamagePiece {
    u32 zone = 0, percent = 0;   // the clip that takes it off, and at how much damage
};

// how a car breaks
struct DamageRig {
    std::vector<int> parents;            // of its bones
    std::map<u32, DamagePiece> pieces;   // the bones that come off
    std::vector<u32> pieceOf;            // for every bone: itself or the closest one above it that comes off, otherwise
                                         // the car (0)
    std::map<u32, std::string> joints;   // bones that swing while you drive, like doors, the hood and mirrors
};

struct DamageReport {
    std::map<u32, DamagePiece> pieces;                          // by bone, where 0 is the car itself
    // by model and the two pieces' bones
    std::map<std::pair<u64, std::pair<u32, u32>>, DamageFault> faults;
    u32 models = 0;      // that have bones
    u32 loose = 0;       // points on a piece that comes off
};

const char* DamageZone(u32 zone);
bool ReadDamageRig(const Bundle& car, DamageRig& rig, std::string* why);
// For cars with nothing modeled under the panels. Crashes don't move the bones anymore and nothing swings. You still
// get the damage that the paint shader draws (dents, creases and scratches) wherever you got hit.
bool KeepShape(Bundle& car, std::string* why);
bool CheckDamage(const Bundle& car, DamageReport& out, std::string* why);
