#include "callouts.hpp"

#include <algorithm>

#include "genesys.hpp"

const char* Callouts::kSpeech = "EN_US\\SPEECH\\SPEECHEVENTSEQUENCES.BNDL";

namespace {

const std::pair<const char*, std::vector<u32>> kMakers[] = {
#include "callout_table.inc"
};

// the schemas of a vocabulary (Genesys.Gen.Speech.*). Every instance starts with an import of its schema
constexpr u64 kVocabulary = 0x100000000108D48ull;
constexpr u64 kColourLine = 0x100000000123548ull;
constexpr u64 kPlainLine = 0x100000000108D7Bull;
constexpr u64 kScriptLine = 0x1000000000F1DE3ull;
constexpr u64 kWaves = 0x1000000000F1DE2ull;
constexpr u32 kAnyCar = 1084799;   // the parent of every kind of car

// a vocabulary: 0C parent (import), 14 the only voice that can use it, 18 id, 1C lines with a color, 20 plain lines,
// 24 and 26 how many of each
constexpr u32 kVocabularySize = 0x28;
// one voice's lines with a color: 0C voice, 10 a list for each color, 30 kind of line, 32 their lengths
constexpr u32 kColourSize = 0x3C, kColours = 8;
constexpr u16 kColourKind = 2;
// one voice's lines without a color: 0C voice, 10 list, 14 kind of line, 16 length
constexpr u32 kPlainSize = 0x18;
constexpr u16 kPlainKind = 3;
// a line: 0C voice (import), 14 id, 18 its recording, which has the wave id at 0C
constexpr u32 kLineSize = 0x1C, kWavesSize = 0x10;

u32 Low(u64 id) { return static_cast<u32>(id); }

u32 Append(Bytes& b, u32 bytes)
{
    const u32 at = static_cast<u32>(b.size());
    b.resize(at + bytes);
    return at;
}

}  // namespace

bool Callouts::Read(Resource& r)
{
    const Bytes& b = r.Block(0);
    if (b.size() < kVocabularySize)
        return false;
    std::map<u32, u64> imports;
    for (const Import& i : r.Imports())
        imports[i.patch & 0x7FFFFFFF] = i.id;
    auto add = [&](u32 list, u32 count, int colour) {
        if (list + 4 * static_cast<size_t>(count) > b.size())
            return false;
        for (u32 k = 0; k < count; ++k) {
            const u32 at = RdU32(b, list + 4 * k);
            if (at + static_cast<size_t>(kLineSize) > b.size() || imports[at] != kScriptLine)
                return false;
            const u32 waves = RdU32(b, at + 0x18);
            if (!waves)
                continue;   // a few lines in the game have no recording
            if (waves + static_cast<size_t>(kWavesSize) > b.size() || imports[waves] != kWaves)
                return false;
            lines_.emplace(RdU32(b, at + 0x14), Line{&r, at, Low(imports[at + 0x0C]), colour});
        }
        return true;
    };
    const u32 colours = RdU32(b, 0x1C), plains = RdU32(b, 0x20), colourCount = RdU16(b, 0x24), plainCount = RdU16(b, 0x26);
    if ((colourCount && colours + static_cast<size_t>(kColourSize) * colourCount > b.size()) ||
        (plainCount && plains + static_cast<size_t>(kPlainSize) * plainCount > b.size()))
        return false;
    parents_[Low(r.id)] = Low(imports[0x0C]);
    for (u32 k = 0; k < colourCount; ++k)
        for (u32 c = 0; c < kColours; ++c) {
            const u32 at = colours + kColourSize * k;
            if (!add(RdU32(b, at + 0x10 + 4 * c), b[at + 0x32 + c], static_cast<int>(c)))
                return false;
        }
    for (u32 k = 0; k < plainCount; ++k) {
        const u32 at = plains + kPlainSize * k;
        if (RdU16(b, at + 0x14) == kPlainKind && !add(RdU32(b, at + 0x10), b[at + 0x16], -1))
            return false;
    }
    return true;
}

bool Callouts::Load(const fs::path& speech, std::string* err)
{
    if (!speech_.Load(speech, err))
        return false;
    // the lines point into this list, so it can't move when we add vocabularies
    speech_.res.reserve(speech_.res.size() + 256);
    for (Resource& r : speech_.res) {
        if (r.type != 0x15)
            continue;
        const auto imports = r.Imports();
        if (imports.empty() || imports.front().id != kVocabulary || (imports.front().patch & 0x7FFFFFFF) != 0)
            continue;
        if (!Read(r)) {
            if (err)
                *err = Fmt("unexpected layout of vocabulary %u", Low(r.id));
            return false;
        }
    }
    return true;
}

