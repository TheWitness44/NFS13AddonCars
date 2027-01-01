#include "audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace {

constexpr double kPi = 3.14159265358979;

// EA-XAS v0, the sweeps' codec: 32 samples in 19 bytes: a u32 {bits 0-3 filter, 4-15 the first sample's top 12
// bits, 16-19 shift, 20-31 the second's}, then 30 4-bit steps, high half first
constexpr int kFrame = 32, kFrameBytes = 19;
constexpr double kFilter[4][2] = {{0, 0}, {0.9375, 0}, {1.796875, -0.8125}, {1.53125, -0.859375}};

// stretches the loop slightly so it's a whole number of frames, otherwise you'd hear a gap when it repeats
Samples WholeFrames(const Samples& loop, size_t frame)
{
    const size_t n = loop.size(), want = std::max<size_t>(1, (n + frame / 2) / frame) * frame;
    if (n == want)
        return loop;
    Samples out(want);
    for (size_t i = 0; i < want; ++i) {
        const double at = static_cast<double>(i) * n / want;
        double sum = 0, weight = 0;
        for (int k = static_cast<int>(at) - 15; k <= static_cast<int>(at) + 16; ++k) {
            const double t = k - at, a = kPi * t;
            const double w = (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a) * (0.5 + 0.5 * std::cos(kPi * t / 16));
            weight += w;
            sum += w * loop[static_cast<size_t>(k + static_cast<int>(n)) % n];
        }
        out[i] = static_cast<float>(sum / weight);
    }
    return out;
}

}  // namespace

void Bad(const std::string& why) { throw std::runtime_error(why); }

Samples XasDecode(const u8* d, size_t size, size_t count)
{
    Samples out(count);
    for (size_t f = 0; f * kFrame < count; ++f) {
        if ((f + 1) * kFrameBytes > size)
            Bad("the sound data is cut short");
        const u8* p = d + f * kFrameBytes;
        const double* c = kFilter[p[0] & 3];
        const int shift = p[2] & 0xF;
        double h2 = static_cast<int16_t>((p[0] & 0xF0) | p[1] << 8), h1 = static_cast<int16_t>((p[2] & 0xF0) | p[3] << 8);
        for (int i = 0; i < kFrame; ++i) {
            double s = i == 0 ? h2 : h1;
            if (i >= 2) {
                const int b = p[4 + (i - 2) / 2], n = i & 1 ? b & 0xF : b >> 4;
                s = std::clamp((((n ^ 8) - 8) * 4096 >> shift) + h1 * c[0] + h2 * c[1], -32768.0, 32767.0);
                h2 = h1;
                h1 = s;
            }
            if (f * kFrame + i < count)
                out[f * kFrame + i] = static_cast<float>(s / 32768.0);
        }
    }
    return out;
}

// picks the filter and shift with the least squared error for each frame
Bytes XasEncode(const Samples& x)
{
    const size_t frames = (x.size() + kFrame - 1) / kFrame;
    Bytes out(frames * kFrameBytes);
    for (size_t f = 0; f < frames; ++f) {
        double v[kFrame];
        for (int i = 0; i < kFrame; ++i)
            v[i] = f * kFrame + i < x.size() ? std::round(std::clamp(x[f * kFrame + i] * 32768.0, -32768.0, 32767.0)) : 0;
        const int s0 = static_cast<int>(v[0]) & ~0xF, s1 = static_cast<int>(v[1]) & ~0xF;
        double best = 1e300;
        int bestFilter = 0, bestShift = 0, steps[30] = {}, bestSteps[30] = {};
        for (int c = 0; c < 4; ++c)
            for (int sh = 0; sh <= 12; ++sh) {
                double h2 = s0, h1 = s1, e = 0;
                const double step = 1 << (12 - sh);
                for (int i = 0; i < 30 && e < best; ++i) {
                    const double pred = h1 * kFilter[c][0] + h2 * kFilter[c][1];
                    const int n = static_cast<int>(std::clamp(std::round((v[i + 2] - pred) / step), -8.0, 7.0));
                    const double s = std::clamp(n * step + pred, -32768.0, 32767.0);
                    e += (s - v[i + 2]) * (s - v[i + 2]);
                    steps[i] = n;
                    h2 = h1;
                    h1 = s;
                }
                if (e < best) {
                    best = e;
                    bestFilter = c;
                    bestShift = sh;
                    std::copy(steps, steps + 30, bestSteps);
                }
            }
        u8* p = &out[f * kFrameBytes];
        p[0] = static_cast<u8>(bestFilter | (s0 & 0xF0));
        p[1] = static_cast<u8>(s0 >> 8);
        p[2] = static_cast<u8>(bestShift | (s1 & 0xF0));
        p[3] = static_cast<u8>(s1 >> 8);
        for (int i = 0; i < 15; ++i)
            p[4 + i] = static_cast<u8>((bestSteps[2 * i] & 0xF) << 4 | (bestSteps[2 * i + 1] & 0xF));
    }
    return out;
}

