#include "setupwindow.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// every message has a kind ('s' status, 'm' last message), its length as a u32, and the text in UTF-8

bool SetupWindow::Open()
{
    if (tried_)
        return pipe_ != nullptr;
    tried_ = true;
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
    HANDLE theirs = nullptr, ours = nullptr;
    if (!CreatePipe(&theirs, &ours, &inherit, 0))
        return false;
    SetHandleInformation(ours, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = theirs;
    PROCESS_INFORMATION pi = {};
    std::wstring line = L"\"" + exe_.wstring() + L"\" --window";
    const bool ok = CreateProcessW(exe_.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0;
    CloseHandle(theirs);
    if (!ok) {
        CloseHandle(ours);
        return false;
    }
    CloseHandle(pi.hThread);
    pipe_ = ours;
    process_ = pi.hProcess;
    return true;
}

bool SetupWindow::Send(char kind, const std::string& text)
{
    std::string data(1, kind);
    const u32 size = static_cast<u32>(text.size());
    data.append(reinterpret_cast<const char*>(&size), 4);
    data += text;
    DWORD written = 0;   // this fails if you closed the window, which is fine
    return WriteFile(pipe_, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
}

void SetupWindow::Say(const std::string& what)
{
    if (Open())
        Send('s', what);
}

bool SetupWindow::Finish(const std::string& message)
{
    bool ok = message.empty();
    if (!ok) {
        if (process_ && WaitForSingleObject(process_, 0) == WAIT_OBJECT_0) {   // you closed it, so open a new one
            CloseHandle(pipe_);
            CloseHandle(process_);
            pipe_ = process_ = nullptr;
            tried_ = false;
        }
        ok = Open() && Send('m', message);
    }
    if (pipe_)
        CloseHandle(pipe_);
    if (process_) {
        if (ok && !message.empty())
            WaitForSingleObject(process_, 65000);
        CloseHandle(process_);
    }
    pipe_ = process_ = nullptr;
    return ok;
}
