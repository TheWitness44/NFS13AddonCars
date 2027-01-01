#include "custmenu.hpp"

#include <algorithm>
#include <functional>
#include <set>

#include "genesys.hpp"
#include "modmenu.hpp"
#include "sliderrow.hpp"

const char* const kGameModes = "GAMELOGIC\\GAMEMODES.BNDL";
const char* const kSliderItems[kSliderPages] = {"SLIDERITEM", "STANCEITEM", "VOICEITEM"};

std::string ScreenFile(u32 screen) { return Fmt("UI\\SCREENS2\\%u.BNDL", screen); }

namespace {

// The screen's main resource: +0x1C pointers to its widget groups, +0x20 their count. A group (0x24): +0x14 id, +0x1C
// widget pointers, +0x21 u8 widget count. A widget: +0x0C name {offset from the field, length with the 0}, +0x18 id.
// What a page shows is also in the widget's JSON, which has the bindings. That's a type 0x70 resource with the CRC-32
// of "<name>_<id>.json" in lower case as its id.
u64 ScreenRes(u32 screen) { return 0x0100000000000000ull | screen; }
constexpr u32 kGroups = 0x1C, kGroupCount = 0x20;
constexpr u32 kGroupSize = 0x24, kGroupId = 0x14, kGroupWidgets = 0x1C, kGroupWidgetCount = 0x21;
constexpr u32 kWidgetName = 0x0C, kWidgetIds = 0x14, kWidgetId = 0x18, kWidgetIdCount = 0x3D;
// a tier (the list on a page): what it's made of, and the token that leads back to it
constexpr u32 kTierSize = 0x58, kTierToken = 0x44, kTierTitle = 0x4C, kTierSourceCount = 0x54;
constexpr u32 kTierSources[] = {0x24, 0x50};
constexpr u32 kSourceSize = 0x30, kSourceActive = 0x0C, kSourceLength = 0x14, kSourcePath = 0x1C, kSourceType = 0x24,
              kSourceChanges = 0x2C;
// an item type: its properties, and what picking or highlighting one does
constexpr u32 kTypeSize = 0x6C, kTypeEnabled = 0x44, kTypeSpeech = 0x4C, kTypeCallback = 0x5C, kTypeHighlight = 0x60,
              kTypeCallbackCount = 0x64;
constexpr u32 kTypeProperties[] = {0x24, 0x58};
constexpr u32 kPropertySize = 0x1C, kPropertyName = 0x0C, kPropertyPath = 0x14;
constexpr u32 kCallbackSize = 0x2C, kCallbackStrings[] = {0x0C, 0x14, 0x1C}, kCallbackArgument = 0x24, kCallbackDoes = 0x28;
// links
constexpr u32 kLinksSize = 0x4C, kLinks[] = {0x24, 0x44}, kLinkCount = 0x48;
constexpr u32 kLinkSize = 0x20, kLinkToken = 0x0C, kLinkText = 0x14, kLinkName = 0x18;

// the widget that loads the paints' pictures
constexpr u32 kPaintImages = 1679550, kImageSources = 0x4C, kImageSourceCount = 0x50, kImageIds = 0x0C, kImageLength = 0x14;

constexpr u32 kModsGroup = 995968, kPaintGroup = 2210908;                  // the game's mod class and paint pages
constexpr u32 kPaintTier = 1679560, kPaintItem = 2210909, kModsLinks = 2210910;
constexpr u32 kOnlinePaintGroup = 1679559, kOnlinePaintItem = 1679562;      // the same page online
constexpr u32 kOnlineFirstGroup = 1679696, kOnlineFirstTier = 1679697, kOnlineFirstLinks = 1679698;
constexpr u32 kFirstGroup = 9100001, kFirstTier = 9100002, kFirstLinks = 9100003;
constexpr u32 kKitGroup = 9100011, kKitTier = 9100012, kKitItem = 9100013;
constexpr u32 PartGroup(u32 kind) { return 9100201 + 10 * kind; }   // its tier and item follow
constexpr u32 kSculptGroup = 9100111;
constexpr u32 kBodyGroup = 9100121, kBodyTier = 9100122, kBodyLinks = 9100123;
constexpr u32 kTuneGroup = 9100131, kTuneTier = 9100132, kTuneLinks = 9100133;
constexpr u32 kStanceGroup = 9100141, kSoundGroup = 9100151, kNoteGroup = 9100161;   // their tiers and items follow
constexpr u32 kOnlineLinks = 1445451;   // CONNECT, with the links to public matches, multiplayer and friends
constexpr u32 kCustomizeTitle = 1549450, kOnlineTitle = 1679700, kModsText = 995972, kRevengeText = 1571263,
              kPaintText = 1679558;   // the game's strings

const char* const kToFirst = "TO_CUST";   // state machine tokens
const char* const kToOnlineFirst = "TO_ROLLOUT";
const char* const kToKits = "TO_KIT";
const char* const kToSculpt = "TO_SCULPT";
const char* const kToBody = "TO_BODY";
const char* const kToTune = "TO_TUNE";
const char* const kToStance = "TO_STANCE";
const char* const kToSound = "TO_SOUND";
const char* const kToNote = "TO_NOTE";

u64 JsonId(const char* widget, u32 id) { return Crc32(Lower(Fmt("%s_%u.json", widget, id))); }

// "name": { splice with one source and an operand }, which is how the menu writes a && b
std::string AndAdapter(const char* name, const char* a, const char* b)
{
    return Fmt("{\"BindingSplices\":[{\"dataSources\":[{\"source\":\"%s\"}],\"operation\":{\"Operand\":\"%s\",\"Operator\":"
               "\"AND\"}}],\"Name\":\"%s\"}", a, b, name);
}

// A link to another page. It has an item in the tier, and if its page is a list, an adapter that says whether the car
// has any. The plugin reports a list with nothing to pick as empty.
struct Link {
    const char* token;
    u32 name, text;             // text: says why it's locked, 0 if it never is
    std::string item, count;    // count: the length of the page's list
    std::string isNew = "Signals.False";   // whether it gets the NEW mark
    std::string Has() const { return "Has" + item; }
    std::string Active() const { return count.empty() ? "" : "Widget.EZTier." + Has(); }
};

// a page of links
struct LinkPage {
    u32 group, tier, links, title;
    const char* token;
    std::vector<Link> list;

