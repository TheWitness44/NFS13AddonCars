#include "logo.hpp"

#include <algorithm>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb/stb_image.h"

namespace {
using i64 = long long;
const int kMargin = 2;

// area weights: dst pixel i covers [i*src, (i+1)*src), src pixel j covers [j*dst, (j+1)*dst)
std::vector<std::vector<std::pair<int, i64>>> Weights(int src, int dst)
{
    std::vector<std::vector<std::pair<int, i64>>> out(dst);
    for (int i = 0; i < dst; ++i) {
        const i64 lo = static_cast<i64>(i) * src, hi = static_cast<i64>(i + 1) * src;
        const int end = static_cast<int>(std::min<i64>(src, (hi + dst - 1) / dst));
        for (int j = static_cast<int>(lo / dst); j < end; ++j) {
            const i64 w = std::min<i64>(hi, static_cast<i64>(j + 1) * dst) - std::max<i64>(lo, static_cast<i64>(j) * dst);
            if (w > 0)
                out[i].push_back({j, w});
        }
    }
    return out;
}

void Block(const u8* px[16], u8* out)
{
    // alpha: 8 steps across the block's range
    int a0 = 0, a1 = 255;
    for (int i = 0; i < 16; ++i) {
        a0 = std::max<int>(a0, px[i][3]);
        a1 = std::min<int>(a1, px[i][3]);
    }
    unsigned long long abits = 0;
    if (a0 != a1) {
        int pal[8] = {a0, a1};
        for (int k = 2; k < 8; ++k)
            pal[k] = ((8 - k) * a0 + (k - 1) * a1 + 3) / 7;
        for (int i = 0; i < 16; ++i) {
            int best = 0;
            for (int k = 1; k < 8; ++k)
                if (std::abs(px[i][3] - pal[k]) < std::abs(px[i][3] - pal[best]))
                    best = k;
            abits |= static_cast<unsigned long long>(best) << (3 * i);
        }
    }
    out[0] = static_cast<u8>(a0);
    out[1] = static_cast<u8>(a1);
    for (int b = 0; b < 6; ++b)
        out[2 + b] = static_cast<u8>(abits >> (8 * b));

    // color: the box around the visible pixels, with its diagonal flipped to follow the colors
    int n = 0, lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    i64 sum[3] = {}, prod[3] = {};
    for (int i = 0; i < 16; ++i) {
        if (!px[i][3])
            continue;
        ++n;
        for (int c = 0; c < 3; ++c) {
            lo[c] = std::min<int>(lo[c], px[i][c]);
            hi[c] = std::max<int>(hi[c], px[i][c]);
            sum[c] += px[i][c];
        }
    }
    u16 c0 = 0, c1 = 0;
    u32 cbits = 0;
    if (n) {
        int rng[3];
        for (int c = 0; c < 3; ++c)
            rng[c] = hi[c] - lo[c];
        int main = 1;   // green wins ties, then red
        if (rng[0] > rng[main])
            main = 0;
        if (rng[2] > rng[main])
            main = 2;
        for (int i = 0; i < 16; ++i)
            if (px[i][3])
                for (int c = 0; c < 3; ++c)
                    prod[c] += static_cast<i64>(px[i][main]) * px[i][c];
        int e0[3], e1[3];
        for (int c = 0; c < 3; ++c) {
            e0[c] = hi[c];
            e1[c] = lo[c];
            if (c != main && n * prod[c] - sum[main] * sum[c] < 0) {
                e0[c] = lo[c];
                e1[c] = hi[c];
            }
            const int inset = rng[c] >> 4;
            if (e0[c] >= e1[c]) {
                e0[c] -= inset;
                e1[c] += inset;
            } else {
                e0[c] += inset;
                e1[c] -= inset;
            }
        }
        auto q = [](const int* e) {
            return static_cast<u16>((((e[0] * 31 + 127) / 255) << 11) | (((e[1] * 63 + 127) / 255) << 5) |
                                    ((e[2] * 31 + 127) / 255));
        };
        c0 = q(e0);
        c1 = q(e1);
        if (c0 < c1)
            std::swap(c0, c1);
        if (c0 != c1) {
            auto ex = [](u16 c, int* o) {
                const int r = c >> 11, g = (c >> 5) & 63, b = c & 31;
                o[0] = (r << 3) | (r >> 2);
                o[1] = (g << 2) | (g >> 4);
                o[2] = (b << 3) | (b >> 2);
            };
            int pal[4][3];
            ex(c0, pal[0]);
            ex(c1, pal[1]);
            for (int c = 0; c < 3; ++c) {
                pal[2][c] = (2 * pal[0][c] + pal[1][c] + 1) / 3;
                pal[3][c] = (pal[0][c] + 2 * pal[1][c] + 1) / 3;
            }
            for (int i = 0; i < 16; ++i) {
                int best = 0, bestD = 1 << 30;
                for (int k = 0; k < 4; ++k) {
                    int d = 0;
                    for (int c = 0; c < 3; ++c)
                        d += (px[i][c] - pal[k][c]) * (px[i][c] - pal[k][c]);
                    if (d < bestD) {
                        bestD = d;
                        best = k;
                    }
                }
                cbits |= static_cast<u32>(best) << (2 * i);
            }
        }
    }
    std::memcpy(out + 8, &c0, 2);
    std::memcpy(out + 10, &c1, 2);
    std::memcpy(out + 12, &cbits, 4);
}
}  // namespace

