#include "inductionsound.hpp"

#include <algorithm>
#include <cmath>
#include <list>
#include <regex>

#include "audio.hpp"
#include "genesys.hpp"

namespace {

constexpr u64 kPack = 0x0100000000000000ull;
constexpr u32 kSoundSetType = 0x207, kSoundSetWhine = 0x58;   // where a sound set points to its TurboWhine
// the stock sequences we build the custom ones from, and the cars that have them
constexpr u32 kWhineRecord = 0xD677C, kOneShot = 0xD67A2, kWhineCar = 122814;   // Impreza
constexpr u32 kTurboLoop = 0x17F630, kTurboLoopCar = 866774;                    // Bentley Supersports
constexpr u32 kBlowerLoop = 0xE8E92, kBlowerLoopCar = 122773;                   // SLS AMG
// a WaveSequenceItem's fields
constexpr u32 kItemId = 0x14, kItemEnd = 0x18, kItemStart = 0x1C, kItemVolume = 0x24, kItemPitch = 0x5C, kItemFadeIn = 0xA4,
              kItemFadeOut = 0xB8, kItemWaves = 0xE2;
// A ModulatingDoubleValue's fields. If it has a curve, the value goes from min to max along it. If not, it's just
// `plain`.
constexpr u32 kModMax = 0x20, kModMin = 0x24, kModPlain = 0x28, kModPoints = 0x34;

// block 0 without its import table, plus the table
struct Body {
    Bytes data;
    std::vector<Import> imports;

    explicit Body(const Resource& r) : data(r.Block(0)), imports(r.Imports())
    {
        if (r.impCount)
            data.resize(std::min<size_t>(data.size(), r.impOff));
    }
    u64 At(u32 offset) const
    {
        for (const Import& i : imports)
            if ((i.patch & 0x7FFFFFFF) == offset)
                return i.id;
        return 0;
    }
    void Point(u32 offset, u64 id)   // 0 clears it
    {
        imports.erase(std::remove_if(imports.begin(), imports.end(), [&](const Import& i) { return (i.patch & 0x7FFFFFFF) == offset; }),
                      imports.end());
        if (id)
            imports.push_back({id, offset | 0x80000000, 0});
    }
    void Store(Resource& r)
    {
        std::sort(imports.begin(), imports.end(), [](const Import& a, const Import& b) { return a.patch < b.patch; });
        Bytes out = data;
        out.resize((out.size() + 15) & ~size_t(15));
        r.impOff = imports.empty() ? 0 : static_cast<u32>(out.size());
        r.impCount = static_cast<u16>(imports.size());
        for (const Import& i : imports) {
            const size_t at = out.size();
            out.resize(at + 16);
            WrU64(out, at, i.id);
            WrU32(out, at + 8, i.patch);
            WrU32(out, at + 12, i.pad);
        }
        r.SetBlock(0, std::move(out));
    }
};

u64 SoundSetId(u32 car) { return Crc32(Fmt("%u_vehiclesound", car)); }

u64 WhineOf(const Bundle& hi, u32 car)
{
    const Resource* set = hi.Find(SoundSetId(car));
    return set && set->type == kSoundSetType ? Body(*set).At(kSoundSetWhine) : 0;
}

struct Whine {
    u64 blowOff[4] = {}, spool[2] = {};
    std::vector<u64> loops;
    float lag[4] = {1, 1, 1, 1};   // speed lost at full and at no speed, then gained at full and at no speed, as a share
                                   // per frame
    bool HasLag() const { return lag[2] < 1; }
};
constexpr float kTurboLag[4] = {0.07f, 0.02f, 0.2f, 0.05f};   // the same on every stock turbo
constexpr u32 kLoops = 0x40, kLag = 0x44, kLoopCount = 0x54, kLoopList = 0x58;   // in the record, after the one-shots at
                                                                                 // 0xC

Whine Read(const Bundle& b, u64 id)
{
    const Resource* r = b.Find(id);
    if (!r)
        Bad("the turbo record is missing");
    const Body body(*r);
    if (body.data.size() < kLoopList)
        Bad("the turbo record is not as expected");
    Whine w;
    for (int i = 0; i < 4; ++i)
        w.blowOff[i] = body.At(0xC + 8 * i);
    for (int i = 0; i < 2; ++i)
        w.spool[i] = body.At(0x2C + 8 * i);
    for (u32 i = 0; i < body.data[kLoopCount]; ++i)
        if (const u64 loop = body.At(RdU32(body.data, kLoops) + 8 * i))
            w.loops.push_back(loop);
    for (int i = 0; i < 4; ++i)
        w.lag[i] = RdF32(body.data, kLag + 4 * i);
    return w;
}

// the car file plus the resources to add, which only go in if everything worked
class Additions {
public:
    explicit Additions(Bundle& hi) : hi_(hi) {}

