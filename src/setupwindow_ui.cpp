#include "setupwindow.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>

#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='x86' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

constexpr wchar_t kTitle[] = L"NFS13 Add-on Cars";
constexpr UINT kStatus = WM_APP, kEnd = WM_APP + 1;
constexpr DWORD kReadTime = 60000;   // after this the game starts anyway

HWND g_status = nullptr;

bool ReadAll(HANDLE in, void* to, DWORD size)
{
    for (DWORD at = 0, n = 0; at < size; at += n)
        if (!ReadFile(in, static_cast<char*>(to) + at, size - at, &n, nullptr) || n == 0)
            return false;
    return true;
}

LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == kStatus) {
        const std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(l));
        SetWindowTextW(g_status, text->c_str());
        return 0;
    }
    if (message == kEnd || message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    if (message == WM_CTLCOLORSTATIC) {
        SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }
    return DefWindowProcW(window, message, w, l);
}

}  // namespace

int RunSetupWindow()
{
    SetProcessDPIAware();
    const INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    const auto px = [&](int v) { return MulDiv(v, dpi, 96); };

    WNDCLASSW wc = {};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = L"NFS13AddonCarsSetup";
    RegisterClassW(&wc);
    const DWORD style = WS_CAPTION | WS_SYSMENU;
    RECT r = {0, 0, px(440), px(116)};
    AdjustWindowRect(&r, style, FALSE);
    const int width = r.right - r.left, height = r.bottom - r.top;
    HWND window = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, kTitle, style, (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
                                  (GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window)
        return 1;
    HFONT font = CreateFontW(-px(15), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const auto add = [&](const wchar_t* cls, const wchar_t* text, DWORD more, int y, int h) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | more, px(20), px(y), px(400), px(h), window, nullptr, wc.hInstance, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    };
    add(L"STATIC", L"Setting up your cars. The game launches when this is done.", SS_NOPREFIX, 16, 22);
    HWND bar = add(PROGRESS_CLASSW, L"", PBS_MARQUEE, 48, 12);
    SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
    g_status = add(L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS, 72, 22);

    std::wstring last;   // written before kEnd and read after it
    std::thread([window, &last] {
        const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        char kind;
        u32 size;
        std::string text;
        while (ReadAll(in, &kind, 1) && ReadAll(in, &size, 4) && size < (1u << 20)) {
            text.resize(size);
            if (!ReadAll(in, text.data(), size))
                break;
            std::wstring wide = fs::u8path(text).wstring();
            if (kind == 'm')
                last = std::move(wide);
            else
                PostMessageW(window, kStatus, 0, reinterpret_cast<LPARAM>(new std::wstring(std::move(wide))));
        }
        PostMessageW(window, kEnd, 0, 0);
    }).detach();

    // if there's a message but no status before it, the message is all we show
    bool shown = false, ended = false;
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        ended = ended || (m.message == kEnd && m.hwnd == window);
        if (m.message == kStatus && !shown) {
            shown = true;
            ShowWindow(window, SW_SHOWNORMAL);
            SetForegroundWindow(window);
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ShowWindow(window, SW_HIDE);
    if (ended && !last.empty()) {
        std::thread([] {
            Sleep(kReadTime);
            ExitProcess(0);
        }).detach();
        MessageBoxW(nullptr, last.c_str(), kTitle, MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    }
    ExitProcess(0);   // the reader might still be waiting for input
}
