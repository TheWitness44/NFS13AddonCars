#include "genesys.hpp"

#include <algorithm>

GenSchemas::GenSchemas(const Bundle& b)
{
    for (const auto& r : b.res)
        if (r.type == 0x14)
            res_.emplace(r.id, &r);
}

static bool NameStart(u8 c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
static bool NameChar(u8 c) { return NameStart(c) || (c >= '0' && c <= '9') || c == '.' || c == ':'; }

const GenSchema* GenSchemas::Get(u64 id)
{
    auto c = cache_.find(id);
    if (c != cache_.end())
        return c->second.get();
    auto r = res_.find(id);
    if (r == res_.end()) {
        cache_[id] = nullptr;
        return nullptr;
    }
    const Bytes& body = r->second->Block(0);
    auto info = std::make_unique<GenSchema>();
    if (body.size() >= 0x24) {
        // the longest run of name characters is the class name
        size_t bestLen = 0, bestAt = 0;
        for (size_t i = 0; i < body.size();) {
            if (!NameStart(body[i])) {
                ++i;
                continue;
            }
            size_t j = i + 1;
            while (j < body.size() && NameChar(body[j]))
                ++j;
            if (j - i >= 3 && j - i > bestLen) {
                bestLen = j - i;
                bestAt = i;
            }
            i = j;
        }
        info->name = bestLen ? std::string(body.begin() + bestAt, body.begin() + bestAt + bestLen) : "?";
        const u32 nfields = (RdU32(body, 0) >> 16) & 0xFF;
        const u32 table = RdU32(body, 0x0C);
        info->size = RdU32(body, 0x18);
        std::unordered_map<u32, u64> typeAt;
        for (const auto& imp : r->second->Imports())
            typeAt[imp.patch & 0x7FFFFFFF] = imp.id;
        for (u32 i = 0; i < nfields; ++i) {
            const size_t at = table + 0x1C * static_cast<size_t>(i);
            if (at + 0x1C > body.size())
                break;
            GenField f;
            auto t = typeAt.find(static_cast<u32>(at));
            f.type = t == typeAt.end() ? 0 : t->second;
            f.typeHash = RdU32(body, at + 4);
            f.nameHash = RdU32(body, at + 12);
            f.size = RdU32(body, at + 16);
            f.offset = RdU32(body, at + 20);
            f.flags = RdU32(body, at + 24);
            info->fields.push_back(f);
        }
    } else {
        info->name = "?";
    }
    const GenSchema* out = info.get();
    cache_[id] = std::move(info);
    return out;
}

std::vector<GenInstance> GenInstances(const Resource& r, GenSchemas& schemas)
{
    std::vector<GenInstance> out;
    for (const auto& imp : r.Imports()) {
        const GenSchema* info = schemas.Get(imp.id);
        if (info && info->name != "?" && info->name.find('.') != std::string::npos)
            out.push_back({imp.patch & 0x7FFFFFFF, imp.id, info});
    }
    std::sort(out.begin(), out.end(), [](const GenInstance& a, const GenInstance& b) { return a.offset < b.offset; });
    return out;
}

void SetBody(Resource& r, Bytes body, const std::vector<Import>& imports)
{
    while (body.size() % 16)
        body.push_back(0);
    size_t at = body.size();
    r.impOff = static_cast<u32>(at);
    r.impCount = static_cast<u16>(imports.size());
    body.resize(at + 16 * imports.size());
    for (const Import& imp : imports) {
        WrU64(body, at, imp.id);
        WrU32(body, at + 8, imp.patch);
        WrU32(body, at + 12, imp.pad);
        at += 16;
    }
    r.SetBlock(0, std::move(body));
}

void SetGrownBody(Resource& r, Bytes body, const std::vector<std::pair<u64, u32>>& added)
{
    std::vector<Import> imports = r.Imports();
    for (const auto& [id, off] : added)
        imports.push_back({id, 0x80000000u | off, 0});
    SetBody(r, std::move(body), imports);
}