    const Resource* Find(u64 id) const
    {
        for (const Resource& r : list_)
            if (r.id == id)
                return &r;
        return hi_.Find(id);
    }
    // Adds a stock resource and everything it uses, unchanged. Anything that's not in the stock file is in the game's
    // shared files.
    u64 Take(const Bundle& from, u64 id)
    {
        std::vector<u64> todo{id};
        while (!todo.empty()) {
            const u64 next = todo.back();
            todo.pop_back();
            const Resource* r = Find(next) ? nullptr : from.Find(next);
            if (!r)
                continue;
            Add(*r, next);
            for (const Import& i : r->Imports())
                todo.push_back(i.id);
        }
        return id;
    }
    // Adds a changed copy of a resource `from` has, under a new number, along with everything it uses.
    u64 Make(const Bundle& from, u64 id, const std::function<void(Body&)>& change)
    {
        const Resource* r = from.Find(id);
        if (!r)
            Bad(Fmt("the stock sound %llx is missing", static_cast<unsigned long long>(id)));
        Body body(*r);
        change(body);
        const u64 made = Fresh();
        for (const u32 at : {0x14u, 0x3Cu})   // its id, in a sequence and in a turbo record
            if (at + 4 <= body.data.size() && RdU32(body.data, at) == static_cast<u32>(id))
                WrU32(body.data, at, static_cast<u32>(made));
        for (const Import& i : body.imports)
            Take(from, i.id);
        body.Store(Add(*r, made));
        return made;
    }
    u64 AddWave(const Bundle& from, const Samples& x, bool loop)
    {
        const Resource* like = from.Find(kPack | 0xD6798);   // any stock recording works, we just need its entry in the
                                                             // file
        if (!like)
            Bad("a stock recording is missing");
        const u64 made = Fresh();
        Add(*like, made).SetBlock(0, MakeWave(x, loop));
        return made;
    }
    // numbers that no stock resource has. The converter swaps them for the car's numbers later
    u64 Fresh()
    {
        while (Find(kPack | next_))
            ++next_;
        return kPack | next_++;
    }
    void Commit()
    {
        for (Resource& r : list_)
            hi_.res.push_back(std::move(r));
        list_.clear();
    }

private:
    Resource& Add(const Resource& r, u64 id)
    {
        list_.push_back(r);
        Resource& mine = list_.back();
        mine.id = id;
        const bool zipped = (hi_.flags & 1) != 0;
        if (mine.zipped != zipped) {
            for (int b = 0; b < 4; ++b)
                if (r.present[b])
                    mine.SetBlock(b, r.Block(b));
            mine.zipped = zipped;
        }
        return mine;
    }

