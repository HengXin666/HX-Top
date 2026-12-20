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
// Disables the timer and removes both unit files; the recorded history stays
std::string disableTimer();
// The AppImage when running from one (its path survives self-updates), else this binary
std::string selfExe();

} // namespace hx::history
