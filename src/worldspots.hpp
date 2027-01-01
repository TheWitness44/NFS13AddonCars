// Adds new jack spots anywhere in the world, next to the game's.
//
// A spot is a record in the gameplay file's spot list (GAMEPLAY.BNDL 0x01000000000E92CB), plus three markers in the
// world's trigger file (HAWAII\TRIGGERS.BNDL): the parked car, the area around it, and the point next to it that car
// swaps use. The game sizes its tables from both files. The only exception is the list of live spots, which has a
// fixed length that it doesn't check (spotlist.hpp).
#pragma once

#include "bundle.hpp"

struct SpotSpec {
    int number = 0;            // the n of [Spot n]. Saves know the spot by this and the car's number
    float pos[3] = {};         // where the car is, on the ground, in meters with y up
    float heading = 0;         // degrees, 0 = +z, 90 = +x
    float pitch = 0;           // degrees nose up, for slopes
    int colour = 0;            // which of the car's paints, 0 = the first
    std::string place;         // the district name it shows. Empty uses the closest stock spot's
    bool otherSide = false;    // puts the swap point on the other side of the car, if there's a wall in the way
};

class WorldSpots {
public:
    // the world file to add to and the gameplay file's spot list
    bool Load(const fs::path& triggers, const Bytes& spotList, std::string* err);

    // adds a spot for car vid, with the district name of the closest spot
    bool Add(const SpotSpec& spec, u32 vid, u32 paint, std::string* err);
    void SetLastPlace(u32 text) { records_.back()[3] = text; }   // gives it a different district name

    int Added() const { return static_cast<int>(records_.size()); }
    // puts the new records into the spot list. False if it isn't laid out the way we expect
    bool ApplyRecords(Resource& spotList, std::string* err) const;
    bool SaveTriggers(const fs::path& path, std::string* err);

    // how many spots the game has room for (including the stock ones)
    void SetLimit(int limit) { limit_ = limit; }

    static const char* kTriggers;          // HAWAII\TRIGGERS.BNDL
    static const u64 kSpotList = 0x01000000000E92CBull;

private:
    struct Marker {
        float pos[3];
        u32 id, kind;
        float quat[4], size[3];
    };
    static_assert(sizeof(Marker) == 48, "a marker is 48 bytes in the file");
    u32 NewId(u32 vid, int number, const char* role) const;
    Bytes BuildTriggers(const Bytes& body) const;

    Bundle bundle_;
    std::vector<Marker> markers_;               // new ones
    std::vector<std::array<u32, 11>> records_;  // new spot records
    std::unordered_set<u32> ids_;               // marker and spot ids in use
    struct Known { float x, y, z; u32 place; };
    std::vector<Known> stock_;                  // where the spots in the list are, for their district names
    int listed_ = 0, limit_ = 184;
};