bool LogoRgba(const fs::path& path, Bytes& rgba, std::string* err, int w, int h)
{
    Bytes file;
    if (!ReadWholeFile(path, file)) {
        if (err)
            *err = "cannot read " + path.filename().string();
        return false;
    }
    int sw0 = 0, sh0 = 0, comp = 0;
    u8* img = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &sw0, &sh0, &comp, 4);
    if (!img) {
        if (err)
            *err = path.filename().string() + ": " + stbi_failure_reason();
        return false;
    }
    rgba.assign(static_cast<size_t>(w) * h * 4, 0);
    // crop to the visible part
    int x0 = sw0, y0 = sh0, x1 = -1, y1 = -1;
    for (int y = 0; y < sh0; ++y)
        for (int x = 0; x < sw0; ++x)
            if (img[(static_cast<size_t>(y) * sw0 + x) * 4 + 3]) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    if (x1 >= 0) {
        const int sw = x1 - x0 + 1, sh = y1 - y0 + 1;
        const int bw = w - 2 * kMargin, bh = h - 2 * kMargin;
        int tw, th;
        if (static_cast<i64>(sw) * bh >= static_cast<i64>(sh) * bw) {
            tw = bw;
            th = std::max<int>(1, static_cast<int>((static_cast<i64>(sh) * bw + sw / 2) / sw));
        } else {
            tw = std::max<int>(1, static_cast<int>((static_cast<i64>(sw) * bh + sh / 2) / sh));
            th = bh;
        }
        const auto wx = Weights(sw, tw), wy = Weights(sh, th);
        // sums of alpha and of color * alpha, each times the area it covers
        std::vector<i64> sa(static_cast<size_t>(tw) * th), sc(static_cast<size_t>(tw) * th * 3);
        std::vector<i64> rowA(tw), rowC(static_cast<size_t>(tw) * 3);
        std::vector<std::vector<std::pair<int, i64>>> byRow(sh);   // source row -> (dst row, weight)
        for (int i = 0; i < th; ++i)
            for (const auto& [j, area] : wy[i])
                byRow[j].push_back({i, area});
        for (int y = 0; y < sh; ++y) {
            if (byRow[y].empty())
                continue;
            const u8* src = img + (static_cast<size_t>(y + y0) * sw0 + x0) * 4;
            for (int i = 0; i < tw; ++i) {
                i64 a = 0, c[3] = {};
                for (const auto& [j, area] : wx[i]) {
                    const u8* p = src + static_cast<size_t>(j) * 4;
                    a += p[3] * area;
                    for (int k = 0; k < 3; ++k)
                        c[k] += static_cast<i64>(p[k]) * p[3] * area;
                }
                rowA[i] = a;
                for (int k = 0; k < 3; ++k)
                    rowC[static_cast<size_t>(i) * 3 + k] = c[k];
            }
            for (const auto& [ty, area] : byRow[y])
                for (int i = 0; i < tw; ++i) {
                    sa[static_cast<size_t>(ty) * tw + i] += rowA[i] * area;
                    for (int k = 0; k < 3; ++k)
                        sc[(static_cast<size_t>(ty) * tw + i) * 3 + k] += rowC[static_cast<size_t>(i) * 3 + k] * area;
                }
        }
        const i64 total = static_cast<i64>(sw) * sh;
        const int ox = (w - tw) / 2, oy = (h - th) / 2;
        for (int y = 0; y < th; ++y)
            for (int x = 0; x < tw; ++x) {
                const size_t s = static_cast<size_t>(y) * tw + x;
                u8* d = rgba.data() + (static_cast<size_t>(y + oy) * w + x + ox) * 4;
                const i64 a = sa[s];
                d[3] = static_cast<u8>((a + total / 2) / total);
                if (d[3] && a > 0)
                    for (int k = 0; k < 3; ++k)
                        d[k] = static_cast<u8>((sc[s * 3 + k] + a / 2) / a);
            }
    }
    stbi_image_free(img);
    return true;
}

Bytes Bc3(const Bytes& rgba, int w, int h)
{
    Bytes out(static_cast<size_t>(w / 4) * (h / 4) * 16);
    size_t at = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4) {
            const u8* px[16];
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    px[y * 4 + x] = rgba.data() + (static_cast<size_t>(by + y) * w + bx + x) * 4;
            Block(px, out.data() + at);
            at += 16;
        }
    return out;
}
