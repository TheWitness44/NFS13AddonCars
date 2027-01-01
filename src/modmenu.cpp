#include "modmenu.hpp"

#include <algorithm>
#include <unordered_map>

const char* const kModMenuScreens[] = {
    "UI\\SCREENS2\\371621.BNDL",  "UI\\SCREENS2\\371670.BNDL",  "UI\\SCREENS2\\371678.BNDL",
    "UI\\SCREENS2\\371720.BNDL",  "UI\\SCREENS2\\371725.BNDL",  "UI\\SCREENS2\\604153.BNDL",
    "UI\\SCREENS2\\1019407.BNDL", "UI\\SCREENS2\\1019814.BNDL", "UI\\SCREENS2\\1560359.BNDL",
    "UI\\SCREENS2\\2173025.BNDL", "UI\\SCREENS2\\2210073.BNDL",
};
const size_t kModMenuScreenCount = sizeof(kModMenuScreens) / sizeof(kModMenuScreens[0]);

namespace {

// Genesys Widget_EastDriveRpcItemList: +0x44 entries, +0x48 u16 count. An entry (0x28): +0x0C HsmExitPoint and +0x14
// Rpc strings {offset from the field, length with the 0}, +0x1C id, +0x20 name string id, +0x24 speech command.
// The same menu is also in a JSON resource (type 0x70: u32 text length, the text, a 0, padding to 16), and that's the
// one the screen's bindings read.
constexpr u32 kListEntries = 0x44, kListCount = 0x48, kEntry = 0x28, kEntryExit = 0x0C, kEntryRpc = 0x14,
              kEntryName = 0x20;
constexpr u32 kJsonType = 0x70;

std::string StringAt(const Bytes& b, u32 field)
{
    if (field + 8ull > b.size())
        return {};
    const u32 off = RdU32(b, field), len = RdU32(b, field + 4);
    if (!len || field + static_cast<u64>(off) + len > b.size())
        return {};
    return std::string(reinterpret_cast<const char*>(b.data() + field + off), len - 1);
}

std::string Quoted(const std::string& key, const std::string& value) { return "\"" + key + "\":\t\"" + value + "\""; }

// how many of the classes are in the text: all (nothing to do), none (add them), or some (-1, which shouldn't happen)
int ClassesPresent(const std::string& t, const std::vector<MenuClass>& classes)
{
    size_t n = 0;
    for (const auto& c : classes)
        n += t.find(Quoted("Rpc", c.rpc)) != std::string::npos;
    return n == classes.size() ? 1 : n == 0 ? 0 : -1;
}

// 1 changed it, 0 nothing to do, -1 unexpected layout
int PatchEntriesJson(std::string& t, const std::vector<MenuClass>& classes)
{
    const size_t at = t.find(Quoted("Rpc", "POWERTRAIN"));
    if (at == std::string::npos)
        return 0;
    const int present = ClassesPresent(t, classes);
    if (present != 0)
        return present > 0 ? 0 : -1;
    const size_t close = t.find('}', at);
    if (close == std::string::npos)
        return -1;
    std::string add;
    for (const auto& c : classes)
        add += Fmt(",\n\t\t\n\t\t{\n\t\t\t\"HsmExitPoint\":\t\"\",\n\t\t\t\"Name\":\t%u,\n\t\t\t\"Rpc\":\t\"%s\",\n\t\t\t"
                   "\"SpeechCommand\":\t\"%s\"\n\t\t}",
                   c.nameId, c.rpc.c_str(), c.speech.c_str());
    t.insert(close + 1, add);
    return 1;
}

// the mod type screen has a fixed length for the class list: 6 (index 0 isn't used, then classes 1-5)
int PatchClassLengthJson(std::string& t, size_t added)
{
    const size_t src = t.find("\"source\":\t\"RolloutUpgrades.CurrentVehicle.Class\"");
    if (src == std::string::npos)
        return 0;
    const std::string key = "\"length\":\t\"";
    const size_t len = t.rfind(key, src);
    if (len == std::string::npos || src - len > 80)
        return -1;
    const size_t digit = len + key.size(), end = t.find('"', digit);
    if (end == std::string::npos || end - digit > 2)
        return -1;
    const std::string want = std::to_string(6 + added), now = t.substr(digit, end - digit);
    if (now == want)
        return 0;
    if (now != "6")
        return -1;
    t.replace(digit, end - digit, want);
    return 1;
}

// The compiled list. We add a new array after the data with the five entries, the new ones and all their strings,
// plus an import for each entry. The old array stays there unused.
int PatchGenesys(Resource& r, const std::vector<MenuClass>& classes)
{
    const Bytes& body = r.Block(0);
    if (body.empty() || r.impOff + 16ull * r.impCount != body.size())
        return 0;
    const auto imps = r.Imports();
    std::unordered_map<u32, u64> schemaAt;
    for (const auto& imp : imps)
        schemaAt[imp.patch & 0x7FFFFFFF] = imp.id;
    for (const auto& [list, schema] : schemaAt) {
        if (list + kListCount + 2ull > r.impOff)
            continue;
        const u32 ptr = RdU32(body, list + kListEntries);
        const u16 count = RdU16(body, list + kListCount);
        const u32 total = 5 + static_cast<u32>(classes.size());
        if ((count != 5 && count != total) || ptr + static_cast<u64>(kEntry) * count > r.impOff)
            continue;
        const auto entrySchema = schemaAt.find(ptr);
        if (entrySchema == schemaAt.end() || StringAt(body, ptr + kEntryRpc) != "TYRES" ||
            StringAt(body, ptr + 4 * kEntry + kEntryRpc) != "POWERTRAIN")
            continue;
        if (count == total) {
            for (u32 k = 5; k < total; ++k)
                if (StringAt(body, ptr + k * kEntry + kEntryRpc) != classes[k - 5].rpc)
                    return -1;
            return 0;
        }

        Bytes out(body.begin(), body.begin() + r.impOff);
        while (out.size() % 16)
            out.push_back(0);
        const u32 start = static_cast<u32>(out.size());
        for (u32 k = 0; k < total; ++k) {
            const u32 from = ptr + kEntry * (k < 5 ? k : 4);   // new ones start as a copy of TRANSMISSION
            out.insert(out.end(), body.begin() + from, body.begin() + from + kEntry);
            if (k >= 5)
                WrU32(out, start + k * kEntry + kEntryName, classes[k - 5].nameId);
        }
        for (u32 k = 0; k < total; ++k)
            for (u32 f : {kEntryExit, kEntryRpc}) {
                const std::string s = k < 5 ? StringAt(body, ptr + kEntry * k + f) : f == kEntryRpc ? classes[k - 5].rpc : std::string();
                const u32 field = start + kEntry * k + f, at = static_cast<u32>(out.size());
                out.insert(out.end(), s.begin(), s.end());
                out.push_back(0);
                WrU32(out, field, at - field);
                WrU32(out, field + 4, static_cast<u32>(s.size() + 1));
            }
        WrU32(out, list + kListEntries, start);
        WrU16(out, list + kListCount, static_cast<u16>(total));
        while (out.size() % 16)
            out.push_back(0);
        const u32 impOff = static_cast<u32>(out.size());
        out.resize(out.size() + 16 * (imps.size() + total));
        size_t at = impOff;
        for (const auto& imp : imps) {
            WrU64(out, at, imp.id);
            WrU32(out, at + 8, imp.patch);
            WrU32(out, at + 12, imp.pad);
            at += 16;
        }
        for (u32 k = 0; k < total; ++k) {
            WrU64(out, at, entrySchema->second);
            WrU32(out, at + 8, 0x80000000u | (start + kEntry * k));
            WrU32(out, at + 12, 0);
            at += 16;
        }
        r.impOff = impOff;
        r.impCount = static_cast<u16>(imps.size() + total);
        r.SetBlock(0, std::move(out));
        return 1;
    }
    return 0;
}

}  // namespace

