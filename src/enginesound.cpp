#include "enginesound.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

#include "audio.hpp"
#include "genesys.hpp"

namespace {

constexpr double kPi = 3.14159265358979;

// A sweep is a sound that goes through the rev range, cut into engine cycles (two revolutions each).
struct Sweep {
    Samples x;
    int rate = kRate;
    std::vector<int> cut;       // cycle n is x[cut[n]] .. x[cut[n + 1]]
    std::vector<double> rpm;    // of each cycle
};

// the cycles sorted by rpm and joined with short fades. Either all of them, or about `seconds` worth picked evenly
Sweep Arrange(const Sweep& in, bool rising, double seconds)
{
    std::vector<int> order(in.rpm.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rising ? in.rpm[a] < in.rpm[b] : in.rpm[a] > in.rpm[b]; });
    const double total = static_cast<double>(in.cut.back() - in.cut.front()) / in.rate;
    if (seconds > 0 && seconds < total) {
        const size_t want = std::clamp<size_t>(static_cast<size_t>(order.size() * seconds / total), 2, order.size());
        std::vector<int> some;
        for (size_t i = 0; i < want; ++i)
            some.push_back(order[i * (order.size() - 1) / (want - 1)]);
        order = some;
    }
    Sweep out;
    out.rate = in.rate;
    out.x.assign(1, 0.0f);
    for (size_t i = 0; i < order.size(); ++i) {
        const int a = in.cut[order[i]], n = in.cut[order[i] + 1] - a;
        out.cut.push_back(static_cast<int>(out.x.size()));
        out.rpm.push_back(in.rpm[order[i]]);
        const int fade = i && order[i] != order[i - 1] + 1 ? std::min(64, n / 4) : 0;
        const int before = i ? in.cut[order[i - 1] + 1] : 0;   // what came after the last cycle in the recording
        for (int k = 0; k < n; ++k) {
            float s = in.x[a + k];
            if (k < fade && before + k < static_cast<int>(in.x.size())) {
                const float w = (k + 0.5f) / fade;
                s = s * w + in.x[before + k] * (1 - w);
            }
            out.x.push_back(s);
        }
    }
    out.cut.push_back(static_cast<int>(out.x.size()));
    return out;
}

Sweep ParseGinsu(const u8* d, size_t size)
{
    auto i32 = [&](size_t at) {
        if (at + 4 > size)
            Bad("is cut short");
        int v;
        std::memcpy(&v, d + at, 4);
        return v;
    };
    auto f32 = [&](size_t at) {
        const int v = i32(at);
        float f;
        std::memcpy(&f, &v, 4);
        return static_cast<double>(f);
    };
    if (size < 0x24 || std::memcmp(d, "Gnsu", 4) || (d[4] != '2' && d[4] != '3'))
        Bad("isn't a kind of GIN file this can read (Gnsu20 or Gnsu30)");
    const bool v3 = d[4] == '3';   // Most Wanted (2012) has one more word, where 1 = plain 16-bit samples
    const double lo = f32(8), hi = f32(12);
    const int n = i32(16), cycles = i32(20), count = i32(24);
    Sweep s;
    s.rate = i32(28);
    if (!(lo > 0 && hi > lo && hi < 30000) || n < 1 || n > 4096 || cycles < 2 || cycles > 100000 || count < 1000 ||
        count > 20000000 || s.rate < 8000 || s.rate > 96000)
        Bad("has a broken GIN header");
    const size_t table = v3 ? 0x24 : 0x20, cuts = table + 4 * (n + 1), audio = cuts + 4 * (cycles + 1);
    if (audio > size)
        Bad("is cut short");
    if (v3 && i32(0x20) == 1) {
        if ((size - audio) / 2 < static_cast<size_t>(count))
            Bad("is cut short");
        s.x.resize(count);
        for (int i = 0; i < count; ++i) {
            int16_t v;
            std::memcpy(&v, d + audio + 2 * i, 2);
            s.x[i] = v / 32768.0f;
        }
    } else {
        s.x = XasDecode(d + audio, size - audio, count);
    }
    std::vector<int> pos;
    for (int i = 0; i <= n; ++i)
        pos.push_back(i32(table + 4 * i));
    for (int i = 0; i <= cycles; ++i) {
        const int c = std::clamp(i32(cuts + 4 * i), 0, count);
        if (s.cut.empty() || c > s.cut.back())
            s.cut.push_back(c);
    }
    if (s.cut.size() < 3)
        Bad("has no engine cycles in it");
    const bool rising = pos.back() > pos.front();
    for (size_t i = 0; i + 1 < s.cut.size(); ++i) {   // the rpm where the table gets to this cycle
        const double at = 0.5 * (s.cut[i] + s.cut[i + 1]);
        int k = 0;
        while (k + 1 < n && (rising ? pos[k + 1] < at : pos[k + 1] > at))
            ++k;
        const double span = pos[k + 1] - pos[k], t = span ? std::clamp((at - pos[k]) / span, 0.0, 1.0) : 0.5;
        s.rpm.push_back(lo + (hi - lo) * (k + t) / n);
    }
    return s;
}

