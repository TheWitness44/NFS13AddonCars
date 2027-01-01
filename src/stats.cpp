#include "stats.hpp"

#include <cstdlib>

#include "genesys.hpp"

namespace {

enum class Fmt_ { F, I, H, B, H2 };

struct MenuField { const char* key; int word; Fmt_ fmt; const char* desc; };
const MenuField kMenu[] = {
    {"TopSpeedMph", 15, Fmt_::F, "top speed shown in menus (mph)"},
    {"TopSpeedMph2", 14, Fmt_::F, "second top speed value in the entry (use unknown; stock cars mostly match the first)"},
    {"ZeroToSixtySeconds", 16, Fmt_::F, "0-60 mph time shown in menus (s)"},
    {"Horsepower", 17, Fmt_::I, "horsepower shown in menus"},
    {"RatingAcceleration", 18, Fmt_::F, "rating bar out of 10 (most likely acceleration)"},
    {"RatingTopSpeed", 19, Fmt_::F, "rating bar out of 10 (most likely top speed)"},
    {"RatingHandling", 20, Fmt_::F, "rating bar out of 10 (most likely handling)"},
    {"RatingStrength", 21, Fmt_::F, "rating bar out of 10 (most likely strength)"},
    {"RatingOffRoad", 22, Fmt_::F, "rating bar out of 10 (most likely off-road)"},
    {"Rating6", 23, Fmt_::F, "rating bar out of 10 (meaning unknown)"},
    {"PeakPowerRpm", 26, Fmt_::H2, "rpm of peak power shown in menus"},
    {"Year", 27, Fmt_::I, "model year shown in menus"},
};

struct NamedField { const char* section; const char* key; const char* cls; int nth; u32 off; const char* desc; };
const NamedField kNamed[] = {
    {"Body", "MassKg", "RaceCarPhysicalDefinition.PhysicalDefinition.RigidBody", 0, 0xA8, "weight (kg)"},
    {"Engine", "TopSpeedMph", "Engine", 0, 0x10C, "top speed the physics allows (mph)"},
    {"Engine", "AeroTopSpeedMph", "AerodynamicBehaviour", 0, 0x60,
     "top speed in the aerodynamics block (mph); stock cars match the engine's"},
    {"Engine", "IdleRpm", "Engine.Power_curve", 0, 0x20, "torque curve start (rpm)"},
    {"Engine", "TorqueAtIdleNm", "Engine.Power_curve", 0, 0x3C, "torque at IdleRpm (Nm)"},
    {"Engine", "PeakTorqueRpm", "Engine.Power_curve", 0, 0x34, "rpm of peak torque"},
    {"Engine", "PeakTorqueNm", "Engine.Power_curve", 0, 0x44, "peak torque (Nm)"},
    {"Engine", "RevLimiterRpm", "Engine.Power_curve", 0, 0x2C, "rev limiter (rpm)"},
    {"Engine", "TorqueAtLimiterNm", "Engine.Power_curve", 0, 0x40, "torque at RevLimiterRpm (Nm)"},
    {"Engine", "EngineBraking1", "Engine.Power_curve", 0, 0x0C, "engine braking torque (Nm, negative)"},
    {"Engine", "EngineBraking2", "Engine.Power_curve", 0, 0x10, "engine braking torque (Nm, negative)"},
    {"Engine", "EngineBraking3", "Engine.Power_curve", 0, 0x14, "engine braking torque (Nm, negative)"},
    {"Drivetrain", "FrontTorqueShare", "Engine.Differentials", 0, 0x14,
     "most likely the front axle's share of torque (0.15 = 15:85)"},
    {"Brakes", "Front", "BrakeBehaviour", 0, 0x10, "front brake strength"},
    {"Brakes", "Rear", "BrakeBehaviour", 0, 0x14, "rear brake strength"},
};
const char* kCurve[3][2] = {{"IdleRpm", "TorqueAtIdleNm"}, {"PeakTorqueRpm", "PeakTorqueNm"}, {"RevLimiterRpm", "TorqueAtLimiterNm"}};

double Num(const std::string& s, bool* ok)
{
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    *ok = end && end != s.c_str();
    return v;
}

// The shortest text that reads back as the same number, so a stats.ini nobody touched doesn't change anything (same
// as show() in car_stats.py).
std::string Show(double v, Fmt_ f)
{
    if (f != Fmt_::F)
        return Fmt("%lld", static_cast<long long>(v));
    std::string text;
    for (int digits = 6; digits < 10; ++digits) {
        text = Fmt("%.*g", digits, v);
        if (static_cast<float>(std::strtod(text.c_str(), nullptr)) == static_cast<float>(v))
            break;
    }
    return text;
}

double Read(const Bytes& b, size_t off, Fmt_ f)
{
    switch (f) {
    case Fmt_::F: return RdF32(b, off);
    case Fmt_::I: return RdU32(b, off);
    case Fmt_::H: return RdU16(b, off);
    case Fmt_::B: return b[off];
    case Fmt_::H2: return RdU16(b, off + 2);
    }
    return 0;
}

void Write(Bytes& b, size_t off, Fmt_ f, double v)
{
    switch (f) {
    case Fmt_::F: WrF32(b, off, static_cast<float>(v)); break;
    case Fmt_::I: WrU32(b, off, static_cast<u32>(static_cast<long long>(v))); break;
    case Fmt_::H: WrU16(b, off, static_cast<u16>(static_cast<long long>(v))); break;
    case Fmt_::B: b[off] = static_cast<u8>(static_cast<long long>(v)); break;
    case Fmt_::H2: WrU16(b, off + 2, static_cast<u16>(static_cast<long long>(v))); break;
    }
}

struct Target {
    u64 rid;
    u32 off;
    Fmt_ fmt;
    std::string typeName;
};

// the addon's handling record and physical definition in its HI file
struct StatsCar {
    u64 handling = 0, physical = 0;
    std::map<u64, std::vector<GenInstance>> instances;
    std::unique_ptr<GenSchemas> schemas;