// plain audio
Samples Resample(const Samples& x, double from, double to)
{
    if (from == to || x.empty())
        return x;
    const double cut = std::min(1.0, to / from), half = 16 / cut;
    Samples out(static_cast<size_t>(x.size() * to / from));
    for (size_t i = 0; i < out.size(); ++i) {
        const double at = i * from / to;
        double sum = 0, weight = 0;
        for (int k = static_cast<int>(std::ceil(at - half)); k <= at + half; ++k) {
            const double t = k - at, a = kPi * t * cut;
            const double w = (std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a) * (0.5 + 0.5 * std::cos(kPi * t / half));
            weight += w;
            if (k >= 0 && k < static_cast<int>(x.size()))
                sum += w * x[k];
        }
        out[i] = static_cast<float>(sum / weight);
    }
    return out;
}

Samples LoadWav(const fs::path& path)
{
    Bytes b;
    if (!ReadWholeFile(path, b))
        Bad("can't be read");
    if (b.size() < 44 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4))
        Bad("is not a WAV file");
    u32 format = 0, channels = 0, rate = 0, bits = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const u32 size = RdU32(b, at + 4);
        const size_t body = at + 8, end = std::min(b.size(), body + size);
        if (!std::memcmp(&b[at], "fmt ", 4) && end - body >= 16) {
            format = RdU16(b, body);
            channels = RdU16(b, body + 2);
            rate = RdU32(b, body + 4);
            bits = RdU16(b, body + 14);
            if (format == 0xFFFE && end - body >= 26)
                format = RdU16(b, body + 24);
        } else if (!std::memcmp(&b[at], "data", 4)) {
            const u32 bytes = bits / 8, frame = bytes * channels;
            const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32), flt = format == 3 && bits == 32;
            if (!frame || rate < 8000 || rate > 192000 || (!pcm && !flt))
                Bad("is a kind of WAV this can't read, so save it as 16-bit PCM");
            Samples x((end - body) / frame);
            for (size_t i = 0; i < x.size(); ++i) {
                double sum = 0;
                for (u32 c = 0; c < channels; ++c) {
                    const size_t p = body + i * frame + c * bytes;
                    if (flt)
                        sum += RdF32(b, p);
                    else if (bits == 8)
                        sum += (b[p] - 128) / 128.0;
                    else {
                        u32 v = 0;
                        for (u32 k = 0; k < bytes; ++k)
                            v |= static_cast<u32>(b[p + k]) << (8 * (4 - bytes + k));
                        sum += static_cast<int32_t>(v) / 2147483648.0;
                    }
                }
                x[i] = static_cast<float>(sum / channels);
                if (!std::isfinite(x[i]))
                    Bad("has broken audio in it");
            }
            if (x.size() < rate / 20)
                Bad("is too short");
            if (x.size() / rate > 120)
                Bad("is longer than two minutes");
            return Resample(x, rate, kRate);
        }
        at = body + size + (size & 1);
    }
    Bad("has no sound in it");
}