// {gain, 0, "Gnsu30", rpm range, ...}, see ParseGinsu. The range is written in the car's sound scale (toScale).
Bytes MakeGinsu(const Sweep& s, float gain, const std::function<double(double)>& toScale)
{
    constexpr int kSteps = 50;
    const bool rising = s.rpm.back() > s.rpm.front();
    const size_t n = s.rpm.size();
    std::vector<double> at(n), rpm = s.rpm;
    for (size_t i = 0; i < n; ++i)
        at[i] = 0.5 * (s.cut[i] + s.cut[i + 1]);
    if (!rising) {
        std::reverse(at.begin(), at.end());
        std::reverse(rpm.begin(), rpm.end());
    }
    for (size_t i = 1; i < n; ++i)
        rpm[i] = std::max(rpm[i], rpm[i - 1] + 1e-3);
    Bytes out(8 + 0x24 + 4 * (kSteps + 1 + n + 1));
    WrF32(out, 0, gain);
    std::memcpy(&out[8], "Gnsu30", 6);
    WrF32(out, 0x10, static_cast<float>(toScale(rpm.front())));
    WrF32(out, 0x14, static_cast<float>(toScale(rpm.back())));
    WrU32(out, 0x18, kSteps);
    WrU32(out, 0x1C, static_cast<u32>(n));
    WrU32(out, 0x20, static_cast<u32>(s.x.size()));
    WrU32(out, 0x24, s.rate);
    size_t k = 0;
    for (int i = 0; i <= kSteps; ++i) {
        const double want = rpm.front() + (rpm.back() - rpm.front()) * i / kSteps;
        while (k + 2 < n && rpm[k + 1] < want)
            ++k;
        const double t = std::clamp((want - rpm[k]) / (rpm[k + 1] - rpm[k]), 0.0, 1.0);
        WrU32(out, 0x2C + 4 * i, static_cast<u32>(at[k] + (at[k + 1] - at[k]) * t));
    }
    for (size_t i = 0; i <= n; ++i)
        WrU32(out, 0x2C + 4 * (kSteps + 1 + i), s.cut[i]);
    const Bytes audio = XasEncode(s.x);
    out.insert(out.end(), audio.begin(), audio.end());
    out.resize((out.size() + 15) & ~size_t(15));
    return out;
}