    // The game's page only has room for 8 sources, so links next to each other that are always there share one.
    struct Source {
        size_t first, count;
    };
    std::vector<Source> Sources() const
    {
        std::vector<Source> out;
        for (size_t k = 0; k < list.size(); ++k)
            if (k && list[k].count.empty() && list[k - 1].count.empty())
                ++out.back().count;
            else
                out.push_back({k, 1});
        return out;
    }
};

// the first page (MODS, BODYKIT, the first kinds of parts, BODY PARTS, TUNING, PAINT) and the pages behind it
std::array<LinkPage, 3> LinkPages(const CustomizeTexts& texts, bool online)
{
    std::vector<Link> first = {{"TO_MOD", kModsText, 0, "ModsItem", "", "Progression.AreAnyModClassesNew"}};
    if (online)
        first = {{"TO_MODS", kModsText, 0, "ModsItem", "", "Progression.NewModsOnline"},
                 {"TO_REVENGE", kRevengeText, 0, "RevengeItem", "", "Progression.NewSweetRevengesOnline"}};
    first.push_back({kToKits, texts.bodykit, texts.locked, "KitItem", KIT_COUNT_PROPERTY});
    std::vector<Link> body;
    for (u32 k = 0; k < kPartKindCount; ++k)
        (k < kFirstPageKinds ? first : body).push_back({kPartKinds[k].token, texts.part[k], texts.locked, Fmt("Part%uItem", k), kPartKinds[k].count});
    first.push_back({kToBody, texts.body, texts.locked, "BodyItem", BODY_COUNT_PROPERTY});
    first.push_back({kToTune, texts.tune, texts.locked, "TuneItem", TUNE_COUNT_PROPERTY});
    const std::vector<Link> tune = {{kToStance, texts.stance, texts.locked, "StanceItem", STANCE_COUNT_PROPERTY},
                                    {kToSound, texts.sound, texts.locked, "SoundItem", SOUND_COUNT_PROPERTY},
                                    {kToNote, texts.note, texts.locked, "NoteItem", NOTE_COUNT_PROPERTY}};
    first.push_back(online ? Link{"TO_PAINT", kPaintText, 0, "PaintItem", "", "Progression.NewPaintsOnline"}
                           : Link{"TO_PAINT", kPaintText, texts.locked, "PaintItem", "NumAvailablePaints"});
    return {{online ? LinkPage{kOnlineFirstGroup, kOnlineFirstTier, kOnlineFirstLinks, kOnlineTitle, kToOnlineFirst, first}
                    : LinkPage{kFirstGroup, kFirstTier, kFirstLinks, kCustomizeTitle, kToFirst, first},
             {kBodyGroup, kBodyTier, kBodyLinks, texts.body, kToBody, body},
             {kTuneGroup, kTuneTier, kTuneLinks, texts.tune, kToTune, tune}}};
}

std::string LinkTierJson(const LinkPage& page)
{
    const std::vector<Link>& links = page.list;
    const auto sources = page.Sources();
    std::string s = "{\"Adapters\":[" +
                    AndAdapter("FreedriveNoChase", "Mode.IsFreedriveEvent", "Players.LocalPlayer.IsInChaseOrCooldown(NOT)");
    for (const Link& l : links)
        if (!l.count.empty())
            s += "," + AndAdapter(l.Has().c_str(), "Signals.True", Fmt("Rollouts.%s(GTEQ:1)", l.count.c_str()).c_str());
    for (const auto& [k, count] : sources)   // the length counts from the start of the source, including the offset
        s += Fmt(",{\"BindingSplices\":[{\"dataSources\":[{\"length\":\"%zu\",\"source\":\"Widget.EZLinkItems.Ids\"}],%s"
                 "\"respectLength\":true}],\"Name\":\"%s\"}", k + count, k ? Fmt("\"offset\":%zu,", k).c_str() : "", links[k].item.c_str());
    s += Fmt("],\"HsmTransitionName\":\"%s\",\"LayoutLayer\":\"MIDGROUND\",\"ModalMode\":\"E_NON_MODAL\",\"Name\":\"EZTier\","
             "\"Sources\":[", page.token);
    for (const auto& [k, count] : sources)
        s += Fmt("%s{\"ActiveBinding\":\"%s\",\"ChangesLength\":false,\"LengthBinding\":\"Widget.EZTier.%s._length\",\"Path\":"
                 "\"Widget.EZTier.%s\",\"Type\":\"LINKITEM\"}", k ? "," : "",
                 links[k].Active().c_str(), links[k].item.c_str(), links[k].item.c_str());
    return s + Fmt("],\"Title\":%u}", page.title);
}

std::string LinksJson(const std::vector<Link>& links)
{
    std::string s =
        "{\"Adapters\":[{\"BindingSplices\":[{\"dataSources\":[{\"length\":\"Widget.EZLinkItems.Entries._length\",\"source\":"
        "\"Signals.GetIntValue\"}],\"respectLength\":true}],\"Name\":\"Ids\"}," +
        AndAdapter("Blocked", "Signals.True", "Widget.EZTier.FreedriveNoChase(NOT)");
    const auto perItem = [&](const char* name, const auto& source) {
        s += ",{\"BindingSplices\":[";
        for (size_t k = 0; k < links.size(); ++k)
            s += Fmt("%s{\"dataSources\":[{\"length\":\"1\",\"source\":\"%s\"}],\"respectLength\":true}", k ? "," : "",
                     std::string(source(links[k])).c_str());
        s += Fmt("],\"Name\":\"%s\"}", name);
    };
    perItem("Locked", [](const Link& l) { return l.text ? "Widget.EZLinkItems.Blocked" : "Signals.False"; });
    perItem("New", [](const Link& l) { return l.isNew; });
    size_t reason = 0;   // any link that can get locked has it
    while (reason + 1 < links.size() && !links[reason].text)
        ++reason;
    s += Fmt(",{\"BindingSplices\":[{\"dataSources\":[{\"source\":\"Widget.EZLinkItems.Entries[%zu].Description\"}]}],\"Name\":"
             "\"LockedReason\"}],\"Entries\":[", reason + 1);
    for (size_t k = 0; k < links.size(); ++k)
        s += Fmt("%s{%s\"Name\":%u,\"SpeechCommand\":\"Invalid\",\"Token\":\"%s\"}", k ? "," : "",
                 links[k].text ? Fmt("\"Description\":%u,", links[k].text).c_str() : "", links[k].name, links[k].token);
    return s + "],\"LayoutLayer\":\"MIDGROUND\",\"ModalMode\":\"E_NON_MODAL\",\"Name\":\"EZLinkItems\"}";
}

bool Replace(std::string& s, const std::string& a, const std::string& b)   // replaces all of them, false if there aren't
                                                                           // any
{
    size_t at = s.find(a), n = 0;
    for (; at != std::string::npos; at = s.find(a, at + b.size()), ++n)
        s.replace(at, a.size(), b);
    return n != 0;
}

const char* const kPaintItems = "PAINTITEM";   // the paint page's type of item

// a page that works like the paint page but with a different list
struct ListPage {
    const char *count, *data;      // its properties
    const char* sculpts = nullptr; // says which of its items lead to the Autosculpt page, if any can
    const char* shares = nullptr;  // sliders: says how far each one is pulled
    SliderPage sliders = kZoneSliders;
    const char* Items() const { return shares ? kSliderItems[sliders] : kPaintItems; }
    std::string With(std::string s) const   // turns one of the paint page's strings into this page's
    {
        Replace(s, "NumAvailablePaints", count);
        Replace(s, "AvailablePaintData", data);
        Replace(s, kPaintItems, Items());
        return s;
    }
};
constexpr ListPage kKitList = {KIT_COUNT_PROPERTY, KIT_DATA_PROPERTY, KIT_SCULPTS_PROPERTY};
constexpr ListPage kZoneList = {ZONE_COUNT_PROPERTY, ZONE_DATA_PROPERTY, nullptr, ZONE_SHARES_PROPERTY};
constexpr ListPage kStanceList = {STANCE_COUNT_PROPERTY, STANCE_DATA_PROPERTY, nullptr, STANCE_SHARES_PROPERTY, kStanceSliders};
constexpr ListPage kSoundList = {SOUND_COUNT_PROPERTY, SOUND_DATA_PROPERTY};
constexpr ListPage kNoteList = {NOTE_COUNT_PROPERTY, NOTE_DATA_PROPERTY, nullptr, NOTE_SHARES_PROPERTY, kNoteSliders};

// the main resource while we add to it
class ScreenData {
public:
    explicit ScreenData(const Resource& r) : out_(r.Block(0).begin(), r.Block(0).begin() + r.impOff)
    {
        for (const auto& imp : r.Imports())
            schema_[imp.patch & 0x7FFFFFFF] = imp.id;
    }
    u32 U32(u32 at) const { return at + 4ull <= out_.size() ? RdU32(out_, at) : 0; }
    u8 U8(u32 at) const { return at < out_.size() ? out_[at] : 0; }
    std::string Str(u32 field) const
    {
        const u32 at = field + U32(field), n = U32(field + 4);
        return n && at + static_cast<u64>(n) <= out_.size() ? std::string(out_.begin() + at, out_.begin() + at + n - 1) : "";
    }
    std::vector<u32> Pointers(u32 at, u32 n) const
    {
        std::vector<u32> v;
        for (u32 k = 0; k < n; ++k)
            v.push_back(U32(at + 4 * k));
        return v;
    }
    std::vector<u32> Groups() const { return Pointers(U32(kGroups), U32(kGroupCount)); }
    // finds the widget with this id in the group with this id (0 = any group). 0 if there isn't one
    u32 Widget(u32 group, u32 id) const
    {
        for (u32 g : Groups())
            if (!group || U32(g + kGroupId) == group)
                for (u32 w : Pointers(U32(g + kGroupWidgets), U8(g + kGroupWidgetCount)))
                    if (U32(w + kWidgetId) == id)
                        return w;
        return 0;
    }
    u32 Group(u32 id) const
    {
        for (u32 g : Groups())
            if (U32(g + kGroupId) == id)
                return g;
        return 0;
    }
    bool IsInstance(u32 at) const { return schema_.count(at) != 0; }

