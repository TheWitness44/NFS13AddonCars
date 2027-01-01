#include "memory.hpp"

#include <algorithm>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {
// NFS13.exe .data: 0x48-byte bank records {char name[32], u32 index, u32 parent, u32 main bytes,
// u32 graphics bytes, ...}; Root Bank first (parent -1), then the others in order (parent 0)
const size_t kRecord = 0x48;
const u32 kRootIndex = 0, kCarsIndex = 3, kSoundIndex = 4, kUiIndex = 5, kGameDataIndex = 6;
// the pools inside the banks have separate records, {char name[32], u32 index, u32 bank, ...}
const u32 kCarPool = 0x1F, kGameDataPool = 0x34, kTextPool = 0x2A, kMenuPool = 0x29, kSpeechPool = 0x25,
          kCarSoundPool = 0x23;
// the loader's work tables are sized for the biggest pool, and that one has 6612 slots (OWGraphics)
const u32 kMaxSlots = 6612;
const size_t kPoolMain = 0x38, kPoolGraphics = 0x3C, kPoolSlots = 0x5C, kPoolMainNodes = 0x5E, kPoolGraphicsNodes = 0x60;
// the heaps do too, {char name[32], u32 index, u32 bank, u32 bytes, u32 align}
const u32 kCarBehaviourHeap = 0x20;
const size_t kHeapBytes = 0x28;

struct Bank {
    char name[32];
    u32 index, parent, main, graphics;
};

// finds the record in the game's writable data that starts with this name and has this index and parent
u8* FindRecord(const char* name, u32 index, u32 parent)
{
    auto* base = reinterpret_cast<u8*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const size_t nameSize = std::strlen(name) + 1;
    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_WRITE) || !(sec->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA))
            continue;
        u8* p = base + sec->VirtualAddress;
        const size_t n = sec->Misc.VirtualSize;
        for (size_t at = 0; at + kRecord * (kGameDataIndex + 1) <= n; at += 4) {
            auto* r = reinterpret_cast<Bank*>(p + at);
            if (std::memcmp(r->name, name, nameSize) == 0 && r->index == index && r->parent == parent)
                return p + at;
        }
    }
    return nullptr;
}

// finds a bank near the Root bank by its place in the table. Null if it's not the table we expect
Bank* FindBank(Bank* root, const char* name, u32 index)
{
    auto* b = reinterpret_cast<Bank*>(reinterpret_cast<u8*>(root) + kRecord * index);
    return std::strcmp(b->name, name) == 0 && b->index == index && b->parent == kRootIndex ? b : nullptr;
}

Bank* FindRoot() { return reinterpret_cast<Bank*>(FindRecord("Root Bank", kRootIndex, 0xFFFFFFFFu)); }

u32 Align16(u32 n) { return (n + 15) & ~15u; }

// how much of its bank a pool uses for the tables of its resource slots and just as many main nodes (0x487700)
u32 TableBytes(u32 slots)
{
    u32 hash = 1;
    while (hash < 3 * slots)
        hash *= 2;
    return Align16(72 * slots) + Align16(slots) + 2 * Align16(2 * slots) + Align16(4 * slots) + 16 * hash + Align16(20 * slots);
}

// Raises a pool, the bank it's in and the Root bank by the same amount. 0 for slots or graphicsNodes leaves those
// alone.
std::string RaisePool(const char* name, u32 index, const char* bankName, u32 bankIndex, u32 mainMB, u32 slots = 0,
                      u32 graphicsNodes = 0)
{
    Bank* root = FindRoot();
    Bank* bank = root ? FindBank(root, bankName, bankIndex) : nullptr;
    u8* pool = FindRecord(name, index, bankIndex);
    if (!bank || !pool)
        return "not found, left as it is";
    u32& main = *reinterpret_cast<u32*>(pool + kPoolMain);
    u16& slotCount = *reinterpret_cast<u16*>(pool + kPoolSlots);
    u16& nodeCount = *reinterpret_cast<u16*>(pool + kPoolMainNodes);
    u16& graphicsCount = *reinterpret_cast<u16*>(pool + kPoolGraphicsNodes);
    const u32 m0 = main, m = std::max<u32>(m0, mainMB << 20), s0 = slotCount;
    u32 add = m - m0;
    main = m;
    // one node per slot, same as the game's record
    if (slots > s0 && slots <= kMaxSlots && nodeCount == s0) {
        add += (TableBytes(slots) - TableBytes(s0) + 1023) & ~1023u;
        slotCount = nodeCount = static_cast<u16>(slots);
    }
    if (graphicsNodes > graphicsCount && graphicsNodes <= kMaxSlots) {
        add += (Align16(20 * graphicsNodes) - Align16(20 * graphicsCount) + 1023) & ~1023u;
        graphicsCount = static_cast<u16>(graphicsNodes);
    }
    bank->main += add;
    root->main += add;
    std::string line = Fmt("%u -> %u KB", m0 >> 10, m >> 10);
    if (slots)
        line += Fmt(" and %u -> %u resources", s0, static_cast<u32>(slotCount));
    return line;
}
}  // namespace