// Moves each cut (within 10 % of a cycle) to where the sound matches what came after the last cut the best, so every
// cycle loops cleanly. The other firing pulses of a V8 are a quarter cycle away, so they can't win.
void RefineCuts(const Samples& x, std::vector<int>& cut)
{
    for (size_t k = 1; k + 1 < cut.size(); ++k) {
        const int prev = cut[k - 1], len = cut[k] - prev, reach = len / 10, w = std::min(256, len / 2);
        if (len < 32 || cut[k] + reach + w >= static_cast<int>(x.size()))
            continue;
        double best = -1e9;
        int where = cut[k];
        for (int c = cut[k] - reach; c <= cut[k] + reach; ++c) {
            double ab = 0, aa = 0, bb = 0;
            for (int i = 0; i < w; ++i) {
                ab += static_cast<double>(x[prev + i]) * x[c + i];
                aa += static_cast<double>(x[prev + i]) * x[prev + i];
                bb += static_cast<double>(x[c + i]) * x[c + i];
            }
            const double off = static_cast<double>(c - cut[k]) / reach, score = ab / (std::sqrt(aa * bb) + 1e-9) - 0.3 * off * off;
            if (score > best) {
                best = score;
                where = c;
            }
        }
        cut[k] = where;   // still look for the next one around where it was, so the moves don't add up
    }
}

// cuts cycles using the engine phase (in cycles) and rpm at every sample
Sweep CutSweep(Samples x, const std::vector<double>& phase, const std::vector<double>& rpm)
{
    Sweep s;
    s.x = std::move(x);
    s.cut.push_back(1);
    double next = std::floor(phase[1]) + 1;
    for (size_t i = 2; i < s.x.size(); ++i)
        if (phase[i] >= next) {
            if (next - phase[1] > 0.5 || s.cut.size() > 1)
                s.cut.push_back(static_cast<int>(i));
            next += 1;
        }
    if (s.cut.size() < 4)
        Bad("is too short for the revs in its name");
    RefineCuts(s.x, s.cut);
    s.x.resize(s.cut.back());   // whole cycles only
    for (size_t i = 0; i + 1 < s.cut.size(); ++i)
        s.rpm.push_back(rpm[(s.cut[i] + s.cut[i + 1]) / 2]);
    return s;
}

