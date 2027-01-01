#include "convertedcar.hpp"

#include "byteio.hpp"

namespace {

constexpr u32 kMagic = 0x32524143;   // "CAR2"

void Write(ByteWriter& w, const IdNotes& n)
{
    w.U32(static_cast<u32>(n.asked.size()));
    for (const auto& [id, used] : n.asked) {
        w.U64(id);
        w.U32(used);
    }
    w.U32(static_cast<u32>(n.took.size()));
    for (const u64 id : n.took)
        w.U64(id);
}

IdNotes ReadNotes(ByteReader& r)
{
    IdNotes n;
    for (u32 k = r.Count(12); k; --k) {
        const u64 id = r.U64();
        n.asked[id] = r.U32() != 0;
    }
    for (u32 k = r.Count(8); k; --k)
        n.took.insert(r.U64());
    return n;
}

template <class Pairs>
void WritePairs(ByteWriter& w, const Pairs& pairs)
{
    w.U32(static_cast<u32>(pairs.size()));
    for (const auto& [a, b] : pairs) {
        w.U32(a);
        w.U32(b);
    }
}

template <class Add>
void ReadPairs(ByteReader& r, const Add& add)
{
    for (u32 k = r.Count(8); k; --k) {
        const u32 a = r.U32();
        add(a, r.U32());
    }
}

}  // namespace

bool ConvertedCar::Save(const fs::path& p) const
{
    ByteWriter w;
    w.U32(kMagic);
    w.Str(key);
    w.U32(static_cast<u32>(files.size()));
    for (const auto& [rel, stamp] : files) {
        w.Str(rel);
        w.Str(stamp);
    }
    w.U32(vehicleId);
    for (const IdNotes* n : {&ids, &lows, &cars, &slots})
        Write(w, *n);
    w.U32(partSlot);
    w.U32(sculptParts);
    w.Str(std::string(rims.begin(), rims.end()));
    w.U32(static_cast<u32>(numbers.size()));
    for (const auto& [was, now] : numbers) {
        w.U64(was);
        w.U64(now);
    }
    w.U32(static_cast<u32>(paints.size()));
    for (const CarPaint& paint : paints) {
        w.U32(paint.id);
        w.U32(paint.rgb);
    }
    WritePairs(w, entry);
    WritePairs(w, kits);
    w.Str(callouts);
    WritePairs(w, vocabularies);
    w.U32(ownSound);
    w.U32(static_cast<u32>(textIds));
    w.U32(static_cast<u32>(shows.size()));
    for (const auto& zone : shows)
        WritePairs(w, zone);
    WriteSculptParts(w, sculpt);
    return WriteWholeFile(p, w.out);
}

bool ConvertedCar::Load(const fs::path& p)
{
    Bytes b;
    *this = {};
    if (!ReadWholeFile(p, b))
        return false;
    ByteReader r(b);
    if (r.U32() == kMagic) {
        key = r.Str();
        for (u32 k = r.Count(8); k; --k) {
            const std::string rel = r.Str();
            files[rel] = r.Str();
        }
        vehicleId = r.U32();
        for (IdNotes* n : {&ids, &lows, &cars, &slots})
            *n = ReadNotes(r);
        partSlot = r.U32();
        sculptParts = r.U32();
        const std::string picture = r.Str();
        rims.assign(picture.begin(), picture.end());
        for (u32 k = r.Count(16); k; --k) {
            const u64 was = r.U64();
            numbers[was] = r.U64();
        }
        ReadPairs(r, [&](u32 id, u32 rgb) { paints.push_back({id, rgb}); });
        ReadPairs(r, [&](u32 at, u32 v) { entry[at] = v; });
        ReadPairs(r, [&](u32 kit, u32 number) { kits.push_back({kit, number}); });
        callouts = r.Str();
        ReadPairs(r, [&](u32 was, u32 now) { vocabularies[was] = now; });
        ownSound = r.U32() != 0;
        textIds = static_cast<int>(r.U32());
        shows.resize(r.Count(4));
        for (auto& zone : shows)
            ReadPairs(r, [&](u32 file, u32 mark) { zone.insert({file, static_cast<u16>(mark)}); });
        sculpt = ReadSculptParts(r, shows.size());
        if (r.ok)
            return true;
    }
    *this = {};
    return false;
}
