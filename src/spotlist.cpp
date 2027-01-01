#include "spotlist.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// addresses for NFS13.exe 1.5, image base 0x400000
namespace {
constexpr u32 kImageBase = 0x400000;
// HSMCARSWAPLO (made by 0x77F790, vtable 0xFDB4C8). The list starts at +0x50 with 0xA0 bytes per spot, and the
// members after it are at +0x73F0..+0x74CC. Some code counts from the start of the list instead, so 0x50 less.
// 0x77F79C asks for the object's 0x74D0 bytes.
constexpr u32 kShift = 0xA0 * (kMostSpots - kStockSpots);
constexpr u32 kCountSite = 0x7426A8;    // an instruction's offset to the number of spots
constexpr u32 kSitesCrc = 0x6F6B8A1B;   // of every site's address and the number that's there

// every place in the code with an offset to a member after the list, or the object's size
const u32 kSites[] = {
    0x73B6AB, 0x73B952, 0x73B95B, 0x7425D5, 0x7425DF, 0x7425E7, 0x74260B, 0x74261B, 0x742626, 0x742646, 0x742651, 0x74265C,
    0x7426A8, 0x7426CC, 0x7426E4, 0x7426FC, 0x747AB5, 0x747ABB, 0x747AC1, 0x747ACD, 0x747AD3, 0x747ADC, 0x747AE2, 0x747AEC,
    0x747AF3, 0x747AF9, 0x747AFF, 0x747B05, 0x747B0B, 0x747B18, 0x747B1F, 0x747B26, 0x747B2C, 0x747B63, 0x747C63, 0x747C72,
    0x747D73, 0x747D79, 0x747D7F, 0x747D93, 0x747DF3, 0x747E53, 0x753C36, 0x758BA9, 0x758BAF, 0x758BB5, 0x758BBB, 0x758BC5,
    0x758BCB, 0x758BD1, 0x758BD8, 0x758C33, 0x758C5B, 0x758C89, 0x758F5C, 0x758F62, 0x758F74, 0x758F84, 0x758F8F, 0x75901F,
    0x759029, 0x759031, 0x759045, 0x759050, 0x7590A8, 0x7590B2, 0x7590BA, 0x7590EE, 0x75910D, 0x759117, 0x759130, 0x75915D,
    0x75919D, 0x7591C9, 0x7591F0, 0x759246, 0x7592A8, 0x7592DC, 0x759361, 0x759456, 0x75D566, 0x75D59A, 0x75D61A, 0x75D687,
    0x75D6AD, 0x75D6B3, 0x75D6BF, 0x75D6CF, 0x75D6D8, 0x75D7D8, 0x75D7E5, 0x75D7EC, 0x75D80E, 0x75D8AB, 0x75D8B9, 0x75F3C1,
    0x75F3F1, 0x75F3F7, 0x75F400, 0x75F40A, 0x75F411, 0x75F41C, 0x75F426, 0x75F42C, 0x75F432, 0x75F438, 0x75F440, 0x75F47C,
    0x75F482, 0x75F4A5, 0x75F4B8, 0x7616E0, 0x761740, 0x761779, 0x76177F, 0x7617FA, 0x761801, 0x76180C, 0x761859, 0x761860,
    0x761866, 0x76198D, 0x761A42, 0x761A4F, 0x761A58, 0x761A64, 0x761A6B, 0x761A71, 0x761A77, 0x761A7D, 0x761A83, 0x761A89,
    0x761A92, 0x761AA8, 0x761AC5, 0x761B60, 0x761B70, 0x761B82, 0x761BB7, 0x761C59, 0x761C62, 0x761C6B, 0x761C77, 0x761C7E,
    0x761C84, 0x761C8A, 0x761C94, 0x761C9A, 0x761CA0, 0x761CA9, 0x761CC0, 0x761CEA, 0x761D1D, 0x761D24, 0x761D45, 0x761D4E,
    0x761D54, 0x761D82, 0x761DC4, 0x761DD1, 0x761DD8, 0x761DDE, 0x761DE8, 0x761DFA, 0x761E06, 0x761E1A, 0x761E75, 0x761E95,
    0x761EAF, 0x761EC6, 0x761EE8, 0x761EF5, 0x761F15, 0x761F46, 0x761F55, 0x761F83, 0x761FA1, 0x761FD2, 0x761FF9, 0x76205B,
    0x7620AA, 0x7620E2, 0x7620ED, 0x7620F8, 0x762103, 0x76212C, 0x762144, 0x762164, 0x7621BD, 0x7621F6, 0x762211, 0x762226,
    0x762250, 0x7622EF, 0x76230D, 0x76231A, 0x762355, 0x762394, 0x76245F, 0x7624A0, 0x7624E6, 0x762527, 0x762547, 0x762552,
    0x76256E, 0x762574, 0x7625B0, 0x7625B7, 0x7625C1, 0x7625CA, 0x76260E, 0x762619, 0x766322, 0x766332, 0x766341, 0x766352,
    0x768572, 0x768586, 0x7685A2, 0x7685B6, 0x769FF7, 0x76A00B, 0x76A027, 0x76A03B, 0x77F79D,
};

// The car module (0x58DC90) makes one of these for each of its 16 cars. This is the size it asks for and the size it
// writes down.
const u32 kLocatorSites[] = {0x58E36B, 0x58E379};
constexpr u32 kLocatorBytes = 0xC00, kMoreLocatorBytes = 0x2000;

u8* At(u32 va) { return reinterpret_cast<u8*>(GetModuleHandleW(nullptr)) + (va - kImageBase); }

u32 Read(u32 va)
{
    u32 v;
    std::memcpy(&v, At(va), 4);
    return v;
}

// whether an address is inside the running program
bool Inside(u32 va)
{
    auto* base = reinterpret_cast<u8*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return va - kImageBase + 4 <= nt->OptionalHeader.SizeOfImage;
}

// adds the same amount to all of the numbers, or doesn't change any of them
template <size_t N> bool AddToAll(const u32 (&sites)[N], u32 by)
{
    DWORD old[N];
    size_t open = 0;
    while (open < N && VirtualProtect(At(sites[open]), 4, PAGE_EXECUTE_READWRITE, &old[open]))
        ++open;
    const bool all = open == N;
    for (size_t k = 0; all && k < N; ++k) {
        const u32 v = Read(sites[k]) + by;
        std::memcpy(At(sites[k]), &v, 4);
    }
    DWORD was;
    while (open-- > 0)   // goes backwards, because the first site on a page has the page's original protection
        VirtualProtect(At(sites[open]), 4, old[open], &was);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    return all;
}

// whether the numbers at the sites are the game's, with this much added to each one
bool SpotSitesAre(u32 added)
{
    Bytes b;
    for (const u32 va : kSites) {
        const u32 pair[2] = {va, Read(va) - added};
        b.insert(b.end(), reinterpret_cast<const u8*>(pair), reinterpret_cast<const u8*>(pair + 2));
    }
    return Crc32(b.data(), b.size()) == kSitesCrc;
}
}  // namespace

int GrowSpotList()
{
    if (!Inside(kSites[std::size(kSites) - 1]))
        return kStockSpots;
    return SpotSitesAre(kShift) || (SpotSitesAre(0) && AddToAll(kSites, kShift)) ? kMostSpots : kStockSpots;
}

u32 SpotCountOffset() { return Read(kCountSite); }

bool GrowCarLocators()
{
    if (!Inside(kLocatorSites[1]))
        return false;
    const u32 size = Read(kLocatorSites[0]);
    if (size != Read(kLocatorSites[1]))
        return false;
    return size == kMoreLocatorBytes || (size == kLocatorBytes && AddToAll(kLocatorSites, kMoreLocatorBytes - kLocatorBytes));
}
