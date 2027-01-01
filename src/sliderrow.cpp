#include "sliderrow.hpp"

#include <algorithm>

#include "genesys.hpp"

namespace {

// A layout: +0x08 tag, +0x0C the low half of its id, +0x10 where its list of elements is, +0x14 their count. The
// first import of an element is its class. Easy Drive draws the highlighted row over the other ones with a separate
// layout. y goes down, and a row's background goes from -3 to 26.
constexpr u32 kLayoutTag = 0x4E7A6ED8, kLayoutId = 0x0C, kLayoutList = 0x10, kLayoutCount = 0x14, kLayoutHead = 0x18;
constexpr u32 kPlainRow = 1679566, kLitRow = 1679596;           // the paint page's
constexpr u32 kPlainChoice = 1679579, kLitChoice = 1773387;     // these pick the layout based on the kind of item
constexpr u32 kOurPlainRow = 9100201, kOurLitRow = 9100202, kOurElements = 9100210;
// an element: +0x08 its tag, +0x24 the address of its last part, and texts are {offset from the field, length with
// the 0}
constexpr u32 kImage = 0x7992F5F6, kText = 0xF4ADBC65;
constexpr u32 kElementTag = 0x08, kElementEnd = 0x24, kElementShown = 0x54, kElementFilled = 0x5C, kElementId = 0x6C;
constexpr u32 kHeight = 0x80, kLeft = 0x84, kTop = 0x88, kWidth = 0x90, kPivot = 0xAE;   // pivot: 0 top left, 5 right middle
constexpr u32 kImageTexture = 0x18, kImageColour = 0xC4, kImageState = 0x114;
constexpr u32 kTextAlign = 0xD4, kTextFit = 0xD6, kTextBound = 0xE4, kTextId = 0xEC;
struct Picture {
    u64 texture, state;
};
constexpr Picture kWhite = {0x01010000000181DAull, 0x2668C4E6};     // a plain white one for the bars
constexpr Picture kPlainBack = {0x01010000001B8FF5ull, 0x85374DD8}, kLitBack = {0x01010000001D06E6ull, 0xAD84F826};   // the background of a row
// A choice: +0x104 its cases, +0x116 their count. A case: import, tag, condition (text), address of a reference, 1. A
// reference: address of its import, the import, tag, the layout.
constexpr u32 kCases = 0x104, kCaseCount = 0x116, kCaseSize = 0x1C, kCaseTag = 0x08, kCaseText = 0x0C, kCaseLayout = 0x14;
constexpr u32 kReferenceSize = 0x1C, kReferenceLayout = 0x10;
constexpr u32 kCaseMark = 0x05ABCA39;

u64 LayoutId(u32 n) { return 0x0100000000000000ull | n; }

struct Layout {
    Bytes data;   // without the imports
    std::vector<Import> imports;