bool JsonText(const Resource& r, std::string& text)
{
    const Bytes& b = r.Block(0);
    if (b.size() < 5)
        return false;
    const u32 n = RdU32(b, 0);
    if (4ull + n > b.size())
        return false;
    text.assign(reinterpret_cast<const char*>(b.data()) + 4, n);
    return true;
}

void SetJsonText(Resource& r, const std::string& text)
{
    Bytes b(4 + text.size() + 1, 0);
    WrU32(b, 0, static_cast<u32>(text.size()));
    std::memcpy(b.data() + 4, text.data(), text.size());
    while (b.size() % 16)
        b.push_back(0);
    r.SetBlock(0, std::move(b));
}

bool AddModClasses(Bundle& b, const std::vector<MenuClass>& classes, bool& changed, std::string* why)
{
    changed = false;
    if (classes.empty())
        return true;
    bool entries = false, length = false, compiled = false;
    for (Resource& r : b.res) {
        int done = 0;
        if (r.type == kJsonType) {
            std::string t;
            if (!JsonText(r, t))
                continue;
            const bool hasEntries = t.find("\"Rpc\":\t\"POWERTRAIN\"") != std::string::npos;
            const bool hasLength = t.find("\"source\":\t\"RolloutUpgrades.CurrentVehicle.Class\"") != std::string::npos;
            int a = PatchEntriesJson(t, classes), c = PatchClassLengthJson(t, classes.size());
            if (a < 0 || c < 0) {
                if (why)
                    *why = Fmt("menu text %016llx is laid out differently", static_cast<unsigned long long>(r.id));
                return false;
            }
            entries = entries || hasEntries;
            length = length || hasLength;
            if (a > 0 || c > 0) {
                SetJsonText(r, t);
                done = 1;
            }
        } else {
            done = PatchGenesys(r, classes);
            if (done < 0) {
                if (why)
                    *why = Fmt("menu data %016llx is laid out differently", static_cast<unsigned long long>(r.id));
                return false;
            }
            const Bytes& body = r.Block(0);
            const std::string marker = "POWERTRAIN";
            compiled = compiled || done > 0 ||
                       std::search(body.begin(), body.end(), marker.begin(), marker.end()) != body.end();
        }
        changed = changed || done > 0;
    }
    if (changed && !(entries && length && compiled)) {
        if (why)
            *why = "only part of the menu was found";
        changed = false;
        return false;
    }
    return true;
}