// A recording that goes from one rpm to another. It works out the revs in between from how the sound repeats, using
// the best path that starts and ends where the file name says.
Sweep FollowSweep(Samples x, double from, double to)
{
    const float peak = std::fabs(*std::max_element(x.begin(), x.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); }));
    size_t a = 0, b = x.size();   // cut off the silence around it
    while (a < b && std::fabs(x[a]) < peak * 0.01f)
        ++a;
    while (b > a && std::fabs(x[b - 1]) < peak * 0.01f)
        --b;
    x = Samples(x.begin() + a, x.begin() + b);
    constexpr int kLow = 12000, kHop = 120, kGrid = 161, kJump = 4;   // 10 ms steps
    const Samples y = Resample(x, kRate, kLow);
    const int frames = static_cast<int>(y.size()) / kHop;
    if (frames < 100)
        Bad("is too short, it has to be at least a second long");
    const double lo = std::min(from, to) * 0.93, hi = std::max(from, to) * 1.07;
    std::vector<double> grid(kGrid);
    for (int j = 0; j < kGrid; ++j)
        grid[j] = lo * std::pow(hi / lo, j / (kGrid - 1.0));
    auto cell = [&](double r) { return static_cast<int>(std::lround(std::log(r / lo) / std::log(hi / lo) * (kGrid - 1))); };
    const int dir = to > from ? 1 : -1, first = cell(from), last = cell(to);
    std::vector<float> score(kGrid, -1e9f), now(kGrid), match(static_cast<size_t>(frames) * kGrid);
    std::vector<signed char> back(static_cast<size_t>(frames) * kGrid);
    for (int j = first - 2; j <= first + 2; ++j)
        score[j] = 0;
    for (int t = 0; t < frames; ++t) {
        for (int j = 0; j < kGrid; ++j) {
            const double lag = 120.0 / grid[j] * kLow;   // one cycle
            const int l = static_cast<int>(lag), w = std::max(240, l);
            const float f = static_cast<float>(lag - l);
            int p = t * kHop + kHop / 2 - (w + l) / 2;
            p = std::clamp(p, 0, std::max(0, static_cast<int>(y.size()) - w - l - 2));
            double ab = 0, aa = 0, bb = 0;
            for (int i = 0; i < w && p + i + l + 1 < static_cast<int>(y.size()); i += 2) {
                const double u = y[p + i], v = y[p + i + l] * (1 - f) + y[p + i + l + 1] * f;
                ab += u * v;
                aa += u * u;
                bb += v * v;
            }
            const float m = static_cast<float>(ab / (std::sqrt(aa * bb) + 1e-9));
            match[static_cast<size_t>(t) * kGrid + j] = m;
            float best = -1e9f;
            int step = 0;
            for (int k = 0; k <= kJump; ++k) {
                const int q = j - dir * k;
                if (q >= 0 && q < kGrid && score[q] - 0.02f * k > best) {
                    best = score[q] - 0.02f * k;
                    step = k;
                }
            }
            now[j] = best + m;
            back[static_cast<size_t>(t) * kGrid + j] = static_cast<signed char>(step);
        }
        score.swap(now);
    }
    int j = last;
    for (int k = last - 2; k <= last + 2; ++k)
        if (score[k] > score[j])
            j = k;
    if (score[j] < -1e8f)
        Bad("changes revs too fast to follow");
    std::vector<double> path(frames);
    double sum = 0;
    for (int t = frames - 1; t >= 0; --t) {
        path[t] = std::log(grid[j]);
        sum += match[static_cast<size_t>(t) * kGrid + j];
        j -= dir * back[static_cast<size_t>(t) * kGrid + j];
    }
    if (sum / frames < 0.3)
        Bad(Fmt("doesn't sound like it goes from %.0f to %.0f rpm (match %.2f), so check the revs in its name", from, to, sum / frames));
    std::vector<double> smooth(frames), phase(x.size()), rpm(x.size());
    for (int t = 0; t < frames; ++t) {
        double s = 0;
        int n = 0;
        for (int k = std::max(0, t - 8); k <= std::min(frames - 1, t + 8); ++k, ++n)
            s += path[k];
        smooth[t] = s / n;
    }
    double ph = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double at = std::clamp(static_cast<double>(i) / kRate * kLow / kHop - 0.5, 0.0, frames - 1.0);
        const int t = std::min(static_cast<int>(at), frames - 2);
        rpm[i] = std::exp(smooth[t] + (smooth[t + 1] - smooth[t]) * (at - t));
        phase[i] = ph;
        ph += rpm[i] / 120 / kRate;
    }
    return CutSweep(std::move(x), phase, rpm);
}

// Loops recorded at steady revs and played together. Each one is sped up or slowed down to the revs you want, kept on
// the same engine phase, and faded into the next.
struct Loop {
    double rpm;
    Samples x;
};

// Samples per engine cycle. Starts from what the file name says and corrects it (within 3 %) to where the loop
// repeats best, so a name that's slightly off doesn't throw off the cuts.
double CycleLength(const Loop& l)
{
    const double named = 120.0 * kRate / l.rpm;
    const int n = static_cast<int>(l.x.size()), reach = static_cast<int>(named * 0.03);
    double best = 0.3, length = named;
    for (int lag = static_cast<int>(named) - reach; lag <= static_cast<int>(named) + reach + 1; ++lag) {
        double ab = 0, aa = 0;
        for (int i = 0; i < n; i += 2) {
            ab += static_cast<double>(l.x[i]) * l.x[(i + lag) % n];
            aa += static_cast<double>(l.x[i]) * l.x[i];
        }
        const double off = (lag - named) / (reach + 1), score = ab / (aa + 1e-9) - 0.05 * off * off;
        if (score > best) {
            best = score;
            length = lag;
        }
    }
    return length;
}

