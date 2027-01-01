#include "redirect.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cwctype>

namespace {

using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using CreateFileAFn = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

CreateFileWFn g_origW = nullptr;
CreateFileAFn g_origA = nullptr;
std::wstring g_gamePrefix;                                   // full path of the game in lower case, with a '\' at the end
std::unordered_map<std::wstring, std::wstring> g_map;        // game-relative path in lower case -> target

std::wstring LowerW(std::wstring s)
{
    for (auto& c : s)
        c = static_cast<wchar_t>(towlower(c));
    return s;
}

const std::wstring* Lookup(LPCWSTR name, DWORD access, DWORD disposition)
{
    if (!name || disposition != OPEN_EXISTING || (access & GENERIC_WRITE) || g_map.empty())
        return nullptr;
    wchar_t full[MAX_PATH * 2];
    const DWORD n = GetFullPathNameW(name, ARRAYSIZE(full), full, nullptr);
    if (!n || n >= ARRAYSIZE(full))
        return nullptr;
    std::wstring p = LowerW(full);
    for (auto& c : p)
        if (c == L'/')
            c = L'\\';
    if (p.compare(0, g_gamePrefix.size(), g_gamePrefix) != 0)
        return nullptr;
    auto it = g_map.find(p.substr(g_gamePrefix.size()));
    return it == g_map.end() ? nullptr : &it->second;
}

HANDLE WINAPI HookW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags,
                    HANDLE tmpl)
{
    const std::wstring* to = Lookup(name, access, disposition);
    return g_origW(to ? to->c_str() : name, access, share, sa, disposition, flags, tmpl);
}

HANDLE WINAPI HookA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags,
                    HANDLE tmpl)
{
    wchar_t wide[MAX_PATH * 2];
    if (name && MultiByteToWideChar(CP_ACP, 0, name, -1, wide, ARRAYSIZE(wide)) > 0)
        if (const std::wstring* to = Lookup(wide, access, disposition))
            return g_origW(to->c_str(), access, share, sa, disposition, flags, tmpl);
    return g_origA(name, access, share, sa, disposition, flags, tmpl);
}

// Windows has a hot-patch point for this: "mov edi, edi" at the start of a function and five spare bytes before it.
// We put a long jump in the spare bytes and replace "mov edi, edi" with a short jump back to it. The original then
// continues at entry + 2. If another plugin already did this, its hook runs next.
void* HotPatch(void* fn, void* hook)
{
    u8* entry = static_cast<u8*>(fn);
    if (!entry)
        return nullptr;
    void* next = entry + 2;
    if (entry[0] == 0xEB && entry[1] == 0xF9 && entry[-5] == 0xE9) {
        int32_t to;
        std::memcpy(&to, entry - 4, 4);
        next = entry + to;
    } else {
        if (entry[0] != 0x8B || entry[1] != 0xFF)
            return nullptr;
        for (int i = 1; i <= 5; ++i)
            if (entry[-i] != 0x90 && entry[-i] != 0xCC)
                return nullptr;
    }
    DWORD old;
    if (!VirtualProtect(entry - 5, 7, PAGE_EXECUTE_READWRITE, &old))
        return nullptr;
    entry[-5] = 0xE9;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<u8*>(hook) - entry);
    std::memcpy(entry - 4, &rel, 4);
    const u16 shortJmp = 0xF9EB;   // EB F9: jmp -7
    InterlockedExchange16(reinterpret_cast<SHORT*>(entry), static_cast<SHORT>(shortJmp));
    VirtualProtect(entry - 5, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), entry - 5, 7);
    return next;
}

}  // namespace

bool InstallRedirects(const fs::path& game, const std::vector<std::pair<std::string, fs::path>>& files)
{
    g_gamePrefix = LowerW(fs::absolute(game).wstring());
    if (g_gamePrefix.empty() || g_gamePrefix.back() != L'\\')
        g_gamePrefix += L'\\';
    for (const auto& [rel, target] : files)
        g_map[LowerW(fs::path(rel).wstring())] = target.wstring();
    HMODULE kb = GetModuleHandleW(L"kernelbase.dll");
    if (!kb)
        return false;
    void* w = GetProcAddress(kb, "CreateFileW");
    void* a = GetProcAddress(kb, "CreateFileA");
    g_origW = reinterpret_cast<CreateFileWFn>(HotPatch(w, reinterpret_cast<void*>(&HookW)));
    if (!g_origW) {
        Log("redirect: CreateFileW has no hot-patch point here; nothing can be served without NFS13Fix");
        return false;
    }
    g_origA = reinterpret_cast<CreateFileAFn>(HotPatch(a, reinterpret_cast<void*>(&HookA)));
    if (!g_origA)
        Log("redirect: CreateFileA has no hot-patch point (only wide-character opens are served)");
    Log("redirect: serving %d file(s)", static_cast<int>(g_map.size()));
    return true;
}