    bool Init(const Bundle& hi, u32 vid, std::string* why)
    {
        schemas = std::make_unique<GenSchemas>(hi);
        const Resource* root = hi.Find((0x01000000ull << 32) | vid);
        if (!root) {
            *why = "no physics record";
            return false;
        }
        for (const auto& imp : root->Imports()) {
            const Resource* r = hi.Find(imp.id);
            if (!r || r->type != 0x15)
                continue;
            auto inst = GenInstances(*r, *schemas);
            if (!inst.empty() && inst.front().info->name == "Genesys.Gen.HandlingBehaviour")
                handling = r->id;
        }
        physical = (0x01000002ull << 32) | vid;
        if (!handling || !hi.Find(physical)) {
            *why = "there's no handling data in the car's files";
            return false;
        }
        for (u64 rid : {handling, physical})
            instances[rid] = GenInstances(*hi.Find(rid), *schemas);
        return true;
    }

    bool Locate(const std::string& cls, int nth, u64* rid, u32* at)
    {
        for (u64 r : {handling, physical}) {
            int seen = 0;
            for (const auto& in : instances[r])
                if (in.info->name == "Genesys.Gen." + cls && seen++ == nth) {
                    *rid = r;
                    *at = in.offset;
                    return true;
                }
        }
        return false;
    }

    // every plain number in the handling record and the rigid body, named <class>#<n>+0x<offset>[<index>] in file
    // order (same as advanced_fields() in car_stats.py)
    std::vector<std::pair<std::string, Target>> Advanced()
    {
        std::vector<std::pair<std::string, Target>> out;
        for (u64 rid : {handling, physical}) {
            std::map<std::string, int> counters;
            for (const auto& in : instances[rid]) {
                std::string shortName = in.info->name;
                if (shortName.rfind("Genesys.Gen.", 0) == 0)
                    shortName = shortName.substr(12);
                if (rid == physical && (shortName.size() < 9 || shortName.compare(shortName.size() - 9, 9, "RigidBody") != 0))
                    continue;
                const int nth = counters[shortName]++;
                for (const auto& f : in.info->fields) {
                    const GenSchema* t = f.type ? schemas->Get(f.type) : nullptr;
                    if (!t)
                        continue;
                    Fmt_ fmt;
                    if (t->name == "float32_t") fmt = Fmt_::F;
                    else if (t->name == "uint8_t" || t->name == "bool8_t") fmt = Fmt_::B;
                    else if (t->name == "uint16_t") fmt = Fmt_::H;
                    else if (t->name == "uint32_t") fmt = Fmt_::I;
                    else continue;
                    const u32 n = (f.flags & 0xFFFF) ? (f.flags & 0xFFFF) : 1;
                    for (u32 k = 0; k < n; ++k) {
                        std::string key = Fmt("%s#%d+0x%03x", shortName.c_str(), nth, f.offset);
                        if (n > 1)
                            key += Fmt("[%u]", k);
                        out.push_back({key, {rid, in.offset + f.offset + k * f.size, fmt, t->name}});
                    }
                }
            }
        }
        return out;
    }
};

}  // namespace