Samples PlayLoops(const std::vector<Loop>& loops, const std::vector<double>& rpm, std::vector<double>& phase)
{
    Samples out(rpm.size());
    std::vector<double> cycle;   // samples per engine cycle
    for (const Loop& l : loops)
        cycle.push_back(CycleLength(l));
    auto sample = [&](size_t n, double ph) {
        const Samples& x = loops[n].x;
        const double at = std::fmod(ph * cycle[n], static_cast<double>(x.size()));
        const size_t i = std::min(static_cast<size_t>(at), x.size() - 1);
        const double f = at - i;
        return x[i] * (1 - f) + x[(i + 1) % x.size()] * f;
    };
    phase.resize(rpm.size());
    double ph = 0;
    for (size_t i = 0; i < rpm.size(); ++i) {
        size_t n = 0;
        while (n + 1 < loops.size() && loops[n + 1].rpm <= rpm[i])
            ++n;
        double v = sample(n, ph);
        if (n + 1 < loops.size() && rpm[i] > loops[n].rpm) {
            const double t = std::log(rpm[i] / loops[n].rpm) / std::log(loops[n + 1].rpm / loops[n].rpm);
            v = v * std::cos(t * kPi / 2) + sample(n + 1, ph) * std::sin(t * kPi / 2);
        }
        out[i] = static_cast<float>(v);
        phase[i] = ph;
        ph += rpm[i] / 120 / kRate;
    }
    return out;
}

Sweep SweepLoops(const std::vector<Loop>& loops, double from, double to)
{
    std::vector<double> rpm(11 * kRate), phase;
    for (size_t i = 0; i < rpm.size(); ++i)
        rpm[i] = from + (to - from) * i / (rpm.size() - 1);
    Samples x = PlayLoops(loops, rpm, phase);
    return CutSweep(std::move(x), phase, rpm);
}

// makes an idle from the slowest cycles in a sweep, shuffled so you don't hear a pattern
Samples IdleFromSweep(const Sweep& s)
{
    const Sweep up = Arrange(s, true, 0);
    const size_t pick = std::min<size_t>(10, up.rpm.size());
    Samples out;
    u32 seed = 1;
    size_t last = 0;
    const size_t want = static_cast<size_t>(2.4 * up.rate), fade = 64;
    while (out.size() < want) {
        seed = seed * 1103515245 + 12345;
        size_t c = (seed >> 16) % pick;
        if (c == last)
            c = (c + 1) % pick;
        last = c;
        // each cycle includes `fade` samples of what comes after it, so the next one has something to blend into
        const size_t a = up.cut[c], end = std::min<size_t>(up.x.size(), up.cut[c + 1] + fade);
        const size_t blend = out.empty() ? 0 : fade, join = out.size() - blend;
        for (size_t k = 0; k < blend; ++k) {
            const float w = (k + 0.5f) / fade;
            out[join + k] = out[join + k] * (1 - w) + up.x[a + k] * w;
        }
        out.insert(out.end(), up.x.begin() + a + blend, up.x.begin() + end);
    }
    return Resample(Seamless(out, fade), up.rate, kRate);
}

// file names
enum Role { kFull, kPart, kOff, kIdle, kRoles };
const char* kRoleNames[kRoles] = {"full", "part", "off", "idle"};
const char* kFamilies[2] = {"engine", "exhaust"};

struct Name {
    int family = -1;           // 0 engine, 1 exhaust, -1 both
    int role = -1;
    double from = 0, to = 0;   // rpm. If `to` is 0, it's a loop at `from`
    bool gin = false;
};

bool ParseName(const fs::path& p, Name& n)
{
    const std::string ext = Lower(p.extension().u8string());
    n.gin = ext == ".gin";
    if (!n.gin && ext != ".wav")
        return false;
    std::string s = Lower(p.stem().u8string());
    for (int f = 0; f < 2; ++f)
        if (s.rfind(std::string(kFamilies[f]) + "_", 0) == 0) {
            n.family = f;
            s = s.substr(std::strlen(kFamilies[f]) + 1);
        }
    for (int r = 0; r < kRoles; ++r) {
        const size_t len = std::strlen(kRoleNames[r]);
        if (s.compare(0, len, kRoleNames[r]) == 0 && (s.size() == len || s[len] == '_')) {
            n.role = r;
            s = s.substr(std::min(s.size(), len + 1));
            break;
        }
    }
    if (n.role < 0)
        return false;
    if (s.empty())
        return true;
    unsigned a = 0, b = 0;
    int used = 0;
    if (std::sscanf(s.c_str(), "%u-%u%n", &a, &b, &used) == 2 && used == static_cast<int>(s.size()))
        n.to = b;
    else if (!(std::sscanf(s.c_str(), "%u%n", &a, &used) == 1 && used == static_cast<int>(s.size())))
        return false;
    n.from = a;
    return true;
}

