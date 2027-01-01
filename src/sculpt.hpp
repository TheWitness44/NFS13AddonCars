// Autosculpt: zones that pull parts of a car into a different shape from 0 to 100 %, like the sliders in Undercover.
// Each point is where it was, plus every zone's offset times how far that zone is pulled.
//
// The offsets are in a .sculpt file next to the car file, with the same name. NFS13AddonCars.exe --sculpt makes it by
// comparing the car file to copies that have one zone pulled all the way. The converter puts a number on the car's
// sculpted meshes (renderables) and collects their offsets in one file, and that's what the plugin uses
// (sculptlive.hpp).
#pragma once

#include "byteio.hpp"
#include "carmesh.hpp"

struct SculptPoint {
    u16 vertex;
    i16 move[3];   // in the mesh's units (10 m / 32767)
    i16 turn[4];   // half the change of its tangent frame, as a quaternion at the same scale. 0 if the mesh doesn't have
                   // one
};
static_assert(sizeof(SculptPoint) == 16);

struct SculptPull {   // what a zone does to one of the renderable's meshes
    u16 zone = 0, mesh = 0;
    std::vector<SculptPoint> points;
};

struct SculptMeshInfo {
    u32 vertices = 0, stride = 0;
    u32 turn = 0;   // where the tangent frame is in a vertex, 0 if it doesn't have one
};

struct SculptPart {   // a renderable
    u32 id = 0;       // its number in a .sculpt file, or the car in the plugin's file
    std::vector<SculptMeshInfo> meshes;
    std::vector<SculptPull> pulls;
};

// reads and writes lists of them. zones is how many zones the pulls can name
void WriteSculptParts(ByteWriter& w, const std::vector<SculptPart>& parts);
std::vector<SculptPart> ReadSculptParts(ByteReader& r, size_t zones);

struct SculptFile {
    std::vector<std::string> zones;
    std::vector<SculptPart> parts;
    bool Load(const fs::path& p, std::string* why = nullptr);
    bool Save(const fs::path& p) const;
};

fs::path SculptPath(const fs::path& carFile);   // the .sculpt file of a car file

// makes the zones, each from a copy of the car file with that one pulled
bool MakeSculpt(const Bundle& car, const std::vector<std::pair<std::string, fs::path>>& zones, SculptFile& out, std::string* why);

// One zone for the plugin: its menu item, where it starts, and where it shows. That's which car file (the car's
// number or a kit's), and with which part from the menu (the mark on its models). 0 is the body, so it always shows.
struct SculptZone {
    u32 pack = 0, car = 0, start = 0;
    std::set<std::pair<u32, u16>> shows;
};

struct SculptTable {
    std::string stamp;   // of the conversion this is from
    std::vector<SculptZone> zones;
    std::vector<SculptPart> parts;   // by their marks, starting at 1. Their pulls use the zones above
    bool Load(const fs::path& p);
    bool Save(const fs::path& p) const;
};

constexpr size_t kSculptMark = 0x1A;   // a word in a renderable's header that's 0 in every file from the game

// Marks the car's sculpted meshes and returns how many. Call it before their numbers change, and after the models
// have theirs (MarkParts).
// zones: where the file's zones are in the table
int MarkSculpt(Bundle& car, const SculptFile& file, u32 vehicle, u32 carNumber, const std::vector<u32>& zones, SculptTable& table);