    void Set(u32 at, u32 v) { WrU32(out_, at, v); }
    void SetU8(u32 at, u8 v) { out_[at] = v; }
    void SetStr(u32 field, const std::string& s)
    {
        const u32 at = static_cast<u32>(out_.size());
        out_.insert(out_.end(), s.begin(), s.end());
        out_.push_back(0);
        Set(field, at - field);
        Set(field + 4, static_cast<u32>(s.size() + 1));
    }
    u32 Room(u32 n)
    {
        while (out_.size() % 4)
            out_.push_back(0);
        const u32 at = static_cast<u32>(out_.size());
        out_.resize(out_.size() + n);
        return at;
    }
    // makes n copies in a row of the instance at from
    u32 Copies(u32 from, u32 size, u32 n = 1)
    {
        const u32 at = Room(size * n);
        for (u32 k = 0; k < n; ++k) {
            std::copy(out_.begin() + from, out_.begin() + from + size, out_.begin() + at + size * k);
            added_.push_back({schema_.at(from), at + size * k});
        }
        return at;
    }
    // copies a widget under a new id. The caller sets the strings and lists it points to
    u32 CopyWidget(u32 from, u32 size, u32 id)
    {
        const std::string name = Str(from + kWidgetName);
        const u32 at = Copies(from, size), n = U8(from + kWidgetIdCount);
        SetStr(at + kWidgetName, name);
        Set(at + kWidgetId, id);
        if (n) {
            const std::vector<u32> ids = Pointers(U32(from + kWidgetIds), n);
            const u32 list = Room(4 * n);
            for (u32 k = 0; k < n; ++k)
                Set(list + 4 * k, ids[k]);
            Set(at + kWidgetIds, list);
        }
        return at;
    }
    u32 NewGroup(u32 like, u32 id, const std::vector<u32>& widgets)
    {
        const u32 at = Copies(like, kGroupSize), list = Room(4 * static_cast<u32>(widgets.size()));
        for (size_t k = 0; k < widgets.size(); ++k)
            Set(list + 4 * static_cast<u32>(k), widgets[k]);
        Set(at + kGroupId, id);
        Set(at + kGroupWidgets, list);
        SetU8(at + kGroupWidgetCount, static_cast<u8>(widgets.size()));
        return at;
    }
    void SetGroups(const std::vector<u32>& groups)
    {
        const u32 list = Room(4 * static_cast<u32>(groups.size()));
        for (size_t k = 0; k < groups.size(); ++k)
            Set(list + 4 * static_cast<u32>(k), groups[k]);
        Set(kGroups, list);
        Set(kGroupCount, static_cast<u32>(groups.size()));
    }
    void Finish(Resource& r) { SetGrownBody(r, std::move(out_), added_); }

private:
    Bytes out_;
    std::unordered_map<u32, u64> schema_;
    std::vector<std::pair<u64, u32>> added_;
};

struct Source {
    std::string active, length, path, type;
    bool changes;
};

// the names an item uses for its row and its callbacks
const char *const kCanSculpt = "CanSculpt", *const kPicture = "Image", *const kShare = "Value";
std::string PerItem(const char* property) { return Fmt("Rollouts.%s[#]", property); }

u32 NewTier(ScreenData& d, u32 like, u32 id, const char* token, u32 title, const std::vector<Source>& sources)
{
    const u32 source0 = d.U32(like + kTierSources[0]);
    const u32 at = d.CopyWidget(like, kTierSize, id);
    d.SetStr(at + kTierToken, token);
    d.Set(at + kTierTitle, title);
    const u32 n = static_cast<u32>(sources.size()), list = d.Copies(source0, kSourceSize, n);
    for (u32 k = 0; k < n; ++k) {
        const u32 s = list + kSourceSize * k;
        d.SetStr(s + kSourceActive, sources[k].active);
        d.SetStr(s + kSourceLength, sources[k].length);
        d.SetStr(s + kSourcePath, sources[k].path);
        d.SetStr(s + kSourceType, sources[k].type);
        d.Set(s + kSourceChanges, sources[k].changes);
    }
    for (u32 f : kTierSources)
        d.Set(at + f, list);
    d.Set(at + kTierSourceCount, n);
    return at;
}

u32 NewLinks(ScreenData& d, u32 like, u32 id, const std::vector<Link>& links)
{
    const u32 link0 = d.U32(like + kLinks[0]);
    const u32 at = d.CopyWidget(like, kLinksSize, id);
    const u32 n = static_cast<u32>(links.size()), list = d.Copies(link0, kLinkSize, n);
    for (u32 k = 0; k < n; ++k) {
        d.SetStr(list + kLinkSize * k + kLinkToken, links[k].token);
        d.Set(list + kLinkSize * k + kLinkText, links[k].text);
        d.Set(list + kLinkSize * k + kLinkName, links[k].name);
    }
    for (u32 f : kLinks)
        d.Set(at + f, list);
    d.Set(at + kLinkCount, n);
    return at;
}

// Locks the public match link while you're in an addon car. False if the links aren't laid out the way we expect.
bool LockPublicLink(ScreenData& d, Bundle& screen, u32 why)
{
    const std::string token = "TO_PUB_CNF", never = "\"Signals.False\"", entry = "\"Name\":\t1445540,";
    const u32 links = d.Widget(0, kOnlineLinks), list = d.U32(links + kLinks[0]);
    Resource* json = screen.Find(JsonId("EZLinkItems", kOnlineLinks));
    std::string text;
    if (!links || d.U32(links + kLinkCount) < 2 || d.Str(list + kLinkSize + kLinkToken) != token || !json || !JsonText(*json, text))
        return false;
    if (text.find("Rollouts." ADDON_PROPERTY) == std::string::npos) {
        const size_t first = text.find(never), second = first == std::string::npos ? first : text.find(never, first + 1);
        const size_t name = text.find(entry);
        if (second == std::string::npos || name == std::string::npos || second > name)
            return false;
        text.insert(name, Fmt("\"Description\":%u,", why));
        text.replace(second, never.size(), "\"Rollouts." ADDON_PROPERTY "\"");
        SetJsonText(*json, text);
    }
    d.Set(list + kLinkSize + kLinkText, why);
    return true;
}

const char* const kPaintPicture = "\"Name\":\t\"Image\",\n\t\t\t\"Path\":\t\"Widget.PAINTITEM.Paint[#].Image\"";

// Free roam's paint item. The one online also deals with what you've unlocked, so the new lists don't use that.
struct PaintItem {
    std::vector<std::pair<std::string, std::string>> properties;   // names and paths
    std::string enabled, speech, text;                             // text: its JSON
    std::vector<std::string> picks, highlights;                    // the strings of its callbacks