// which resource is which in the original car's sounds
// The mixer channel a sweep plays on tells you what it's for. It's the same in all 92 stock cars that have sweeps.
struct Channel { u32 id; int family, role; bool others; };
constexpr Channel kChannels[] = {
    {0x7343A, 0, kFull, false}, {0x7345A, 0, kPart, false}, {0x7343E, 0, kOff, false}, {0xF4E04, 0, kFull, true},
    {0x73467, 1, kFull, false}, {0x73469, 1, kPart, false}, {0x73468, 1, kOff, false}, {0xF50DB, 1, kFull, true},
};

struct Slots {
    u64 sweep[2][3] = {}, others[2] = {}, idle[2] = {};
    std::vector<u64> extra;                       // extra recordings in the same place, which we make silent
    double low = 1e9, high = 0;                   // the car's sound scale: what idle and the limiter get played as
    double othersLow = 1e9, othersHigh = 0;
};

bool FindSlots(const Bundle& hi, Slots& s)
{
    GenSchemas schemas(hi);
    int found = 0;
    for (const Resource& r : hi.res) {
        if (r.type != 0x15)
            continue;
        const auto inst = GenInstances(r, schemas);
        const Bytes& body = r.Block(0);
        std::unordered_map<u32, u64> import;
        for (const Import& i : r.Imports())
            import[i.patch & 0x7FFFFFFF] = i.id;
        int family = -1;
        bool others = false;
        for (const auto& in : inst) {
            if (in.info->name != "Genesys.Gen.GinsuSequenceItem" || in.offset + 0x5C > body.size())
                continue;
            const u32 channel = static_cast<u32>(import[in.offset + 0x54]);
            for (const Channel& c : kChannels)
                if (c.id == channel) {
                    family = c.family;
                    others = c.others;
                    (c.others ? s.others[family] : s.sweep[family][c.role]) = import[in.offset + 0x4C];
                    ++found;
                    double& lo = others ? s.othersLow : s.low;
                    double& up = others ? s.othersHigh : s.high;
                    up = std::max<double>(up, RdF32(body, in.offset + 0x18));
                    lo = std::min<double>(lo, RdF32(body, in.offset + 0x1C));
                }
        }
        if (family < 0 || others)
            continue;
        // the looped recordings in this family. The lowest one is the idle
        std::vector<std::pair<float, u64>> waves;
        for (const auto& in : inst)
            if (in.info->name == "Genesys.Gen.WaveSequenceItem" && in.offset + 0xD8 <= body.size()) {
                const u64 id = import[RdU32(body, in.offset + 0xD4)];
                const Resource* w = id ? hi.Find(id) : nullptr;
                if (w && w->type == 0x81)
                    waves.push_back({RdF32(body, in.offset + 0x1C), id});
            }
        std::sort(waves.begin(), waves.end());
        for (size_t i = 0; i < waves.size(); ++i)
            if (i == 0)
                s.idle[family] = waves[i].second;
            else
                s.extra.push_back(waves[i].second);
    }
    return found >= 8 && s.idle[0] && s.idle[1] && s.high > s.low && s.othersHigh > s.othersLow;
}

struct Family {
    Sweep sweep[3];
    bool has[3] = {};
    std::vector<Loop> loops[3];
    Samples idle;
};

