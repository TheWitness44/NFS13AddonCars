#include "lzma.hpp"

#include <algorithm>

namespace {

using Prob = u16;
constexpr Prob kEven = 1024;   // of 2048
constexpr u32 kStates = 12, kPosStates = 16, kLenToPos = 4, kEndSlot = 14, kFullDistances = 128, kAlignBits = 4;

class RangeDecoder {
public:
    RangeDecoder(const u8* at, const u8* end) : at_(at), end_(end)
    {
        ok = Next() == 0;
        for (int k = 0; k < 4; ++k)
            code_ = code_ << 8 | Next();
        ok = ok && code_ != range_;
    }
    bool ok;   // false once the data runs out or can't be right

    u32 Bit(Prob& p)
    {
        const u32 bound = (range_ >> 11) * p;
        u32 bit = 0;
        if (code_ < bound) {
            range_ = bound;
            p += (2048 - p) >> 5;
        } else {
            range_ -= bound;
            code_ -= bound;
            p -= p >> 5;
            bit = 1;
        }
        Normalize();
        return bit;
    }
    u32 Direct(u32 bits)   // bits that are just as likely 0 as 1
    {
        u32 v = 0;
        while (bits--) {
            range_ >>= 1;
            const u32 bit = code_ >= range_;
            if (bit)
                code_ -= range_;
            Normalize();
            v = v << 1 | bit;
        }
        return v;
    }
    u32 Tree(Prob* p, u32 bits)
    {
        u32 m = 1;
        for (u32 k = 0; k < bits; ++k)
            m = m << 1 | Bit(p[m]);
        return m - (1u << bits);
    }
    u32 ReverseTree(Prob* p, u32 bits)
    {
        u32 m = 1, v = 0;
        for (u32 k = 0; k < bits; ++k) {
            const u32 bit = Bit(p[m]);
            m = m << 1 | bit;
            v |= bit << k;
        }
        return v;
    }

private:
    u8 Next()
    {
        if (at_ != end_)
            return *at_++;
        ok = false;
        return 0;
    }
    void Normalize()
    {
        if (range_ < 1u << 24) {
            range_ <<= 8;
            code_ = code_ << 8 | Next();
        }
    }
    const u8 *at_, *end_;
    u32 range_ = 0xFFFFFFFF, code_ = 0;
};

struct Lengths {
    Prob choice = kEven, choice2 = kEven;
    Prob low[kPosStates][8], mid[kPosStates][8], high[256];
    Lengths()
    {
        std::fill_n(&low[0][0], sizeof low / sizeof(Prob), kEven);
        std::fill_n(&mid[0][0], sizeof mid / sizeof(Prob), kEven);
        std::fill_n(high, 256, kEven);
    }
    u32 Read(RangeDecoder& rc, u32 posState)
    {
        if (!rc.Bit(choice))
            return rc.Tree(low[posState], 3);
        if (!rc.Bit(choice2))
            return 8 + rc.Tree(mid[posState], 3);
        return 16 + rc.Tree(high, 8);
    }
};

}  // namespace

bool UnpackZipLzma(const Bytes& data, size_t size, Bytes& out)
{
    // the version of the program that packed it, the length of the properties, the properties, then the stream
    if (data.size() < 9 || RdU16(data, 2) != 5 || data[4] >= 9 * 5 * 5)
        return false;
    const u32 lc = data[4] % 9, lp = data[4] / 9 % 5, pb = data[4] / 45;
    const u32 dictionary = std::max(RdU32(data, 5), 4096u);

    std::vector<Prob> literal(static_cast<size_t>(0x300) << (lc + lp), kEven);
    Prob isMatch[kStates][kPosStates], isRep0Long[kStates][kPosStates], isRep[kStates], isRepG0[kStates], isRepG1[kStates], isRepG2[kStates];
    Prob slot[kLenToPos][64], special[1 + kFullDistances - kEndSlot], align[1 << kAlignBits];
    std::fill_n(&isMatch[0][0], kStates * kPosStates, kEven);
    std::fill_n(&isRep0Long[0][0], kStates * kPosStates, kEven);
    for (Prob* p : {isRep, isRepG0, isRepG1, isRepG2})
        std::fill_n(p, kStates, kEven);
    std::fill_n(&slot[0][0], kLenToPos * 64, kEven);
    std::fill_n(special, sizeof special / sizeof(Prob), kEven);
    std::fill_n(align, 1 << kAlignBits, kEven);
    Lengths matchLength, repLength;

    RangeDecoder rc(data.data() + 9, data.data() + data.size());
    out.clear();
    out.reserve(size);
    u32 state = 0, rep[4] = {};
    while (rc.ok && out.size() < size) {
        const u32 posState = static_cast<u32>(out.size()) & ((1u << pb) - 1);
        if (!rc.Bit(isMatch[state][posState])) {
            const u32 before = out.empty() ? 0 : out.back();
            Prob* p = &literal[0x300 * (((static_cast<u32>(out.size()) & ((1u << lp) - 1)) << lc) + (before >> (8 - lc)))];
            u32 symbol = 1;
            if (state >= 7) {   // after a match, the byte that would've continued it tells us what's unlikely
                u32 match = out[out.size() - rep[0] - 1];
                while (symbol < 0x100) {
                    const u32 expected = match >> 7 & 1;
                    match <<= 1;
                    const u32 bit = rc.Bit(p[((1 + expected) << 8) + symbol]);
                    symbol = symbol << 1 | bit;
                    if (bit != expected)
                        break;
                }
            }
            while (symbol < 0x100)
                symbol = symbol << 1 | rc.Bit(p[symbol]);
            out.push_back(static_cast<u8>(symbol));
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        u32 length;
        if (rc.Bit(isRep[state])) {
            if (out.empty())
                return false;
            if (!rc.Bit(isRepG0[state])) {
                if (!rc.Bit(isRep0Long[state][posState])) {
                    if (rep[0] >= out.size())
                        return false;
                    out.push_back(out[out.size() - rep[0] - 1]);
                    state = state < 7 ? 9 : 11;
                    continue;
                }
            } else {
                u32 k = 1;
                if (rc.Bit(isRepG1[state]))
                    k = 2 + rc.Bit(isRepG2[state]);
                std::rotate(rep, rep + k, rep + k + 1);
            }
            length = repLength.Read(rc, posState);
            state = state < 7 ? 8 : 11;
        } else {
            std::rotate(rep, rep + 3, rep + 4);
            length = matchLength.Read(rc, posState);
            state = state < 7 ? 7 : 10;
            const u32 s = rc.Tree(slot[std::min(length, kLenToPos - 1)], 6);
            rep[0] = s;
            if (s >= 4) {
                const u32 bits = (s >> 1) - 1;
                rep[0] = (2 | (s & 1)) << bits;
                if (s < kEndSlot)
                    rep[0] += rc.ReverseTree(special + rep[0] - s, bits);
                else
                    rep[0] += (rc.Direct(bits - kAlignBits) << kAlignBits) + rc.ReverseTree(align, kAlignBits);
            }
            if (rep[0] == 0xFFFFFFFF)   // the end mark
                break;
        }
        if (rep[0] >= out.size() || rep[0] >= dictionary)
            return false;
        for (length += 2; length && out.size() < size; --length)
            out.push_back(out[out.size() - rep[0] - 1]);
        if (length)
            return false;
    }
    return rc.ok && out.size() == size;
}