    // where to add to its JSON: after the one thing that picking a paint does, and where its properties start
    size_t CallbacksEnd() const
    {
        const size_t at = text.find("\"Callbacks\""), end = at == std::string::npos ? at : text.find('}', at);
        return end == std::string::npos || text.find("SelectPaintPackFromEasyDrive", at) > end ? std::string::npos : end + 1;
    }
    size_t PropertiesStart() const
    {
        const size_t at = text.find("\"ExposedProperties\""), start = at == std::string::npos ? at : text.find('[', at);
        return start == std::string::npos ? start : start + 1;
    }
    bool Load(const Bundle& freeRoam)   // false if it isn't laid out like the game's
    {
        const Resource *main = freeRoam.Find(ScreenRes(kFreeRoamScreen)), *json = freeRoam.Find(JsonId("PAINTITEM", kPaintItem));
        if (!main || !json || !JsonText(*json, text))
            return false;
        const ScreenData d(*main);
        const u32 item = d.Widget(kPaintGroup, kPaintItem), list = d.U32(item + kTypeProperties[0]),
                  count = d.U32(item + kTypeCallbackCount) >> 16;
        if (!item || d.Str(item + kWidgetName) != kPaintItems || !count || count > 16)
            return false;
        for (u32 k = 0; k < count; ++k)
            properties.push_back({d.Str(list + kPropertySize * k + kPropertyName), d.Str(list + kPropertySize * k + kPropertyPath)});
        enabled = d.Str(item + kTypeEnabled);
        speech = d.Str(item + kTypeSpeech);
        for (const u32 s : kCallbackStrings) {
            picks.push_back(d.Str(d.U32(item + kTypeCallback) + s));
            highlights.push_back(d.Str(d.U32(item + kTypeHighlight) + s));
        }
        return CallbacksEnd() != std::string::npos && PropertiesStart() != std::string::npos && text.find(kPaintPicture) != std::string::npos;
    }
};

// Makes an item type for another list out of free roam's paint item. like is the screen's. Picking one that has
// Autosculpt takes you to that page.
u32 NewItem(ScreenData& d, u32 like, u32 id, const PaintItem& paint, const ListPage& page)
{
    const u32 property0 = d.U32(like + kTypeProperties[0]);
    const u32 at = d.CopyWidget(like, kTypeSize, id);
    d.SetStr(at + kWidgetName, page.Items());
    d.SetStr(at + kTypeEnabled, paint.enabled);
    d.SetStr(at + kTypeSpeech, paint.speech);
    std::vector<std::pair<std::string, std::string>> texts;
    if (page.sculpts)
        texts.push_back({kCanSculpt, PerItem(page.sculpts)});
    for (const auto& [name, path] : paint.properties) {
        texts.push_back({name, page.With(path)});
        if (page.shares && name == kPicture)   // slider rows don't have a picture
            texts.back() = {kShare, PerItem(page.shares)};
    }
    const u32 n = static_cast<u32>(texts.size()), list = d.Copies(property0, kPropertySize, n);
    for (u32 k = 0; k < n; ++k) {
        d.SetStr(list + kPropertySize * k + kPropertyName, texts[k].first);
        d.SetStr(list + kPropertySize * k + kPropertyPath, texts[k].second);
    }
    for (u32 f : kTypeProperties)
        d.Set(at + f, list);
    d.Set(at + kTypeCallbackCount, n << 16 | (page.sculpts ? 2 : 1));
    for (u32 f : {kTypeCallback, kTypeHighlight}) {
        const u32 from = d.U32(like + f);
        const std::vector<std::string>& strings = f == kTypeCallback ? paint.picks : paint.highlights;
        const bool more = page.sculpts && f == kTypeCallback;
        const u32 c = d.Copies(from, kCallbackSize, more ? 2 : 1);
        for (size_t k = 0; k < strings.size(); ++k)
            d.SetStr(c + kCallbackStrings[k], strings[k]);
        if (more) {   // same as the items on the mod class page
            const u32 second = c + kCallbackSize;
            d.SetStr(second + kCallbackStrings[0], kToSculpt);
            d.SetStr(second + kCallbackStrings[1], kCanSculpt);
            d.SetStr(second + kCallbackStrings[2], "ExitTierVia");
            d.Set(second + kCallbackArgument, 2);   // the argument is the text itself
            d.Set(second + kCallbackDoes, 0);       // moves the state machine to another state
        }
        d.Set(at + f, c);
    }
    return at;
}

// HSM data (type 0x501): +0x0C records, +0x10 their count. The game finds them by id, one after another.
// A record (0x20): class, id, entry points, children, parameters, ?, name, then u8 counts of parameters, ?, entry
// points, children.
// An entry point (0x10): u64 name, u8 kind (1: start states), u8 count, pointer to starts.
// A start (0x10): u64 entry name, u32 state, u32 name.
// A child (0x10): state, transitions, count, name.
// A transition (0x18): u64 leave as, u64 token, u8 kind (0 nothing, 1 start states, 2 leave the parent), u8 count,
// pointer to starts.
// The loader goes through the records and adds the load address to every pointer it finds, so two of them can't share
// a table. Sharing names is fine.
constexpr u64 kStatesRes = 0x01000000000EF1E8ull;
constexpr u32 kHsmType = 0x501, kHsmRecords = 0x0C, kHsmCount = 0x10;
constexpr u32 kRecordSize = 0x20, kStartSize = 0x10, kChildSize = 0x10, kTransitionSize = 0x18, kParamSize = 0x10;
constexpr u32 kRecId = 0x04, kRecEntries = 0x08, kRecChildren = 0x0C, kRecParams = 0x10, kRecName = 0x18, kRecParamCount = 0x1C,
              kRecEntryCount = 0x1E, kRecChildCount = 0x1F;
constexpr u32 kFreeRoamMenu = 0x1151B5, kAllMods = 0x19551E, kModTypes = 0x195520, kPaintPage = 0x21BC61;
constexpr u32 kOnlineMenu = 0x160E86, kOnlineFirstPage = 0x19A158;   // the one for events only has locked links

class StateData {
public:
    explicit StateData(const Bytes& b) : out(b) {}
    u32 U32(u32 at) const { return at + 4ull <= out.size() ? RdU32(out, at) : 0; }
    u8 U8(u32 at) const { return at < out.size() ? out[at] : 0; }
    std::string Str(u32 at) const
    {
        const auto end = std::find(out.begin() + std::min<size_t>(at, out.size()), out.end(), 0);
        return std::string(out.begin() + std::min<size_t>(at, out.size()), end);
    }
    u32 Record(u32 id) const
    {
        for (u32 k = 0; k < U32(kHsmCount); ++k)
            if (U32(U32(kHsmRecords) + kRecordSize * k + kRecId) == id)
                return U32(kHsmRecords) + kRecordSize * k;
        return 0;
    }
    u32 Room(u32 n)
    {
        while (out.size() % 8)
            out.push_back(0);
        const u32 at = static_cast<u32>(out.size());
        out.resize(out.size() + n);
        return at;
    }
    u32 Copy(u32 from, u32 n)
    {
        const u32 at = Room(n);
        std::copy(out.begin() + from, out.begin() + from + n, out.begin() + at);
        return at;
    }
    u32 Text(const std::string& s)
    {
        const u32 at = Room(static_cast<u32>(s.size() + 1));
        std::copy(s.begin(), s.end(), out.begin() + at);
        return at;
    }
    void Set(u32 at, u32 v) { WrU32(out, at, v); }