void Load(const EngineSoundSpec& spec, Family (&fam)[2], bool (&own)[2], std::vector<std::string>& notes)
{
    std::vector<Loop> loops[2][3];
    for (const fs::path& p : spec.files) {
        const std::string file = p.filename().u8string();
        Name n;
        if (!ParseName(p, n))
            continue;
        try {
            Sweep sweep;
            Samples idle;
            Loop loop{};
            const bool isLoop = !n.gin && n.role != kIdle && n.to == 0;
            if (n.role == kIdle) {
                if (n.gin)
                    Bad("has to be a WAV loop");
                idle = LoadWav(p);
            } else if (n.gin) {
                Bytes b;
                if (!ReadWholeFile(p, b))
                    Bad("can't be read");
                sweep = ParseGinsu(b.data(), b.size());
            } else {
                if (n.from < 300 || n.from > 20000 || (n.to && (n.to < 300 || n.to > 20000)))
                    Bad(Fmt("needs the revs in its name, like %s_1000-7000.wav for a pull or %s_2500.wav for a loop",
                            kRoleNames[n.role], kRoleNames[n.role]));
                if (isLoop)
                    loop = {n.from, LoadWav(p)};
                else if (std::max(n.from, n.to) < 1.3 * std::min(n.from, n.to))
                    Bad("doesn't cover enough revs for a pull");
                else
                    sweep = FollowSweep(LoadWav(p), n.from, n.to);
            }
            for (int f = 0; f < 2; ++f) {
                if (n.family >= 0 && n.family != f)
                    continue;
                own[f] = true;
                if (n.role == kIdle)
                    fam[f].idle = idle;
                else if (isLoop)
                    loops[f][n.role].push_back(loop);
                else {
                    fam[f].sweep[n.role] = sweep;
                    fam[f].has[n.role] = true;
                }
            }
            if (!isLoop && n.role != kIdle)
                notes.push_back(Fmt("%s: %d engine cycles, %.0f-%.0f rpm", file.c_str(), static_cast<int>(sweep.rpm.size()),
                                    *std::min_element(sweep.rpm.begin(), sweep.rpm.end()),
                                    *std::max_element(sweep.rpm.begin(), sweep.rpm.end())));
        } catch (const std::exception& e) {
            Bad(file + " " + e.what());
        }
    }
    for (int f = 0; f < 2; ++f)
        for (int r = 0; r < 3; ++r) {
            auto& l = loops[f][r];
            if (l.empty() || fam[f].has[r])
                continue;
            std::sort(l.begin(), l.end(), [](const Loop& a, const Loop& b) { return a.rpm < b.rpm; });
            for (size_t i = 1; i < l.size(); ++i)
                if (l[i].rpm == l[i - 1].rpm)
                    Bad(Fmt("two %s loops at %.0f rpm", kRoleNames[r], l[i].rpm));
            const bool down = r == kOff;
            fam[f].sweep[r] = SweepLoops(l, down ? spec.limiterRpm : spec.idleRpm, down ? spec.idleRpm : spec.limiterRpm);
            fam[f].has[r] = true;
            notes.push_back(Fmt("%s %s: made from %d loop(s)", kFamilies[f], kRoleNames[r], static_cast<int>(l.size())));
            fam[f].loops[r] = l;
        }
}

}  // namespace

bool IsEngineSoundFile(const fs::path& p)
{
    Name n;
    return ParseName(p, n);
}