bool EngineRevs(const Bundle& hi, u32 vehicleId, const fs::path& statsIni, float* idle, float* limiter)
{
    StatsCar car;
    std::string why;
    u64 rid;
    u32 at;
    if (!car.Init(hi, vehicleId, &why) || !car.Locate("Engine.Power_curve", 0, &rid, &at))
        return false;
    const Bytes& body = hi.Find(rid)->Block(0);
    if (at + 0x30 > body.size())
        return false;
    *idle = RdF32(body, at + 0x20);
    *limiter = RdF32(body, at + 0x2C);
    Ini ini;
    if (!statsIni.empty() && ini.Load(statsIni)) {
        for (auto [key, out] : {std::pair<const char*, float*>{"IdleRpm", idle}, {"RevLimiterRpm", limiter}}) {
            bool ok = false;
            const double v = ini.Has("Engine", key) ? Num(ini.Get("Engine", key), &ok) : 0;
            if (ok)
                *out = static_cast<float>(v);
        }
    }
    return true;
}

bool ApplyStatsIni(const Ini& ini, u32 vid, Bundle& hi, Bundle& lo, Bytes& entry, std::vector<std::string>& changes,
                   std::string* err)
{
    auto fail = [&](const std::string& why) {
        if (err)
            *err = why;
        return false;
    };
    // the [Menu] numbers
    for (const auto& m : kMenu) {
        if (!ini.Has("Menu", m.key))
            continue;
        bool ok;
        const double v = Num(ini.Get("Menu", m.key), &ok);
        if (!ok)
            return fail(Fmt("Menu.%s isn't a number", m.key));
        const double old = Read(entry, 4 * m.word, m.fmt);
        Write(entry, 4 * m.word, m.fmt, v);
        const double now = Read(entry, 4 * m.word, m.fmt);
        if (now != old)
            changes.push_back(Fmt("Menu.%s %s -> %s", m.key, Show(old, m.fmt).c_str(), Show(now, m.fmt).c_str()));
    }

    // The car's handling record and physical definition. If the LO file has something different (a mod with only an
    // HI file uses the original car's LO), we only change the HI file, since that's the car you drive.
    StatsCar car;
    std::string why;
    if (!car.Init(hi, vid, &why))
        return fail(why);
    const u64 handling = car.handling, physical = car.physical;
    bool loSame = true;
    std::map<u64, Bytes> bodies;
    for (u64 rid : {handling, physical}) {
        bodies[rid] = hi.Find(rid)->Block(0);
        const Resource* l = lo.Find(rid);
        loSame = loSame && l && l->Block(0) == bodies[rid];
    }
    if (!loSame)
        changes.push_back("note: the LO file has different handling than the HI file, so only the HI file got changed");
    auto put = [&](u64 rid, u32 off, Fmt_ f, double v, const std::string& label) {
        Bytes& b = bodies[rid];
        if (off + 4 > b.size())
            return;
        const double old = Read(b, off, f);
        Write(b, off, f, v);
        const double now = Read(b, off, f);
        if (now != old)
            changes.push_back(Fmt("%s %s -> %s", label.c_str(), Show(old, f).c_str(), Show(now, f).c_str()));
    };
    auto number = [&](const std::string& sec, const std::string& key, double* v) {
        if (!ini.Has(sec, key))
            return false;
        bool ok;
        *v = Num(ini.Get(sec, key), &ok);
        return ok;
    };

    std::map<std::string, double> values;
    for (const auto& n : kNamed) {
        u64 rid;
        u32 at;
        if (!car.Locate(n.cls, n.nth, &rid, &at))
            return fail(Fmt("no %s in this car", n.cls));
        double v;
        if (number(n.section, n.key, &v))
            put(rid, at + n.off, Fmt_::F, v, Fmt("%s.%s", n.section, n.key));
        values[n.key] = RdF32(bodies[rid], at + n.off);
    }
    int pi = 0;
    for (const auto& in : car.instances[handling]) {
        if (in.info->name != "Genesys.Gen.Point2DWithTangents" || pi >= 3)
            continue;
        put(handling, in.offset + 0x0C, Fmt_::F, values[kCurve[pi][0]], Fmt("TorqueCurve.%s", kCurve[pi][0]));
        put(handling, in.offset + 0x10, Fmt_::F, values[kCurve[pi][1]], Fmt("TorqueCurve.%s", kCurve[pi][1]));
        ++pi;
    }

    // gearboxes
    int gbn = 0;
    for (const auto& in : car.instances[handling]) {
        if (in.info->name != "Genesys.Gen.Gearbox")
            continue;
        ++gbn;
        const std::string sec = Fmt("Gearbox%d", gbn);
        const Bytes& b = bodies[handling];
        const u32 first = RdU32(b, in.offset + 0x4C);
        const u16 count = RdU16(b, in.offset + 0x50);
        double v;
        if (number(sec, "FinalDrive", &v))
            put(handling, in.offset + 0x38, Fmt_::F, v, sec + ".FinalDrive");
        if (number(sec, "Reverse", &v))
            put(handling, in.offset + 0x0C + 0x10, Fmt_::F, v, sec + ".Reverse");
        for (u32 g = 1; g < count; ++g) {
            const std::string key = Fmt("Gear%u", g);
            if (!ini.Has(sec, key))
                continue;
            std::string s = ini.Get(sec, key);
            double parts[4];
            int got = 0;
            for (size_t p = 0; got < 4;) {
                size_t comma = s.find(',', p);
                bool ok;
                parts[got++] = Num(s.substr(p, comma == std::string::npos ? std::string::npos : comma - p), &ok);
                if (!ok)
                    return fail(sec + "." + key + " needs 4 numbers");
                if (comma == std::string::npos)
                    break;
                p = comma + 1;
            }
            if (got != 4)
                return fail(sec + "." + key + " needs 4 numbers: ratio, upshift rpm, downshift rpm, 4th value");
            const u32 at = first + 0x1C * g;
            put(handling, at + 0x10, Fmt_::F, parts[0], sec + "." + key + ".ratio");
            put(handling, at + 0x14, Fmt_::F, parts[1], sec + "." + key + ".upshift");
            put(handling, at + 0x0C, Fmt_::F, parts[2], sec + "." + key + ".downshift");
            put(handling, at + 0x18, Fmt_::F, parts[3], sec + "." + key + ".value4");
        }
    }

    // [Advanced]
    auto adv = ini.sections.find("advanced");
    if (adv != ini.sections.end() && !adv->second.empty()) {
        std::map<std::string, Target> known;
        for (auto& [key, t] : car.Advanced())
            known[key] = t;
        for (const auto& [key, value] : adv->second) {
            auto k = known.find(key);
            if (k == known.end())
                return fail("there's nothing called this under [Advanced]: " + key);
            bool ok;
            const double v = Num(value, &ok);
            if (!ok)
                return fail("Advanced." + key + " isn't a number");
            put(k->second.rid, k->second.off, k->second.fmt, v, "Advanced." + key);
        }
    }
    for (auto& [rid, body] : bodies) {
        if (loSame)
            lo.Find(rid)->SetBlock(0, body);
        hi.Find(rid)->SetBlock(0, std::move(body));
    }
    return true;
}