    Bundle& hi_;
    std::list<Resource> list_;
    u32 next_ = 0x5AD00001;
};

std::vector<u32> WaveItems(const Resource& r, const Bundle& schemasIn)
{
    GenSchemas schemas(schemasIn);
    std::vector<u32> out;
    for (const auto& i : GenInstances(r, schemas))
        if (i.info->name == "Genesys.Gen.WaveSequenceItem")
            out.push_back(i.offset);
    return out;
}

void Louder(Bytes& data, u32 item, float gain)
{
    const u32 volume = item + kItemVolume;
    if (volume + kModPoints + 2 > data.size())
        Bad("a stock sound is not as expected");
    if (RdU16(data, volume + kModPoints)) {
        WrF32(data, volume + kModMax, RdF32(data, volume + kModMax) * gain);
        WrF32(data, volume + kModMin, RdF32(data, volume + kModMin) * gain);
    } else {
        WrF32(data, volume + kModPlain, RdF32(data, volume + kModPlain) * gain);
    }
}

// the sound files in the car's folder
enum Kind { kTurbo, kBlower, kBlowOff, kSpool };
struct Name {
    Kind kind;
    int level = -1;   // of a blow-off: 0 full, 1 high, 2 mid, 3 low, -1 all
};
constexpr const char* kLevels[4] = {"full", "high", "mid", "low"};

bool ParseName(const fs::path& p, Name& n)
{
    static const std::regex form("(turbo|supercharger)|(blowoff)(?:_(full|high|mid|low))?(?:_[0-9]+)?|(spool)(?:_[0-9]+)?");
    const std::string stem = Lower(p.stem().u8string());
    std::smatch m;
    if (Lower(p.extension().u8string()) != ".wav" || !std::regex_match(stem, m, form))
        return false;
    n = {m[1].matched ? (m[1] == "turbo" ? kTurbo : kBlower) : m[2].matched ? kBlowOff : kSpool};
    for (int l = 0; l < 4; ++l)
        if (m[3] == kLevels[l])
            n.level = l;
    return true;
}

// the loudest twentieth of a second
double Loudness(const Samples& x)
{
    constexpr size_t n = kRate / 20;
    double best = 0;
    for (size_t i = 0; i == 0 || i + n <= x.size(); i += n / 2)
        best = std::max(best, Rms(x.data() + i, std::min(n, x.size() - i)));
    return best;
}

// recordings of the same sound, all equally loud
struct Takes {
    std::vector<u64> waves;
    double level = 1, seconds = 0;
};

Takes AddTakes(Additions& add, const Bundle& impreza, std::vector<Samples> takes)
{
    Takes out;
    for (Samples& x : takes) {   // the one with the highest peak goes to full scale
        if (x.size() > 4 * kRate) {
            x.resize(4 * kRate);
            for (size_t i = 0; i < kRate / 2; ++i)
                x[x.size() - 1 - i] *= static_cast<float>(i) / (kRate / 2);
        }
        double peak = 0;
        for (const float s : x)
            peak = std::max<double>(peak, std::fabs(s));
        out.level = std::min(out.level, Loudness(x) * 0.97 / peak);
        out.seconds = std::max(out.seconds, static_cast<double>(x.size()) / kRate);
    }
    for (Samples& x : takes) {
        const double gain = out.level / Loudness(x);
        for (float& s : x)
            s = static_cast<float>(s * gain);
        out.waves.push_back(add.AddWave(impreza, x, false));
    }
    return out;
}

// plays one of the takes each time, at a set loudness. The stock ones go up to about 1
u64 OneShot(Additions& add, const Bundle& impreza, const Takes& takes, double loudness)
{
    return add.Make(impreza, kPack | kOneShot, [&](Body& b) {
        constexpr u32 item = 0x34, list = 0x120;
        const u32 end = list + 8 * static_cast<u32>(takes.waves.size());
        if (b.data.size() < list || RdU32(b.data, item + 0xD4) != list)
            Bad("the stock blow-off is not as expected");
        for (u32 at = list; at < b.data.size(); at += 8)
            b.Point(at, 0);
        b.data.resize(list);
        b.data.resize(end);
        for (size_t i = 0; i < takes.waves.size(); ++i)
            b.Point(list + 8 * static_cast<u32>(i), takes.waves[i]);
        WrU32(b.data, 0x24, end);
        WrU32(b.data, item + kItemId, static_cast<u32>(add.Fresh()));
        WrF32(b.data, item + kItemEnd, static_cast<float>(takes.seconds));
        WrF32(b.data, item + kItemStart, 0);
        WrF32(b.data, item + kItemVolume + kModPlain, static_cast<float>(std::min(8.0, loudness / takes.level)));
        b.data[item + kItemWaves] = static_cast<u8>(takes.waves.size());
    });
}

Samples LoadLoop(const fs::path& p, double rms)
{
    Samples x = LoadWav(p);
    if (x.size() > 6 * kRate) {
        x.resize(6 * kRate);
        x = Seamless(x, kRate / 12);
    }
    if (Rms(x) < 1e-5)
        Bad("is silent");
    SetLevel(x, rms);
    return x;
}

// The whine of a turbo. It goes up with the turbo's speed, from half the recording's pitch to its normal pitch.
u64 TurboLoop(Additions& add, const Bundle& impreza, const Bundle& bentley, const fs::path& file, float gain)
{
    const u64 wave = add.AddWave(impreza, LoadLoop(file, 0.25), true);
    return add.Make(bentley, kPack | kTurboLoop, [&](Body& b) {
        constexpr u32 items = 0x60, count = 0x2A, item = 0x6C, mixer = 0x308, points = 0x154;
        if (b.data.size() < 0x414 || RdU32(b.data, items) != item || RdU32(b.data, items + 8) != mixer || b.data[count] != 3 ||
            RdU32(b.data, item + kItemPitch + 0x2C) != points)
            Bad("the stock turbo whine is not as expected");
        // use one recording for the whole range instead of two
        WrU32(b.data, items + 4, mixer);
        b.data[count] = 2;
        b.Point(0x1A0, wave);
        b.Point(0x300, wave);
        WrU32(b.data, item + kItemId, static_cast<u32>(add.Fresh()));
        WrF32(b.data, item + kItemEnd, 1);
        WrF32(b.data, item + kItemStart, 0);
        WrF32(b.data, item + kItemFadeIn, 0.1f);
        WrF32(b.data, item + kItemFadeOut, 0);
        WrF32(b.data, item + kItemVolume + kModPlain, gain);
        WrF32(b.data, item + kItemPitch + kModMax, 1.0f);
        WrF32(b.data, item + kItemPitch + kModMin, 0.5f);
        for (u32 k = 0; k < 2; ++k) {   // a straight line: {x, y, .., slope in, .., slope out} at +0xC
            const u32 at = points + 36 * k + 0xC;
            WrF32(b.data, at, static_cast<float>(k));
            WrF32(b.data, at + 4, static_cast<float>(k));
            WrF32(b.data, at + 12, 1);
            WrF32(b.data, at + 20, 1);
        }
    });
}

// The whine of a supercharger. The revs set the pitch and the throttle sets the volume. It plays at its normal pitch
// at the limiter.
u64 BlowerLoop(Additions& add, const Bundle& impreza, const Bundle& sls, const fs::path& file, float gain)
{
    const u64 wave = add.AddWave(impreza, LoadLoop(file, 0.34), true);
    return add.Make(sls, kPack | kBlowerLoop, [&](Body& b) {
        constexpr u32 item = 0x60, pitch = 0x2AC;
        if (b.data.size() < 0x330 || !b.At(0x174) || RdU16(b.data, pitch + kModPoints) != 2)
            Bad("the stock supercharger whine is not as expected");
        b.Point(0x174, wave);
        WrU32(b.data, item + kItemId, static_cast<u32>(add.Fresh()));
        Louder(b.data, item, gain);
        const float top = RdF32(b.data, pitch + kModMax);
        WrF32(b.data, pitch + kModMin, RdF32(b.data, pitch + kModMin) / top);
        WrF32(b.data, pitch + kModMax, 1);
    });
}

}  // namespace