bool ApplyEngineSound(const EngineSoundSpec& spec, Bundle& hi, Bundle& lo, std::vector<std::string>& notes, std::string* err)
{
    try {
        Slots slots;
        if (!FindSlots(hi, slots))
            Bad("the original car has no engine sweeps to replace");
        if (!(spec.idleRpm >= 300 && spec.limiterRpm > spec.idleRpm + 500))
            Bad("the car's idle and limiter revs make no sense");
        Family fam[2];
        bool own[2] = {};
        Load(spec, fam, own, notes);
        for (int f = 0; f < 2; ++f)
            if (!own[f] && own[1 - f]) {
                fam[f] = fam[1 - f];
                notes.push_back(Fmt("no %s files, so the %s's get used for both", kFamilies[f], kFamilies[1 - f]));
            }

        std::map<u64, Bytes> made;
        const double gainDb = std::pow(10.0, spec.volume / 20);
        for (int f = 0; f < 2; ++f) {
            Family& a = fam[f];
            if (!a.has[kFull])
                Bad(Fmt("there's no full throttle sound for the %s (full_....wav or full.gin)", kFamilies[f]));
            if (!a.has[kPart])
                a.sweep[kPart] = a.sweep[kFull];
            if (!a.has[kOff])
                a.sweep[kOff] = a.sweep[kFull];
            for (int r = 0; r < 3; ++r) {   // same direction as the stock ones: off throttle goes down, the others go up
                const auto& rpm = a.sweep[r].rpm;
                if ((rpm.back() > rpm.front()) == (r == kOff))
                    a.sweep[r] = Arrange(a.sweep[r], r != kOff, 0);
            }
            // Compares the sound's revs to the car's. If it starts above the idle or ends below the limiter, it gets
            // stretched to reach them.
            const double bottom = a.sweep[kFull].rpm.front(), top = a.sweep[kFull].rpm.back();
            const double base = std::max<double>(bottom, spec.idleRpm), limit = std::min<double>(top, spec.limiterRpm);
            if (limit <= base + 500)
                Bad(Fmt("the %s sound's %.0f-%.0f rpm don't fit the car's %.0f-%.0f", kFamilies[f], bottom, top,
                        spec.idleRpm, spec.limiterRpm));
            if (own[f] && (top < spec.limiterRpm * 0.97 || bottom > spec.idleRpm * 1.5))
                notes.push_back(Fmt("the %s's %.0f-%.0f rpm got stretched to the car's %.0f-%.0f", kFamilies[f], bottom, top,
                                    spec.idleRpm, spec.limiterRpm));
            auto put = [&](u64 id, Sweep s, double low, double high) {
                const Resource* old = hi.Find(id);
                if (!old || old->type != 0x80)
                    Bad("one of the original car's sweeps is missing");
                const Bytes& stock = old->Block(0);
                if (stock.size() < 0x40)
                    Bad("one of the original car's sweeps is broken");
                SetLevel(s.x, Rms(ParseGinsu(stock.data() + 8, stock.size() - 8).x) * gainDb);
                made[id] = MakeGinsu(s, RdF32(stock, 0), [&](double rpm) {
                    return std::max(50.0 + rpm / 1000, low + (rpm - base) * (high - low) / (limit - base));
                });
            };
            for (int r = 0; r < 3; ++r)
                put(slots.sweep[f][r], a.sweep[r], slots.low, slots.high);
            put(slots.others[f], Arrange(a.sweep[kFull], true, 3.0), slots.othersLow, slots.othersHigh);

            Samples idle = a.idle;
            if (idle.empty()) {
                const int r = !a.loops[kOff].empty() ? kOff : kFull;
                if (!a.loops[r].empty()) {
                    std::vector<double> phase;
                    idle = Seamless(PlayLoops(a.loops[r], std::vector<double>(static_cast<size_t>(2.5 * kRate), spec.idleRpm), phase), kRate / 12);
                } else {
                    idle = IdleFromSweep(a.sweep[a.has[kOff] ? kOff : kFull]);
                }
                if (own[f])
                    notes.push_back(Fmt("no idle file for the %s, so it's made from the lowest revs", kFamilies[f]));
            } else if (idle.size() > 6 * kRate) {
                idle.resize(6 * kRate);
                idle = Seamless(idle, kRate / 12);
                notes.push_back("the idle file is long, so only the first 6 seconds get looped");
            }
            // the usual levels for a stock idle (median of the stock cars)
            SetLevel(idle, (f == 0 ? 0.375 : 0.305) * gainDb);
            made[slots.idle[f]] = MakeWave(idle, true);
        }
        for (u64 id : slots.extra)
            made[id] = MakeWave(Samples(kRate / 2), true);
        for (Bundle* b : {&hi, &lo})
            for (auto& [id, data] : made)
                if (Resource* r = b->Find(id))
                    r->SetBlock(0, data);
        return true;
    } catch (const std::exception& e) {
        if (err)
            *err = e.what();
        return false;
    }
}
