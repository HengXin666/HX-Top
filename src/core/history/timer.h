// The optional systemd user timer that runs `hx-top record` while HX-Top is closed
#pragma once

#include <string>

namespace hx::history {

struct TimerStatus {
    bool installed = false, active = false;
    std::string unit; // the .timer file
    int everySecs = 0;
};

TimerStatus timerStatus();
// Writes hx-top-record.{service,timer} under ~/.config/systemd/user and enables the timer; "" or the error
std::string enableTimer(int everySecs);
// Rewrites hx-top-record.service when it runs this executable but was written by an older version; true when
// rewritten (the caller then reloads). A unit that runs another executable is left alone
bool rewriteStaleService();
void reloadUnits();
// Disables the timer and removes both unit files; the recorded history stays
std::string disableTimer();
// The AppImage when running from one (its path survives self-updates), else this binary
std::string selfExe();

} // namespace hx::history