bool IsInductionSoundFile(const fs::path& p)
{
    Name n;
    return ParseName(p, n);
}

bool HasInductionSound(const Bundle& hi, u32 car) { return WhineOf(hi, car) != 0; }

bool ApplyInductionSound(const InductionSoundSpec& spec, u32 donor, Bundle& hi, const std::function<const Bundle*(u32 car)>& stock,
                         std::vector<std::string>& notes, std::string* err)
{
    try {
        Resource* set = hi.Find(SoundSetId(donor));
        if (!set || set->type != kSoundSetType)
            Bad("the original car's sound set is missing");
        auto car = [&](u32 id) -> const Bundle& {
            const Bundle* b = stock(id);
            if (!b)
                Bad(Fmt("there's no vanilla car %u", id));
            return *b;
        };
        Additions add(hi);
        Whine w;
        if (const u64 own = WhineOf(hi, donor))
            w = Read(hi, own);

        // use another car's, or none
        auto borrow = [&](const std::string& value, const char* key) {
            Whine other;
            if (Lower(value) == "none")
                return other;
            const u32 id = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 10));
            if (!id)
                Bad(Fmt("%s = %s isn't a vanilla car's number or none", key, value.c_str()));
            const Bundle& from = car(id);
            const u64 record = WhineOf(from, id);
            if (!record)
                Bad(Fmt("%s = %u: that car doesn't have a turbo or supercharger sound", key, id));
            other = Read(from, record);
            for (const u64 s : other.blowOff)
                add.Take(from, s);
            for (const u64 s : other.spool)
                add.Take(from, s);
            for (const u64 s : other.loops)
                add.Take(from, s);
            return other;
        };
        bool turbo = false;   // it has custom turbo sounds now, and those need a turbo's lag
        if (!spec.turbo.empty())
            w = borrow(spec.turbo, "Turbo");
        if (!spec.blowOff.empty()) {
            const Whine other = borrow(spec.blowOff, "BlowOff");
            std::copy(other.blowOff, other.blowOff + 4, w.blowOff);
            turbo = Lower(spec.blowOff) != "none";
        }

        // the volumes are changed copies of the sequences
        std::map<u64, u64> louder;
        auto scale = [&](u64& id, float dB) {
            if (!id || !dB)
                return;
            u64& mine = louder[id];
            if (!mine) {
                const Resource* r = add.Find(id);
                if (!r)
                    Bad("a stock sound is missing");
                const auto items = WaveItems(*r, car(kWhineCar));
                Bundle one;
                one.flags = hi.flags;
                one.res.push_back(*r);
                mine = add.Make(one, id, [&](Body& b) {
                    for (const u32 item : items)
                        Louder(b.data, item, std::pow(10.0f, dB / 20));
                });
            }
            id = mine;
        };
        for (u64& s : w.loops)
            scale(s, spec.turboVolume);
        for (u64& s : w.spool)
            scale(s, spec.turboVolume);
        for (u64& s : w.blowOff)
            scale(s, spec.blowOffVolume);

        // the custom recordings
        const float turboGain = std::pow(10.0f, spec.turboVolume / 20), blowOffGain = std::pow(10.0f, spec.blowOffVolume / 20);
        const fs::path* loop[2] = {};
        std::vector<Samples> blow[5], spool;   // blow[4] is for every level
        for (const fs::path& p : spec.files) {
            Name n;
            if (!ParseName(p, n))
                continue;
            try {
                if (n.kind == kTurbo || n.kind == kBlower)
                    loop[n.kind] = &p;
                else {
                    Samples x = LoadWav(p);
                    if (Loudness(x) < 1e-4)
                        Bad("is silent");
                    if ((n.kind == kSpool ? spool : blow[n.level < 0 ? 4 : n.level]).size() == 8)
                        Bad("is one too many, you can have up to 8 of a sound");
                    (n.kind == kSpool ? spool : blow[n.level < 0 ? 4 : n.level]).push_back(std::move(x));
                }
            } catch (const std::exception& e) {
                Bad(p.filename().u8string() + " " + e.what());
            }
        }
        if (loop[kTurbo] || loop[kBlower]) {
            w.loops.clear();
            for (const int k : {kTurbo, kBlower}) {
                if (!loop[k])
                    continue;
                try {
                    w.loops.push_back(k == kTurbo ? TurboLoop(add, car(kWhineCar), car(kTurboLoopCar), *loop[k], turboGain)
                                                  : BlowerLoop(add, car(kWhineCar), car(kBlowerLoopCar), *loop[k], turboGain));
                } catch (const std::exception& e) {
                    Bad(loop[k]->filename().u8string() + " " + e.what());
                }
            }
            turbo = turbo || loop[kTurbo];
        }
        if (std::any_of(std::begin(blow), std::end(blow), [](const auto& b) { return !b.empty(); })) {
            Takes takes[5];
            for (int l = 0; l < 5; ++l)
                if (!blow[l].empty())
                    takes[l] = AddTakes(add, car(kWhineCar), std::move(blow[l]));
            constexpr double kLoud[4] = {0.9, 0.75, 0.5, 0.2};   // quieter when the turbo is slower, like the stock ones
            for (int l = 0; l < 4; ++l) {
                int from = !takes[l].waves.empty() ? l : 4;
                for (int far = 1; from == 4 && takes[4].waves.empty() && far < 4; ++far)   // use the closest level that
                                                                                           // has files
                    for (const int other : {l - far, l + far})
                        if (from == 4 && other >= 0 && other < 4 && !takes[other].waves.empty())
                            from = other;
                w.blowOff[l] = OneShot(add, car(kWhineCar), takes[from], kLoud[l] * blowOffGain);
            }
            turbo = true;
        }
        if (!spool.empty()) {
            const Takes takes = AddTakes(add, car(kWhineCar), std::move(spool));
            w.spool[0] = OneShot(add, car(kWhineCar), takes, 0.25 * turboGain);
            w.spool[1] = OneShot(add, car(kWhineCar), takes, 0.17 * turboGain);
            turbo = true;
        }
        if (turbo && !w.HasLag())
            std::copy(kTurboLag, kTurboLag + 4, w.lag);

        const int blowOffs = static_cast<int>(std::count_if(w.blowOff, w.blowOff + 4, [](u64 s) { return s != 0; }));
        const bool any = !w.loops.empty() || blowOffs || w.spool[0] || w.spool[1];
        u64 record = 0;
        if (any)
            record = add.Make(car(kWhineCar), kPack | kWhineRecord, [&](Body& b) {
                if (b.data.size() < kLoopList || RdU32(b.data, kLoops) != kLoopList)
                    Bad("the stock turbo record is not as expected");
                for (u32 at = 0xC; at < b.data.size(); at += 4)
                    b.Point(at, 0);
                b.data.resize(kLoopList);
                b.data.resize(kLoopList + 8 * w.loops.size());
                for (u32 i = 0; i < 4; ++i)
                    b.Point(0xC + 8 * i, w.blowOff[i]);
                for (u32 i = 0; i < 2; ++i)
                    b.Point(0x2C + 8 * i, w.spool[i]);
                for (u32 i = 0; i < w.loops.size(); ++i)
                    b.Point(kLoopList + 8 * i, w.loops[i]);
                for (u32 i = 0; i < 4; ++i)
                    WrF32(b.data, kLag + 4 * i, w.lag[i]);
                b.data[kLoopCount] = static_cast<u8>(w.loops.size());
            });
        Body body(*set);
        body.Point(kSoundSetWhine, record);
        body.Store(*set);
        add.Commit();   // `set` isn't valid anymore after this
        notes.push_back(any ? Fmt("turbo and supercharger sounds: %d whine(s), %d of 4 blow-offs%s", static_cast<int>(w.loops.size()),
                                  blowOffs, w.spool[0] || w.spool[1] ? ", spool-up" : "")
                            : "no turbo or supercharger sounds");
        return true;
    } catch (const std::exception& e) {
        if (err)
            *err = e.what();
        return false;
    }
}