u32 Callouts::VocabularyFor(const std::string& maker, u32 was, const std::function<bool(u32)>& idFree)
{
    const auto* known = std::find_if(std::begin(kMakers), std::end(kMakers), [&](const auto& m) { return maker == m.first; });
    const auto old = parents_.find(was);
    if (known == std::end(kMakers) || old == parents_.end())
        return 0;
    // the original car's kind. Some cars only name the kind in the first place
    const u32 parent = old->second && old->second != kAnyCar ? old->second : was;
    const auto made = made_.find({maker, parent});
    if (made != made_.end())
        return made->second;

    // the manufacturer's lines for each voice, in id order
    struct Voice {
        std::vector<const Line*> colour[kColours], plain;
        bool colours = false;
    };
    std::map<u32, Voice> voices;
    for (u32 id : known->second) {
        const auto l = lines_.find(id);
        if (l == lines_.end())
            continue;
        Voice& v = voices[l->second.voice];
        (l->second.colour < 0 ? v.plain : v.colour[l->second.colour]).push_back(&l->second);
        v.colours |= l->second.colour >= 0;
    }
    if (voices.empty() || speech_.res.size() == speech_.res.capacity())
        return 0;

    u32 id = 0;
    for (int salt = 0; !id || !idFree(id) || parents_.count(id); ++salt)
        id = Crc32(Fmt("callouts:%s:%u:%d", maker.c_str(), parent, salt)) & 0x7FFFFFFF;

    Bytes b;
    std::vector<Import> imports;
    auto import = [&](u32 at, u64 what) { imports.push_back({what, 0x80000000u | at, 0}); };
    // copies lines to the end with their list first, and returns where the list is
    auto list = [&](const std::vector<const Line*>& lines) {
        const u32 at = Append(b, 4 * static_cast<u32>(lines.size()));
        for (size_t k = 0; k < lines.size(); ++k) {
            const Bytes& from = lines[k]->from->Block(0);
            const u32 waves = RdU32(from, lines[k]->at + 0x18);
            const u32 line = Append(b, kLineSize), copy = Append(b, kWavesSize);
            std::copy_n(from.begin() + lines[k]->at, kLineSize, b.begin() + line);
            std::copy_n(from.begin() + waves, kWavesSize, b.begin() + copy);
            WrU32(b, at + 4 * k, line);
            WrU32(b, line + 0x18, copy);
            import(line, kScriptLine);
            import(line + 0x0C, 0x100000000000000ull | lines[k]->voice);
            import(copy, kWaves);
        }
        return at;
    };
    const Resource* like = speech_.Find(0x100000000000000ull | was);
    const Bytes& stock = like->Block(0);
    Append(b, kVocabularySize);
    std::copy_n(stock.begin(), 0x0C, b.begin());
    WrU32(b, 0x18, id);
    import(0, kVocabulary);
    import(0x0C, 0x100000000000000ull | parent);
    const u32 colourCount = static_cast<u32>(std::count_if(voices.begin(), voices.end(), [](const auto& v) { return v.second.colours; }));
    const u32 plainCount = static_cast<u32>(std::count_if(voices.begin(), voices.end(), [](const auto& v) { return !v.second.plain.empty(); }));
    const u32 colours = Append(b, kColourSize * colourCount), plains = Append(b, kPlainSize * plainCount);
    WrU32(b, 0x1C, colours);
    WrU32(b, 0x20, plains);
    WrU16(b, 0x24, static_cast<u16>(colourCount));
    WrU16(b, 0x26, static_cast<u16>(plainCount));
    u32 c = colours, p = plains;
    for (const auto& [voice, v] : voices) {
        if (v.colours) {
            WrU32(b, c + 0x08, 0xA30F0118);   // the same schema hashes the game uses
            WrU32(b, c + 0x0C, voice);
            WrU16(b, c + 0x30, kColourKind);
            import(c, kColourLine);
            for (u32 k = 0; k < kColours; ++k) {
                WrU32(b, c + 0x10 + 4 * k, list(v.colour[k]));
                b[c + 0x32 + k] = static_cast<u8>(v.colour[k].size());
            }
            c += kColourSize;
        }
        if (!v.plain.empty()) {
            WrU32(b, p + 0x08, 0x71219360);
            WrU32(b, p + 0x0C, voice);
            WrU32(b, p + 0x10, list(v.plain));
            WrU16(b, p + 0x14, kPlainKind);
            b[p + 0x16] = static_cast<u8>(v.plain.size());
            import(p, kPlainLine);
            p += kPlainSize;
        }
    }
    std::sort(imports.begin(), imports.end(), [](const Import& x, const Import& y) { return x.patch < y.patch; });

    Resource r = *like;
    r.id = 0x100000000000000ull | id;
    SetBody(r, std::move(b), imports);
    speech_.res.push_back(std::move(r));
    parents_[id] = parent;
    made_[{maker, parent}] = id;
    return id;
}

bool Callouts::Save(const fs::path& speech) const
{
    Bundle sorted = speech_;   // the lines point into the list, so leave that one alone
    std::sort(sorted.res.begin(), sorted.res.end(), [](const Resource& a, const Resource& b) { return a.id < b.id; });
    std::error_code ec;
    fs::create_directories(speech.parent_path(), ec);
    return sorted.Save(speech);
}

bool Callouts::Apply(const std::string& maker, Bundle& car, const std::function<bool(u32)>& idFree, std::map<u32, u32>& used)
{
    GenSchemas schemas(car);
    bool done = false;
    for (Resource& r : car.res) {
        if (r.type != 0x15)
            continue;
        for (const GenInstance& i : GenInstances(r, schemas)) {
            if (i.info->name != "Genesys.Gen.VehicleComponent")
                continue;
            // 7C is the car's vocabularies, 88 is how many
            Bytes b = r.Block(0);
            if (i.offset + 0x8Au > b.size() || RdU16(b, i.offset + 0x88) != 1 || RdU32(b, i.offset + 0x7C) + 4ull > b.size())
                continue;
            const u32 at = RdU32(b, i.offset + 0x7C);
            const u32 was = RdU32(b, at), id = VocabularyFor(maker, was, idFree);
            if (!id)
                continue;
            used[was] = id;
            WrU32(b, at, id);
            r.SetBlock(0, std::move(b));
            done = true;
        }
    }
    return done;
}