std::string RaiseCarMemory(u32 graphicsMB, u32 mainMB)
{
    Bank* root = FindRoot();
    Bank* cars = root ? FindBank(root, "Cars", kCarsIndex) : nullptr;
    u8* pool = cars ? FindRecord("CarPool", kCarPool, kCarsIndex) : nullptr;
    if (!pool)
        return "car memory: couldn't find the game's memory map, so it didn't get raised";
    // Rims from other cars add about 20 resources per set to every car file. That takes a stock car from 200 to 400,
    // and the game has room for about 12 of those on the road at once.
    const std::string room = RaisePool("CarPool", kCarPool, "Cars", kCarsIndex, 8, 6600, 5300);
    const u32 g0 = cars->graphics, m0 = cars->main;
    const u32 g = graphicsMB ? std::max<u32>(g0, graphicsMB << 20) : g0;
    const u32 m = mainMB ? std::max<u32>(m0, mainMB << 20) : m0;
    if (g == g0 && m == m0)
        return Fmt("car memory: %s, %u KB graphics, %u KB main", room.c_str(), g0 >> 10, m0 >> 10);
    // the Root bank is the total budget for all the others, so it has to grow by the same amount
    root->graphics += g - g0;
    root->main += m - m0;
    cars->graphics = g;
    cars->main = m;
    // the bank is only a budget, and the pool that car files load into has a separate size
    *reinterpret_cast<u32*>(pool + kPoolGraphics) += g - g0;
    *reinterpret_cast<u32*>(pool + kPoolMain) += m - m0;
    return Fmt("car memory: %s, graphics %u -> %u KB, main %u -> %u KB (bank, car pool and root bank)", room.c_str(), g0 >> 10,
               g >> 10, m0 >> 10, m >> 10);
}

std::string RaiseSharedMemory(u32 rulesMB, u32 textMB, u32 rulesResources)
{
    return "rules and menu memory: " + RaisePool("GameData", kGameDataPool, "GameData", kGameDataIndex, rulesMB, rulesResources) +
           ", text memory: " + RaisePool("UI_Language_Data", kTextPool, "UI", kUiIndex, textMB);
}

std::string RaiseMenuMemory(u32 mainMB, u32 resources, u32 pictures)
{
    return "menu memory: " + RaisePool("UI_Streaming_FLAPT", kMenuPool, "UI", kUiIndex, mainMB, resources, pictures);
}

std::string RaiseSpeechMemory(u32 mainMB, u32 resources)
{
    return "police radio memory: " + RaisePool("Speech", kSpeechPool, "Sound", kSoundIndex, mainMB, resources);
}

std::string RaiseCarSoundMemory(u32 mainMB, u32 resources)
{
    return "engine sound memory: " + RaisePool("Sound Vehicles", kCarSoundPool, "Sound", kSoundIndex, mainMB, resources);
}

std::string RaiseCarBehaviourMemory(u32 addKB)
{
    Bank* root = FindRoot();
    Bank* cars = root ? FindBank(root, "Cars", kCarsIndex) : nullptr;
    u8* heap = cars ? FindRecord("Cars Behaviour Allocator", kCarBehaviourHeap, kCarsIndex) : nullptr;
    if (!heap)
        return "";
    u32& bytes = *reinterpret_cast<u32*>(heap + kHeapBytes);
    const u32 was = bytes;
    bytes += addKB << 10;
    cars->main += addKB << 10;
    root->main += addKB << 10;
    return Fmt("car behaviour memory: %u -> %u KB", was >> 10, bytes >> 10);
}