    bool Load(const Resource* r)
    {
        if (!r || r->impOff + 16ull * r->impCount != r->Block(0).size() || r->impOff < 0x20)
            return false;
        data.assign(r->Block(0).begin(), r->Block(0).begin() + r->impOff);
        imports = r->Imports();
        return U32(8) == kLayoutTag;
    }
    u32 U32(u32 at) const { return at + 4ull <= data.size() ? RdU32(data, at) : 0; }
    std::string Text(u32 field) const
    {
        const u32 at = field + U32(field), n = U32(field + 4);
        return n && at + static_cast<u64>(n) <= data.size() ? std::string(data.begin() + at, data.begin() + at + n - 1) : "";
    }
    void SetText(u32 field, const std::string& s)   // at the end of the data
    {
        const u32 at = static_cast<u32>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        Align();
        WrU32(data, field, at - field);
        WrU32(data, field + 4, static_cast<u32>(s.size() + 1));
    }
    void Align()
    {
        while (data.size() % 4)
            data.push_back(0);
    }
    // copies everything in [from, to) from another layout, including its imports. Returns where it ended up
    u32 Append(const Layout& other, u32 from, u32 to)
    {
        Align();
        const u32 at = static_cast<u32>(data.size());
        data.insert(data.end(), other.data.begin() + from, other.data.begin() + to);
        for (Import i : std::vector<Import>(other.imports))
            if (const u32 where = i.patch & 0x7FFFFFFF; where >= from && where < to) {
                i.patch += at - from;
                imports.push_back(i);
            }
        return at;
    }
    bool SetImport(u32 where, u64 id)
    {
        for (Import& i : imports)
            if ((i.patch & 0x7FFFFFFF) == where) {
                i.id = id;
                return true;
            }
        return false;
    }
    void Store(Resource& r)
    {
        std::stable_sort(imports.begin(), imports.end(), [](const Import& a, const Import& b) { return (a.patch & 0x7FFFFFFF) < (b.patch & 0x7FFFFFFF); });
        SetBody(r, std::move(data), imports);
    }
};

// a row: which elements it takes from the paint page's row, and where the new ones go
struct RowLook {
    u32 like, id;
    std::vector<u32> kept;                  // elements of that row
    u32 background, name;                   // two of those, which we make the bars and the percentage from. The third
                                            // one is an arrow
    Picture back;                           // the highlighted row on the paint page is too short for a bar, so this is
                                            // from another page
    float left, right;
    std::array<float, 4> bar, rest;         // colours
};

constexpr float kTextMiddle = 10, kBarTop = 18.5f, kBarHeight = 2.5f;
const RowLook kRows[] = {
    {kPlainRow, kOurPlainRow, {0, 3}, 0, 3, kPlainBack, 56, 246, {1, 1, 1, 1}, {0.01f, 0.01f, 0.01f, 0.65f}},
    {kLitRow, kOurLitRow, {0, 1, 2}, 0, 2, kLitBack, 87, 254, {0.01f, 0.01f, 0.01f, 1}, {0.29f, 0.29f, 0.29f, 0.5f}},
};

bool BuildRow(Bundle& screen, const RowLook& look)
{
    Layout from, row;
    const Resource* like = screen.Find(LayoutId(look.like));
    if (!from.Load(like) || from.U32(kLayoutList) != kLayoutHead)
        return false;
    std::vector<u32> starts;
    for (u32 k = 0; k < from.U32(kLayoutCount); ++k)
        starts.push_back(from.U32(kLayoutHead + 4 * k));
    starts.push_back(static_cast<u32>(from.data.size()));
    const auto is = [&](u32 element, u32 tag) {
        return element + 1 < starts.size() && starts[element] < starts[element + 1] && starts[element + 1] <= from.data.size() &&
               from.U32(starts[element] + kElementTag) == tag;
    };
    if (!is(look.background, kImage) || !is(look.name, kText) || from.Text(starts[look.name] + kTextBound) != "Name")
        return false;
    for (const u32 k : look.kept)
        if (!is(k, kImage) && !is(k, kText))
            return false;

    const u32 count = static_cast<u32>(look.kept.size()) + 3;
    row.Append(from, 0, kLayoutHead);
    row.data.resize(kLayoutHead + 4 * count);
    WrU32(row.data, kLayoutId, look.id);
    WrU32(row.data, kLayoutCount, count);
    u32 made = 0;
    const auto add = [&](u32 element) {
        const u32 at = row.Append(from, starts[element], starts[element + 1]);
        WrU32(row.data, at + kElementEnd, from.U32(starts[element] + kElementEnd) - starts[element] + at);
        WrU32(row.data, kLayoutHead + 4 * made++, at);
        return at;
    };
    const auto place = [&](u32 at, float left, float top, float width, float height) {
        for (const auto& [field, v] : {std::pair<u32, float>{kLeft, left}, {kTop, top}, {kWidth, width}, {kHeight, height}})
            std::memcpy(row.data.data() + at + field, &v, 4);
    };
    bool ok = true;
    const auto show = [&](u32 at, const Picture& p) {
        ok = ok && row.SetImport(at + kImageTexture, p.texture) && row.SetImport(at + kImageState, p.state);
    };
    for (const u32 k : look.kept) {
        const u32 at = add(k);
        if (k == look.name)
            place(at, look.left, kTextMiddle, look.right - look.left - 50, 20);
        else if (k == look.background)
            show(at, look.back);
        else
            place(at, look.right + 28, 11, 16, 22);
    }
    for (const bool filled : {false, true}) {
        const u32 at = add(look.background);
        WrU32(row.data, at + kElementId, kOurElements + made);
        place(at, look.left, kBarTop, look.right - look.left, kBarHeight);
        std::memcpy(row.data.data() + at + kImageColour, (filled ? look.bar : look.rest).data(), 16);
        show(at, kWhite);
        row.SetText(at + kElementShown, "Value(GTEQ:0)");
        if (filled)
            row.SetText(at + kElementFilled, "Value");
    }
    const u32 percent = add(look.name);
    WrU32(row.data, percent + kElementId, kOurElements + made);
    place(percent, look.right, kTextMiddle, 50, 20);
    row.data[percent + kPivot] = 5;
    row.data[percent + kTextAlign] = 2;
    row.data[percent + kTextFit] = 0;
    WrU32(row.data, percent + kTextId, 0);
    row.SetText(percent + kElementShown, "Value(GTEQ:0)");
    row.SetText(percent + kTextBound, "Value(MULT:100,PCT)");
    if (!ok)
        return false;

    Resource r = *like;
    r.id = LayoutId(look.id);
    row.Store(r);
    if (Resource* old = screen.Find(r.id))
        *old = std::move(r);
    else
        screen.res.push_back(std::move(r));
    return true;
}

// adds another case to a choice, before all the others
bool AddCase(Bundle& screen, u32 choice, const std::string& condition, u32 layout)
{
    Resource* r = screen.Find(LayoutId(choice));
    Layout d;
    if (!d.Load(r) || d.data.size() < kCases + 0x20)
        return false;
    const u32 cases = d.U32(kCases), count = RdU16(d.data, kCaseCount);
    if (!count || count > 32 || cases + static_cast<u64>(count) * kCaseSize > d.data.size())
        return false;
    for (u32 k = 0; k < count; ++k) {
        const u32 at = cases + k * kCaseSize;
        if (d.U32(at + kCaseTag) != kCaseMark || d.Text(at + kCaseText).empty())
            return false;
        if (d.Text(at + kCaseText) == condition)
            return true;   // an earlier version already added it
    }
    const Layout own = d;
    const u32 list = d.Append(own, cases, cases + kCaseSize);   // copy the first case to make the new one
    for (u32 k = 0; k < count; ++k)
        d.Append(own, cases + k * kCaseSize, cases + (k + 1) * kCaseSize);
    for (u32 k = 0; k < count; ++k)
        d.SetText(list + (k + 1) * kCaseSize + kCaseText, own.Text(cases + k * kCaseSize + kCaseText));
    const u32 like = own.U32(cases + kCaseLayout);
    if (like + kReferenceSize > own.data.size() || own.U32(like) != like + 4)
        return false;
    const u32 reference = d.Append(own, like, like + kReferenceSize);
    WrU32(d.data, reference, reference + 4);
    if (!d.SetImport(reference + kReferenceLayout, LayoutId(layout)))
        return false;
    WrU32(d.data, list + kCaseLayout, reference);
    d.SetText(list + kCaseText, condition);
    // nothing reads the old list anymore
    d.imports.erase(std::remove_if(d.imports.begin(), d.imports.end(), [&](const Import& i) {
        const u32 at = i.patch & 0x7FFFFFFF;
        return at >= cases && at < cases + count * kCaseSize;
    }), d.imports.end());
    WrU32(d.data, kCases, list);
    WrU16(d.data, kCaseCount, static_cast<u16>(count + 1));
    d.Store(*r);
    return true;
}

}  // namespace

bool AddSliderRows(Bundle& screen, const std::string& items, std::string* why)
{
    const std::string condition = "Widget." + items + ".IsActive";
    const auto has = [&](const Picture& p) { return screen.Find(p.texture) && screen.Find(p.state); };
    if (has(kWhite) && has(kPlainBack) && has(kLitBack) && BuildRow(screen, kRows[0]) && BuildRow(screen, kRows[1]) &&
        AddCase(screen, kPlainChoice, condition, kOurPlainRow) && AddCase(screen, kLitChoice, condition, kOurLitRow))
        return true;
    if (why)
        *why = "the free roam screen is laid out differently (rows)";
    return false;
}