bool ExportStatsIni(u32 vid, const Bundle& hi, const Bytes& entry, std::string& text, std::string* err)
{
    StatsCar car;
    std::string why;
    if (!car.Init(hi, vid, &why)) {
        if (err)
            *err = why;
        return false;
    }
    const u64 handling = car.handling;
    std::vector<std::string> lines = {
        Fmt("; Stats for car %u. Change the numbers, save, and launch the game again. Anything after a ';' is just a note.", vid),
        "; If you delete a line, it goes back to what the car came with.",
        "",
        "[Menu]",
        "; only what the menus show, this doesn't change how the car drives",
    };
    for (const auto& m : kMenu)
        lines.push_back(Fmt("%s = %s    ; %s", m.key, Show(Read(entry, 4 * m.word, m.fmt), m.fmt).c_str(), m.desc));
    std::set<std::pair<u64, u32>> skip;
    std::string section;
    for (const auto& n : kNamed) {
        u64 rid;
        u32 at;
        if (!car.Locate(n.cls, n.nth, &rid, &at)) {
            if (err)
                *err = Fmt("no %s in this car", n.cls);
            return false;
        }
        if (section != n.section) {
            lines.push_back("");
            lines.push_back(Fmt("[%s]", n.section));
            section = n.section;
        }
        lines.push_back(Fmt("%s = %s    ; %s", n.key, Show(RdF32(hi.Find(rid)->Block(0), at + n.off), Fmt_::F).c_str(), n.desc));
        skip.insert({rid, at + n.off});
    }
    // torque curve points get worked out from the engine numbers, so leave them out of Advanced
    for (const auto& in : car.instances[handling])
        if (in.info->name == "Genesys.Gen.Point2DWithTangents") {
            skip.insert({handling, in.offset + 0x0C});
            skip.insert({handling, in.offset + 0x10});
        }
    const Bytes& body = hi.Find(handling)->Block(0);
    int gbn = 0;
    for (const auto& in : car.instances[handling]) {
        if (in.info->name != "Genesys.Gen.Gearbox")
            continue;
        const u32 gb = in.offset, rev = gb + 0x0C;
        const u32 first = RdU32(body, gb + 0x4C);
        const u16 count = RdU16(body, gb + 0x50);
        const bool flag = body[gb + 0x52] != 0;
        const int forward = count > 0 ? count - 1 : 0;
        const double up = forward ? RdF32(body, first + 0x1C + 0x14) : 0.0;
        lines.push_back("");
        lines.push_back(Fmt("[Gearbox%d]", ++gbn));
        lines.push_back(Fmt("; %d forward gears, shifts up at %.0f rpm%s. The number of gears cannot change here.", forward, up,
                            flag ? "; most likely the one you drive" : ""));
        lines.push_back("FinalDrive = " + Show(RdF32(body, gb + 0x38), Fmt_::F));
        skip.insert({handling, gb + 0x38});
        lines.push_back("Reverse = " + Show(RdF32(body, rev + 0x10), Fmt_::F) + "    ; reverse gear ratio (negative)");
        skip.insert({handling, rev + 0x10});
        for (int g = 1; g <= forward; ++g) {
            const u32 at = first + 0x1C * g;
            lines.push_back(Fmt("Gear%d = %s, %s, %s, %s    ; ratio, upshift rpm, downshift rpm, 4th value (unknown, grows per gear)",
                                g, Show(RdF32(body, at + 0x10), Fmt_::F).c_str(), Show(RdF32(body, at + 0x14), Fmt_::F).c_str(),
                                Show(RdF32(body, at + 0x0C), Fmt_::F).c_str(), Show(RdF32(body, at + 0x18), Fmt_::F).c_str()));
            for (u32 i = 0; i < 4; ++i)
                skip.insert({handling, at + 0x0C + 4 * i});
        }
    }
    lines.push_back("");
    lines.push_back("[Advanced]");
    lines.push_back("; every other number in the car's handling data, as <class>#<n>+<field offset>.");
    lines.push_back("; Names are Criterion's class names; the fields themselves are unnamed in the game files.");
    for (const auto& [key, t] : car.Advanced()) {
        if (skip.count({t.rid, t.off}))
            continue;
        lines.push_back(Fmt("%s = %s    ; %s", key.c_str(), Show(Read(hi.Find(t.rid)->Block(0), t.off, t.fmt), t.fmt).c_str(),
                            t.typeName.c_str()));
    }
    text.clear();
    for (const auto& l : lines)
        text += l + "\r\n";
    return true;
}