    // Makes room for n bytes at a place and moves everything after it, including addresses. False if the data isn't
    // laid out the way the game's loader expects.
    bool Insert(u32 place, u32 n)
    {
        std::set<u32> fields;
        if (!Addresses(fields))
            return false;
        for (u32 f : fields)
            if (U32(f) >= place)
                Set(f, U32(f) + n);
        out.insert(out.begin() + place, n, 0);
        return true;
    }

    // adds a record for a page: a copy of another page's record that shows one of the screen's widget groups
    void NewPage(u32 at, u32 like, u32 id, u32 group, u32 name)
    {
        CopyRecord(at, like, id, name);
        const u32 params = U32(at + kRecParams);
        for (u32 k = 0; k < U8(at + kRecParamCount); ++k)
            if (RdU64(out, params + kParamSize * k) == PackName("GROUP"))
                Set(U32(params + kParamSize * k + 8), Text(Fmt("%u", group)));
    }
    // copies everything except the children
    void CopyRecord(u32 at, u32 like, u32 id, u32 name)
    {
        std::copy(out.begin() + like, out.begin() + like + kRecordSize, out.begin() + at);
        Set(at + kRecId, id);
        Set(at + kRecName, name);
        Set(at + kRecChildren, 0);
        out[at + kRecChildCount] = 0;
        const u32 n = U8(at + kRecParamCount), params = n ? Copy(U32(like + kRecParams), kParamSize * n) : 0;
        for (u32 k = 0; k < n; ++k) {
            const u32 p = params + kParamSize * k;
            Set(p + 8, Copy(U32(p + 8), 4 * RdU16(out, p + 14)));
        }
        Set(at + kRecParams, params);
        const u32 e = U8(at + kRecEntryCount), entries = Copy(U32(like + kRecEntries), kStartSize * e);
        for (u32 k = 0; k < e; ++k)
            Set(entries + kStartSize * k + 12, CopyStarts(U32(entries + kStartSize * k + 12), U8(entries + kStartSize * k + 9)));
        Set(at + kRecEntries, entries);
    }
    u32 CopyStarts(u32 from, u32 n) { return n ? Copy(from, kStartSize * n) : from; }

