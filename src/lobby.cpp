#include "lobby.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstring>

LobbyCalls Lobby;

namespace {

constexpr u32 kGame = 27168, kPlayers = 28816 + 8, kPlayerCount = 12, kPlayerSize = 1632, kPlayerNumber = 368;
constexpr u32 kAttributes = 0x24, kAttributeSize = 24, kAttributeValue = 12;   // of a player: table, first, end
constexpr u32 kSetAttributes = 51, kText = 2, kDone = 2, kRequestState = 2;
constexpr u32 kMostAttributes = 100, kCarsInOne = 2, kBuildAttributes = 20;
constexpr DWORD kRetry = 5000, kSettle = 8000;   // ms
constexpr u32 kMostTries = 20;   // for the same attributes

struct Mine {
    std::string name, value;
};
std::vector<Mine> g_mine;          // the cars first, with 8 digits for each number, then the build
size_t g_carAttributes = 0;
Told g_told = Told::No;
u32 g_request[32];                 // the game's record of the message we're sending
bool g_sending = false;
u32 g_tries = 0;
size_t g_sentFrom = 0;             // the first attribute in the last message
DWORD g_sentAt = 0, g_changedAt = 0;
std::set<const u8*> g_seen;

template <class T> T At(const void* base, u32 off) { return *reinterpret_cast<const T*>(static_cast<const u8*>(base) + off); }

// 15 letters at most
std::string NameOf(size_t k) { return Fmt("ADDONCARS%02u", static_cast<u32>(k)); }
std::string BuildName(size_t k) { return Fmt("ADDONBUILD%02u", static_cast<u32>(k)); }

// calls use(player, number) for everybody in the lobby
template <class Use> void EachPlayer(const u8* session, Use use)
{
    for (u32 k = 0; k < kPlayerCount; ++k) {
        const u8* slot = session + kPlayers + kPlayerSize * k;
        if (const u8* player = At<const u8*>(slot, 0))
            use(player, At<u32>(slot, kPlayerNumber));
    }
}

const char* Attribute(const u8* player, const std::string& name)
{
    if (At<void*>(player, kAttributes) != Lobby.attributeTable)
        return nullptr;
    const u8 *a = At<const u8*>(player, kAttributes + 4), *end = At<const u8*>(player, kAttributes + 8);
    for (; a && a + kAttributeSize <= end; a += kAttributeSize)
        if (const char* key = At<const char*>(a, 0); key && name == key)
            return At<const char*>(a, kAttributeValue);
    return nullptr;
}

bool Has(const u8* player, u32 car)
{
    const std::string wanted = Fmt("%08X", car);
    for (u32 k = 0; k < kMostAttributes; ++k) {
        const char* value = Attribute(player, NameOf(k));
        if (!value)
            return false;
        for (size_t n = std::strlen(value), at = 0; at + wanted.size() <= n; at += wanted.size())
            if (!wanted.compare(0, wanted.size(), value + at, wanted.size()))
                return true;
    }
    return false;
}

void __cdecl Ignore(void*, void*) {}

// sends whatever our player doesn't have set yet
void Tell(const u8* me, u32 player)
{
    const auto missing = [&](size_t k) {
        const char* now = Attribute(me, g_mine[k].name);
        return !now || g_mine[k].value != now;
    };
    size_t first = 0;
    while (first < g_mine.size() && !missing(first))
        ++first;
    if (first != g_sentFrom)
        g_tries = 0;
    g_told = first == g_mine.size() ? Told::Yes : g_tries == kMostTries ? Told::GaveUp : Told::No;
    if (g_told != Told::No || (g_tries && GetTickCount() - g_sentAt < kRetry))
        return;
    LobbyMessage m = {kSetAttributes};
    for (size_t k = first; k < g_mine.size() && m.count < kLobbyAttributes; ++k) {
        if (!missing(k))
            continue;
        auto& a = m.attributes[m.count++];
        std::strcpy(a.value, g_mine[k].value.c_str());
        std::strcpy(a.name, g_mine[k].name.c_str());
        a.kind = kText;
    }
    m.player = player;
    Lobby.reset(g_request, nullptr);
    m.request = g_request[0] = (*Lobby.nextRequest)++;
    g_sending = Lobby.send(g_request, nullptr, &m, sizeof m, reinterpret_cast<void*>(&Ignore), nullptr);
    g_sentAt = GetTickCount();
    g_sentFrom = first;
    ++g_tries;
}

}  // namespace

void StartLobby(const std::set<u32>& cars)
{
    g_mine.clear();
    u32 k = 0;
    for (const u32 car : cars) {
        if (k / kCarsInOne == kMostAttributes)
            break;
        if (k++ % kCarsInOne == 0)
            g_mine.push_back({NameOf(g_mine.size()), ""});
        g_mine.back().value += Fmt("%08X", car);
    }
    g_carAttributes = g_mine.size();
}

void SetLobbyBuild(const std::string& text)
{
    constexpr size_t kPiece = sizeof(LobbyMessage{}.attributes[0].value) - 1;
    std::vector<Mine> all(g_mine.begin(), g_mine.begin() + g_carAttributes);
    for (size_t k = 0; k < kBuildAttributes && k * kPiece < text.size(); ++k) {
        all.push_back({BuildName(k), text.substr(k * kPiece, kPiece)});
        // The lobby cuts a longer value to the length of the last one, so they're all full. ReadBuild skips the rest.
        all.back().value.resize(kPiece, 'A');
    }
    const auto same = [](const Mine& a, const Mine& b) { return a.name == b.name && a.value == b.value; };
    if (std::equal(all.begin(), all.end(), g_mine.begin(), g_mine.end(), same))
        return;
    g_mine = std::move(all);
    g_tries = 0;
    g_told = Told::No;
}

bool InLobby(const u8* session) { return session && At<void*>(session, kGame); }

void UpdateLobby(u8* session, u32 player)
{
    if (g_sending) {
        Lobby.poll(g_request, nullptr);
        g_sending = g_request[kRequestState] != kDone && GetTickCount() - g_sentAt < kRetry;
    }
    std::set<const u8*> here;
    const u8* me = nullptr;
    if (InLobby(session))
        EachPlayer(session, [&](const u8* p, u32 number) {
            here.insert(p);
            if (number == player)
                me = p;
        });
    if (here != g_seen) {
        if (here.empty()) {
            g_tries = 0;
            g_told = Told::No;
        }
        g_seen = std::move(here);
        g_changedAt = GetTickCount();
    }
    if (me && !g_sending)
        Tell(me, player);
}

bool LobbyHas(const u8* session, u32 player, u32 car)
{
    bool all = true;
    if (InLobby(session))
        EachPlayer(session, [&](const u8* p, u32 number) { all = all && (number == player || Has(p, car)); });
    return all;
}

std::string LobbyBuild(const u8* session, u32 player)
{
    std::string text;
    if (InLobby(session))
        EachPlayer(session, [&](const u8* p, u32 number) {
            const char* piece = nullptr;
            for (u32 k = 0; number == player && k < kBuildAttributes && (piece = Attribute(p, BuildName(k))) != nullptr; ++k)
                text += piece;
        });
    return text;
}

Told LobbyTold() { return g_told; }

bool LobbySettles() { return GetTickCount() - g_changedAt < kSettle; }
