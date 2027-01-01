// Keeps what we got from converting a car in the addons folder's _cache. As long as nothing about the car changes,
// its converted files stay and we only have to redo the files that every car shares.
//
// Cars get converted one after another, and each one gets numbers that nothing else uses. So a kept car also
// remembers what it asked about the numbers in use back then, and it only gets reused if converting it now would give
// the same files.
#pragma once

#include "common.hpp"
#include "sculpt.hpp"

// what a car asked about the numbers in use while it was converted, and which ones it took
struct IdNotes {
    std::map<u64, bool> asked;
    std::set<u64> took;
};

// numbers in use
class IdSet {
public:
    size_t count(u64 id) const
    {
        const bool used = ids_.count(id) != 0;
        if (notes_ && !notes_->took.count(id))
            notes_->asked.emplace(id, used);
        return used;
    }
    bool insert(u64 id)
    {
        if (notes_)
            notes_->took.insert(id);
        return ids_.insert(id).second;
    }
    void clear() { ids_.clear(); }
    void Note(IdNotes* notes) { notes_ = notes; }   // from now on. null stops it
    bool SameAnswers(const IdNotes& notes) const
    {
        for (const auto& [id, used] : notes.asked)
            if ((ids_.count(id) != 0) != used)
                return false;
        return true;
    }

private:
    std::unordered_set<u64> ids_;
    IdNotes* notes_ = nullptr;
};

struct CarPaint {
    u32 id;    // low half of its resource id
    u32 rgb;   // its main color, for the screen
};

struct ConvertedCar {
    std::string key;                             // covers everything it was made from
    std::map<std::string, std::string> files;    // written, relative to the output root -> size and time

    u32 vehicleId = 0;
    IdNotes ids, lows, cars, slots;              // whole ids, their low halves, car numbers, slots
    u32 partSlot = 0;                            // which number its models' marks use (PartNumber)
    u32 sculptParts = 0;                         // how many the cars before it had. Its mesh marks continue from there
    Bytes rims;                                  // a picture of its stock rims, if it can have others

    std::unordered_map<u64, u64> numbers;        // the original's resource ids -> the new ones
    std::vector<CarPaint> paints;
    std::map<u32, u32> entry;                    // the words of the car list entry that stats.ini changed
    std::vector<std::pair<u32, u32>> kits;       // which of the addon's kits it got, and their file numbers
    std::string callouts;                        // the manufacturer cops say
    std::map<u32, u32> vocabularies;             // the callouts it replaced -> the manufacturer's
    std::vector<SculptPart> sculpt;              // its Autosculpt meshes. Their pulls count this car's zones from 0
    std::vector<std::set<std::pair<u32, u16>>> shows;   // and where each zone shows up (SculptZone)
    bool ownSound = false;
    int textIds = 0;

    bool Load(const fs::path& p);
    bool Save(const fs::path& p) const;
};
