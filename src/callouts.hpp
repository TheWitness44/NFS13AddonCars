// What the cops call a car on the radio.
//
// Every car names a vocabulary in the game's speech database. That has lines for the exact model, and its parent is
// the kind of car ("sports car") for voices that don't have a line for the model. An addon car would normally keep
// the original car's vocabulary, so the cops would say the wrong model. Instead we make one out of the lines that
// only name the manufacturer ("Suspect vehicle is a Mercedes").
#pragma once

#include <functional>
#include <map>

#include "bundle.hpp"

class Callouts {
public:
    static const char* kSpeech;   // EN_US\SPEECH\SPEECHEVENTSEQUENCES.BNDL

    bool Load(const fs::path& speech, std::string* err);
    // Points a car file's callouts at its manufacturer's. used gets the old vocabulary -> the new one. False if the
    // game has no lines for that manufacturer, or the file doesn't name a vocabulary.
    bool Apply(const std::string& maker, Bundle& car, const std::function<bool(u32)>& idFree, std::map<u32, u32>& used);
    // the manufacturer's vocabulary for a car that had another one. It's made the first time it's needed, 0 if there
    // isn't one
    u32 VocabularyFor(const std::string& maker, u32 was, const std::function<bool(u32)>& idFree);
    bool Added() const { return !made_.empty(); }
    bool Save(const fs::path& speech) const;

private:
    struct Line {
        Resource* from;      // the vocabulary it's in
        u32 at;
        u32 voice;
        int colour;          // 0-7 in the game's order, -1 if it doesn't name a color
    };
    bool Read(Resource& vocabulary);

    Bundle speech_;
    std::map<u32, Line> lines_;                            // by line id
    std::map<u32, u32> parents_;                           // vocabulary -> its parent, 0 for none
    std::map<std::pair<std::string, u32>, u32> made_;      // (maker, kind of car) -> vocabulary
};
