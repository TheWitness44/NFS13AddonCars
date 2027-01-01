// The small window you see while cars get set up, which also tells you if any of them didn't work. It's
// NFS13AddonCars.exe --window, because the plugin runs before the game has a window, and Windows won't let it open
// one at that point. It's a separate download, and without it there's no window and everything's just in the log.
#pragma once

#include "common.hpp"

class SetupWindow {
public:
    explicit SetupWindow(const fs::path& exe) : exe_(exe) {}
    ~SetupWindow() { Finish(""); }
    SetupWindow(const SetupWindow&) = delete;
    SetupWindow& operator=(const SetupWindow&) = delete;

    void Say(const std::string& what);            // opens the window the first time
    // closes it. If there's a message, it shows that and waits until you've read it, up to a minute. False if it
    // couldn't
    bool Finish(const std::string& message);

private:
    bool Open();
    bool Send(char kind, const std::string& text);

    fs::path exe_;
    void* pipe_ = nullptr;
    void* process_ = nullptr;
    bool tried_ = false;
};

int RunSetupWindow();   // the window's side, which reads what to show from its input until that ends