    Bytes out;

private:
    // Finds every address in the data by walking it the same way the game's loader does (0x42EA90). False if one
    // points outside the data or comes up twice.
    bool Addresses(std::set<u32>& fields) const
    {
        bool ok = true;
        auto address = [&](u32 field, bool optional = false) {
            const u32 to = U32(field);
            if (optional && !to)
                return 0u;
            ok = ok && field + 4ull <= out.size() && to < out.size() && fields.insert(field).second;
            return ok ? to : 0u;
        };
        std::function<void(u32, u32)> parameters = [&](u32 at, u32 count) {
            for (u32 k = 0; k < count && ok; ++k, at += kParamSize) {
                const u32 values = address(at + 8);
                const bool nested = ok && RdU16(out, at + 12) == 6;
                for (u32 v = 0, n = ok ? RdU16(out, at + 14) : 0; v < n && ok; ++v) {
                    const u32 to = address(values + (nested ? 8 : 4) * v);
                    if (nested && ok)
                        parameters(to, U32(values + 8 * v + 4) & 0xFFFF);
                }
            }
        };
        auto starts = [&](u32 at, u32 count) {
            for (u32 k = 0; k < count && ok; ++k)
                address(at + kStartSize * k + 12);
        };
        address(4);
        const u32 records = address(kHsmRecords);
        for (u32 k = 0; k < U32(kHsmCount) && ok; ++k) {
            const u32 at = records + kRecordSize * k;
            const u32 entries = address(at + kRecEntries, true), children = address(at + kRecChildren, true),
                      params = address(at + kRecParams, true);
            address(at + 0x14, true);
            address(at + kRecName);
            for (u32 e = 0; e < U8(at + kRecEntryCount) && ok; ++e)
                starts(address(entries + kStartSize * e + 12), U8(entries + kStartSize * e + 9));
            for (u32 c = 0; c < U8(at + kRecChildCount) && ok; ++c) {
                const u32 child = children + kChildSize * c, transitions = address(child + 4);
                address(child + 12);
                for (u32 t = 0; t < U32(child + 8) && ok; ++t)
                    starts(address(transitions + kTransitionSize * t + 20), U8(transitions + kTransitionSize * t + 17));
            }
            parameters(params, U8(at + kRecParamCount));
        }
        // two more tables, with 0x14 and 0x20 byte entries
        const u32 second = address(0x14);
        for (u32 k = 0; k < U32(0x18) && ok; ++k)
            for (u32 f : {4, 8, 16})
                address(second + 0x14 * k + f, true);
        const u32 third = address(0x1C);
        for (u32 k = 0; k < U32(0x20) && ok; ++k) {
            const u32 at = third + 0x20 * k;
            for (u32 f : {8, 12, 16})
                address(at + f);
            parameters(address(at + 20), U32(at + 24));
        }
        return ok;
    }
};

struct Transition {
    std::string token;
    u32 state;   // 0: leaves the state they're in, which then does what its parent has for the token
};

}  // namespace

u64 PackName(const std::string& s)
{
    static const std::string letters = " -/0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    u64 v = 0;
    for (size_t k = 0; k < 12; ++k)
        v = v * 40 + letters.find(k < s.size() ? s[k] : ' ');
    return v;
}

// The menu only shows pictures that are loaded, and the game only loads the ones for the car's paints. This makes it
// ask the plugin instead.
bool LoadListPictures(ScreenData& d, Bundle& screen)
{
    const std::string ids = "Rollouts.AvailablePaints", length = "Rollouts.NumAvailablePaints";
    const u32 widget = d.Widget(0, kPaintImages), source = widget ? d.U32(widget + kImageSources) : 0;
    Resource* json = screen.Find(JsonId("AvailablePaints", kPaintImages));
    std::string text;
    if (source && d.Str(source + kImageIds) == "Rollouts." PICTURES_PROPERTY)
        return true;   // it already does
    if (!source || d.U32(widget + kImageSourceCount) != 1 || d.Str(source + kImageIds) != ids || d.Str(source + kImageLength) != length ||
        !json || !JsonText(*json, text) || text.find(ids) == std::string::npos || text.find(length) == std::string::npos)
        return false;
    d.SetStr(source + kImageIds, "Rollouts." PICTURES_PROPERTY);
    d.SetStr(source + kImageLength, "Rollouts." PICTURE_COUNT_PROPERTY);
    Replace(text, ids, "Rollouts." PICTURES_PROPERTY);
    Replace(text, length, "Rollouts." PICTURE_COUNT_PROPERTY);
    SetJsonText(*json, text);
    return true;
}

bool AddCustomizePages(Bundle& screen, u32 number, const Bundle& freeRoam, const CustomizeTexts& texts, std::string* why)
{
    const bool online = number != kFreeRoamScreen;
    auto fail = [&](const char* what) {
        if (why)
            *why = ScreenFile(number) + " is laid out differently (" + what + ")";
        return false;
    };
    PaintItem paint;
    if (!paint.Load(freeRoam))
        return fail("paint item");
    Resource* main = screen.Find(ScreenRes(number));
    if (!main || main->impOff + 16ull * main->impCount != main->Block(0).size())
        return fail("main resource");
    ScreenData d(*main);
    const u32 paintGroup = online ? kOnlinePaintGroup : kPaintGroup;
    const u32 page = d.Group(paintGroup), tier = d.Widget(paintGroup, kPaintTier),
              item = d.Widget(paintGroup, online ? kOnlinePaintItem : kPaintItem), links = d.Widget(kModsGroup, kModsLinks);
    if (!page || !tier || !item || !links)
        return fail("paint page");
    if (online && !d.Widget(kOnlineFirstGroup, kOnlineFirstLinks))
        return fail("first page");
    for (u32 at : {page, tier, item, links, d.U32(tier + kTierSources[0]), d.U32(item + kTypeProperties[0]),
                   d.U32(item + kTypeCallback), d.U32(item + kTypeHighlight), d.U32(links + kLinks[0])})
        if (!d.IsInstance(at))
            return fail("page data");
    if (d.Str(tier + kTierToken) != "TO_PAINT" || d.Str(item + kWidgetName) != kPaintItems)
        return fail("page contents");
    std::string tierText;
    const Resource* tierJson = screen.Find(JsonId("EZTier", kPaintTier));
    if (!tierJson || !JsonText(*tierJson, tierText))
        return fail("page texts");
    if (tierText.find("\"TO_PAINT\"") == std::string::npos || tierText.find(Fmt("%u", kPaintText)) == std::string::npos)
        return fail("paint page text");
    struct NewPage {
        u32 group, tier, item, title;
        const char* token;
        ListPage list;
    };
    std::vector<NewPage> pages = {{kKitGroup, kKitTier, kKitItem, texts.bodykits, kToKits, kKitList}};
    std::set<u32> ours = {online ? kOnlineFirstGroup : kFirstGroup, kKitGroup, kSculptGroup, kBodyGroup, kTuneGroup, kStanceGroup, kSoundGroup, kNoteGroup};
    for (u32 k = 0; k < kPartKindCount; ++k) {
        const PartKind& p = kPartKinds[k];
        pages.push_back({PartGroup(k), PartGroup(k) + 1, PartGroup(k) + 2, texts.parts[k], p.token, {p.count, p.data, p.sculpts}});
        ours.insert(PartGroup(k));
    }
    pages.push_back({kSculptGroup, kSculptGroup + 1, kSculptGroup + 2, texts.sculpt, kToSculpt, kZoneList});
    pages.push_back({kStanceGroup, kStanceGroup + 1, kStanceGroup + 2, texts.stance, kToStance, kStanceList});
    pages.push_back({kSoundGroup, kSoundGroup + 1, kSoundGroup + 2, texts.sound, kToSound, kSoundList});
    pages.push_back({kNoteGroup, kNoteGroup + 1, kNoteGroup + 2, texts.note, kToNote, kNoteList});

    std::vector<u32> groups;
    for (u32 g : d.Groups())
        if (!ours.count(d.U32(g + kGroupId)))
            groups.push_back(g);
    const std::array<LinkPage, 3> linkPages = LinkPages(texts, online);
    for (const LinkPage& p : linkPages) {
        std::vector<Source> sources;
        for (const auto& s : p.Sources()) {
            const Link& l = p.list[s.first];
            sources.push_back({l.Active(), "Widget.EZTier." + l.item + "._length", "Widget.EZTier." + l.item, "LINKITEM", false});
        }
        const u32 newTier = NewTier(d, tier, p.tier, p.token, p.title, sources), newLinks = NewLinks(d, links, p.links, p.list);
        groups.push_back(d.NewGroup(page, p.group, {newTier, newLinks}));
    }
    // the lists and the sliders
    for (const NewPage& p : pages) {
        const u32 newTier = NewTier(d, tier, p.tier, p.token, p.title,
                                    {{"", std::string("Rollouts.") + p.list.count, "Signals.GetIntValue", p.list.Items(), true}});
        const u32 newItem = NewItem(d, item, p.item, paint, p.list);
        groups.push_back(d.NewGroup(page, p.group, {newTier, newItem}));
    }
    d.SetGroups(groups);
    if (!online && !LockPublicLink(d, screen, texts.noPublic))
        Log("  public matches don't get locked in an addon car, because this menu isn't laid out like the game's");
    if (!LoadListPictures(d, screen))
        Log("  the lists in Customize Car won't have pictures, because this menu isn't laid out like the game's");

    const Resource like = *tierJson;
    auto json = [&](const char* widget, u32 id, const std::string& text) {
        const u64 rid = JsonId(widget, id);
        Resource* r = screen.Find(rid);
        if (!r) {
            screen.res.push_back(like);
            r = &screen.res.back();
            r->id = rid;
        }
        SetJsonText(*r, text);
    };
    d.Finish(*main);   // has to happen before json, which moves the resources
    for (const LinkPage& p : linkPages) {
        json("EZTier", p.tier, LinkTierJson(p));
        json("EZLinkItems", p.links, LinksJson(p.list));
    }
    for (const NewPage& p : pages) {
        std::string text = p.list.With(tierText);
        Replace(text, "\"TO_PAINT\"", std::string("\"") + p.token + "\"");
        Replace(text, Fmt("%u", kPaintText), Fmt("%u", p.title));
        json("EZTier", p.tier, text);
        PaintItem made = paint;
        if (p.list.shares)
            Replace(made.text, kPaintPicture, Fmt("\"Name\":\"%s\",\"Path\":\"%s\"", kShare, PerItem(p.list.shares).c_str()));
        if (p.list.sculpts) {
            made.text.insert(made.PropertiesStart(), Fmt("{\"Name\":\"%s\",\"Path\":\"%s\"},", kCanSculpt, PerItem(p.list.sculpts).c_str()));
            made.text.insert(made.CallbacksEnd(), Fmt(",{\"Argument\":\"%s\",\"ArgumentType\":\"String\",\"CallbackType\":\"HsmTransition\","
                                                "\"EnabledProperty\":\"%s\",\"Name\":\"ExitTierVia\",\"NameType\":\"String\"}", kToSculpt, kCanSculpt));
        }
        json(p.list.Items(), p.item, p.list.With(made.text));
    }
    return std::all_of(std::begin(kSliderItems), std::end(kSliderItems), [&](const char* items) { return AddSliderRows(screen, items, why); });
}