double Rms(const float* x, size_t n)
{
    double e = 0;
    for (size_t i = 0; i < n; ++i)
        e += static_cast<double>(x[i]) * x[i];
    return n ? std::sqrt(e / n) : 0;
}
double Rms(const Samples& x) { return Rms(x.data(), x.size()); }

// sets the level, and rounds off peaks above 0.7 instead of clipping them
void SetLevel(Samples& x, double rms)
{
    const Samples in = x;
    double gain = rms / std::max(1e-9, Rms(in));
    for (int pass = 0; pass < 5; ++pass) {   // rounding loses some level, so aim again
        for (size_t i = 0; i < x.size(); ++i) {
            const double a = std::fabs(in[i] * gain);
            x[i] = static_cast<float>(std::copysign(a > 0.7 ? 0.7 + 0.29 * std::tanh((a - 0.7) / 0.29) : a, in[i]));
        }
        gain *= std::min(4.0, rms / std::max(1e-9, Rms(x)));
    }
}

// blends the end of a loop into its start
Samples Seamless(const Samples& x, size_t fade)
{
    Samples out(x.begin(), x.end() - fade);
    for (size_t i = 0; i < fade; ++i) {
        const float w = (i + 0.5f) / fade;
        out[i] = x[i] * w + x[out.size() + i] * (1 - w);
    }
    return out;
}

// A "Wave": {0x80, 0, 0, 0, 1.0, ms, bytes, 0, 0, 1} in 0x80 bytes, then an EA SPS stream: an 'H' block (codec, rate,
// length, loop), 'D' blocks and an 'E' block. The stock ones are EALayer3 (codec 5). This writes EA-XAS v1 (codec 4),
// which is 128 samples in 76 bytes: four of the sweeps' 32-sample frames with their first words together and the
// other bytes interleaved.
// The game only registers decoders for those two codecs (list head from 0x4B2CC0) and crashes on anything else. That
// includes codec 2, plain samples, even though the code for it is in the exe.
Bytes MakeWave(const Samples& in, bool loop)
{
    constexpr u32 kWaveFrame = 4 * kFrame;
    Samples x = loop ? WholeFrames(in, kWaveFrame) : in;
    x.resize((x.size() + kWaveFrame - 1) / kWaveFrame * kWaveFrame);
    Bytes out(0x80);
    auto be = [&](u32 v, int bytes) {
        while (bytes--)
            out.push_back(static_cast<u8>(v >> (8 * bytes)));
    };
    const u32 n = static_cast<u32>(x.size());
    const Bytes frames = XasEncode(x);
    be(loop ? 0x48000014 : 0x4800000C, 4);
    be(0x1400, 2);
    be(kRate, 2);
    be((loop ? 0x60000000 : 0x40000000) | n, 4);
    if (loop) {
        be(0, 4);
        be(0x14, 4);
    }
    for (u32 at = 0; at < n;) {
        const u32 count = std::min(10368u, n - at);
        be(0x44000000 | (8 + count / kWaveFrame * 4 * kFrameBytes), 4);
        be(count, 4);
        for (const u32 end = at + count; at < end; at += kWaveFrame) {
            const u8* four = &frames[at / kFrame * kFrameBytes];
            for (int i = 0; i < 4 * 4; ++i)
                out.push_back(four[i / 4 * kFrameBytes + i % 4]);
            for (int i = 0; i < 4 * (kFrameBytes - 4); ++i)
                out.push_back(four[i % 4 * kFrameBytes + 4 + i / 4]);
        }
    }
    be(0x45000004, 4);
    WrU32(out, 0, 0x80);
    WrF32(out, 0x10, 1.0f);
    WrU32(out, 0x24, 1);
    WrF32(out, 0x14, n * 1000.0f / kRate);
    WrU32(out, 0x18, static_cast<u32>(out.size() - 0x80));
    out.resize((out.size() + 15) & ~size_t(15));
    return out;
}