bool AddCustomizeStates(Bundle& gameModes, std::string* why)
{
    auto fail = [&](const char* what) {
        if (why)
            *why = std::string("the menu's states are laid out differently (") + what + ")";
        return false;
    };
    Resource* r = gameModes.Find(kStatesRes);
    if (!r || r->type != kHsmType || r->impCount || r->Block(0).size() < 0x24)
        return fail("state machine");
    StateData d(r->Block(0));
    if (d.Record(kOnlineState))
        return true;   // there's already a copy of ours in it
    if (d.Record(kCustomizeState))
        return fail("pages of an older version");
    // Our records go after the game's. Copying the table somewhere else with more room would take 88 KB, and the game
    // doesn't have that much memory left for this file.
    constexpr u32 kNewRecords = 10 + kPartKindCount;
    const u32 count = d.U32(kHsmCount), state = d.U32(kHsmRecords) + kRecordSize * count;
    if (state > d.out.size() || !d.Insert(state, kNewRecords * kRecordSize))
        return fail("addresses");
    const u32 menu = d.Record(kFreeRoamMenu), all = d.Record(kAllMods), online = d.Record(kOnlineMenu);
    if (!menu || !all || !d.Record(kModClassState) || !d.Record(kModTypes) || !d.Record(kPaintPage))
        return fail("mod states");
    if (!online || !d.Record(kOnlineFirstPage) || d.U8(online + kRecEntryCount) != 1 || !d.U8(d.U32(online + kRecEntries) + 9))
        return fail("online menu");
    const u32 children = d.U32(all + kRecChildren), childCount = d.U8(all + kRecChildCount);
    std::map<u32, u32> child;   // state -> child entry
    for (u32 k = 0; k < childCount; ++k)
        child[d.U32(children + kChildSize * k)] = children + kChildSize * k;
    if (childCount != 3 || !child.count(kModClassState) || !child.count(kModTypes) || !child.count(kPaintPage) ||
        d.U8(all + kRecEntryCount) < 1 || RdU64(d.out, d.U32(all + kRecEntries)) != PackName("ENTER"))
        return fail("mod pages");

    // makes a menu go to another state everywhere it went to this one
    const auto redirect = [&](u32 record, u32 from, u32 to) {
        int moved = 0;
        const auto move = [&](u32 field) {
            if (d.U32(field) == from) {
                d.Set(field, to);
                ++moved;
            }
        };
        for (u32 k = 0; k < d.U8(record + kRecChildCount); ++k) {
            const u32 c = d.U32(record + kRecChildren) + kChildSize * k;
            move(c);
            for (u32 t = 0; t < d.U32(c + 8); ++t) {
                const u32 at = d.U32(c + 4) + kTransitionSize * t;
                for (u32 s = 0; s < (d.U8(at + 16) == 1 ? d.U8(at + 17) : 0u); ++s)
                    move(d.U32(at + 20) + kStartSize * s + 8);
            }
        }
        return moved >= 2;
    };
    // The intro and events use the same menu as free roam, but those keep the game's state.
    if (!redirect(menu, kAllMods, kCustomizeState))
        return fail("free roam menu");
    if (!redirect(online, kOnlineFirstPage, kOnlineState))
        return fail("online menu");

    struct NewState {
        u32 id, group, name;
        const char* token;
        u32 from;       // the page its link is on. 0: Autosculpt, which opens from any page that says so
        bool sculpts;
    };
    const u32 allName = d.Text("Activate Widget Group - Add-on Cars - Customize");
    std::vector<NewState> added = {{kFirstPageState, kFirstGroup, d.Text("Activate Widget Group - Add-on Cars - First Page"), kToFirst, 0, false},
                                   {kKitPageState, kKitGroup, d.Text("Activate Widget Group - Add-on Cars - Bodykits"), kToKits, kFirstPageState, true}};
    for (u32 k = 0; k < kPartKindCount; ++k)
        added.push_back({PartPageState(k), PartGroup(k), d.Text(Fmt("Activate Widget Group - Add-on Cars - %s", kPartKinds[k].section).c_str()),
                         kPartKinds[k].token, k < kFirstPageKinds ? kFirstPageState : kBodyPageState, true});
    added.push_back({kBodyPageState, kBodyGroup, d.Text("Activate Widget Group - Add-on Cars - Body Parts"), kToBody, kFirstPageState, false});
    added.push_back({kTunePageState, kTuneGroup, d.Text("Activate Widget Group - Add-on Cars - Tuning"), kToTune, kFirstPageState, false});
    added.push_back({kStancePageState, kStanceGroup, d.Text("Activate Widget Group - Add-on Cars - Stance"), kToStance, kTunePageState, false});
    added.push_back({kSoundPageState, kSoundGroup, d.Text("Activate Widget Group - Add-on Cars - Engine Sound"), kToSound, kTunePageState, false});
    added.push_back({kNotePageState, kNoteGroup, d.Text("Activate Widget Group - Add-on Cars - Exhaust Note"), kToNote, kTunePageState, false});
    added.push_back({kSculptPageState, kSculptGroup, d.Text("Activate Widget Group - Add-on Cars - Autosculpt"), kToSculpt, 0, false});
    d.CopyRecord(state, d.Record(kAllMods), kCustomizeState, allName);
    for (u32 k = 0; k < added.size(); ++k)
        d.NewPage(state + kRecordSize * (k + 1), d.Record(kPaintPage), added[k].id, added[k].group, added[k].name);

    // its children: the game's pages with a way back to the first page, plus the new ones
    struct Page {
        u32 state, name, like;   // like: the child entry it copies transitions from
        std::vector<Transition> more;
    };
    auto nameOf = [&](u32 id) { return d.U32(child[id] + 12); };
    std::vector<Page> pages = {
        {kModClassState, nameOf(kModClassState), child[kModClassState], {{kToFirst, kFirstPageState}}},
        {kModTypes, nameOf(kModTypes), child[kModTypes], {}},
        {kPaintPage, nameOf(kPaintPage), child[kPaintPage], {{kToFirst, kFirstPageState}}},
    };
    for (const NewState& p : added)
        pages.push_back({p.id, p.name, 0, {{kToFirst, kFirstPageState}}});
    Page* const ours = &pages[3];   // same order as in added
    ours[0].more = {{"TO_MOD", kModClassState}, {"TO_PAINT", kPaintPage}};
    ours[added.size() - 1].more.push_back({kToBody, kBodyPageState});
    for (size_t k = 1; k < added.size(); ++k) {   // from the page its link is on, and to Autosculpt and back
        const NewState& p = added[k];
        for (size_t j = 0; j < added.size(); ++j)
            if (p.from == added[j].id) {
                ours[j].more.push_back({p.token, p.id});
                if (j)
                    ours[k].more.push_back({added[j].token, added[j].id});
            }
        if (p.sculpts) {
            ours[k].more.push_back({kToSculpt, kSculptPageState});
            ours[added.size() - 1].more.push_back({p.token, p.id});
        }
    }
    const auto setChildren = [&](u32 record, const std::vector<Page>& list) {
        std::map<u32, u32> stateNames;
        for (const Page& p : list)
            stateNames[p.state] = p.name;
        const u32 table = d.Room(kChildSize * static_cast<u32>(list.size()));
        for (size_t k = 0; k < list.size(); ++k) {
            const Page& p = list[k];
            const u32 kept = p.like ? d.U32(p.like + 8) : 0, n = kept + static_cast<u32>(p.more.size());
            const u32 transitions = d.Room(kTransitionSize * n);
            for (u32 t = 0; t < n; ++t) {
                const u32 at = transitions + kTransitionSize * t;
                if (t < kept) {
                    const u32 from = d.U32(p.like + 4) + kTransitionSize * t;
                    std::copy(d.out.begin() + from, d.out.begin() + from + kTransitionSize, d.out.begin() + at);
                    const u32 starts = d.CopyStarts(d.U32(from + 20), d.U8(from + 17));
                    d.Set(at + 20, starts);
                    continue;
                }
                const Transition& m = p.more[t - kept];
                WrU64(d.out, at, PackName(m.state ? "EXITINVALID" : m.token));
                WrU64(d.out, at + 8, PackName(m.token));
                d.out[at + 16] = m.state ? 1 : 2;
                if (!m.state)
                    continue;
                const u32 start = d.Room(kStartSize);
                WrU64(d.out, start, PackName("ENTER"));
                d.Set(start + 8, m.state);
                d.Set(start + 12, stateNames[m.state]);
                d.out[at + 17] = 1;
                d.Set(at + 20, start);
            }
            const u32 c = table + kChildSize * static_cast<u32>(k);
            d.Set(c, p.state);
            d.Set(c + 4, transitions);
            d.Set(c + 8, n);
            d.Set(c + 12, p.name);
        }
        d.Set(record + kRecChildren, table);
        d.out[record + kRecChildCount] = static_cast<u8>(list.size());
    };
    setChildren(state, pages);

    // Online the same pages hang off the game's first page. They're all in one state, so its menu doesn't get more
    // children than any of the game's (31).
    std::vector<Page> onlinePages(pages.begin() + 3, pages.end());
    for (Page& p : onlinePages)
        p.more.erase(std::remove_if(p.more.begin(), p.more.end(), [](const Transition& t) {
            return t.token == kToFirst || t.state == kModClassState || t.state == kPaintPage;
        }), p.more.end());
    Page& firstPage = onlinePages.front();
    firstPage.state = kOnlineFirstPage;
    firstPage.name = d.U32(d.Record(kOnlineFirstPage) + kRecName);
    for (const char* token : {"TO_BASE", "TO_MODS", "TO_REVENGE", "TO_PAINT"})
        firstPage.more.push_back({token, 0});
    for (size_t k = 1; k < onlinePages.size(); ++k)
        onlinePages[k].more.push_back({kToOnlineFirst, kOnlineFirstPage});
    const u32 onlineState = state + kRecordSize * (kNewRecords - 1);
    d.CopyRecord(onlineState, online, kOnlineState, d.Text("Run Child - Add-on Cars - Customize Online"));
    const u32 entry = d.U32(onlineState + kRecEntries), start = d.U32(entry + 12);
    d.out[entry + 9] = 1;
    d.Set(start + 8, kOnlineFirstPage);
    d.Set(start + 12, firstPage.name);
    setChildren(onlineState, onlinePages);
    d.Set(kHsmCount, count + kNewRecords);
    while (d.out.size() % 16)
        d.out.push_back(0);
    r->SetBlock(0, std::move(d.out));
    return true;
}
