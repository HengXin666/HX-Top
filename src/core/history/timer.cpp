#include "core/history/timer.h"

#include <QProcess>
#include <QStringList>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace hx::history {

namespace {

constexpr const char *kUnit = "hx-top-record";

fs::path unitDir() {
    const char *x = std::getenv("XDG_CONFIG_HOME");
    const char *home = std::getenv("HOME");
    return (x && *x ? fs::path(x) : fs::path(home ? home : "/tmp") / ".config") / "systemd/user";
}

fs::path unitFile(const char *suffix) {
    return unitDir() / (std::string(kUnit) + suffix);
}

QString timerName() {
    return QString::fromLatin1(kUnit) + QStringLiteral(".timer");
}

int systemctl(const QStringList &args) {
    QProcess p;
    p.start(QStringLiteral("systemctl"), QStringList{QStringLiteral("--user")} + args);
    if (!p.waitForFinished(15000) || p.exitStatus() != QProcess::NormalExit)
        return -1;
    return p.exitCode();
}

std::string serviceText(const std::string &exe) {
    // An AppImage runs as the program plus a FUSE server that unmounts once the program exits; the default
    // KillMode kills that server with the rest of the cgroup when the oneshot ends, leaving a dead mount per run
    return "[Unit]\nDescription=HX-Top: record CPU and memory history and the top processes\n\n"
           "[Service]\nType=oneshot\nExecStart=\"" +
           exe + "\" record --quiet\nKillMode=process\nNice=19\nIOSchedulingClass=idle\nLogLevelMax=warning\n";
}

std::string readAll(const fs::path &p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

std::string selfExe() {
    if (const char *a = std::getenv("APPIMAGE"); a && *a)
        return a;
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).string();
}

TimerStatus timerStatus() {
    TimerStatus s;
    s.unit = unitFile(".timer").string();
    s.installed = fs::exists(s.unit);
    if (!s.installed)
        return s;
    std::ifstream in(s.unit);
    std::string line;
    while (std::getline(in, line))
        if (line.rfind("OnUnitActiveSec=", 0) == 0)
            s.everySecs = std::atoi(line.c_str() + 16);
    s.active = systemctl({QStringLiteral("is-active"), QStringLiteral("--quiet"), timerName()}) == 0;
    return s;
}

std::string enableTimer(int everySecs) {
    std::error_code ec;
    fs::create_directories(unitDir(), ec);
    {
        std::ofstream svc(unitFile(".service"), std::ios::trunc);
        svc << serviceText(selfExe());
        std::ofstream tm(unitFile(".timer"), std::ios::trunc);
        tm << "[Unit]\nDescription=HX-Top: record history while HX-Top is closed\n\n"
           << "[Timer]\nOnBootSec=" << everySecs << "s\nOnUnitActiveSec=" << everySecs << "s\nAccuracySec=5s\n\n"
           << "[Install]\nWantedBy=timers.target\n";
        if (!svc || !tm)
            return "cannot write units under " + unitDir().string();
    }
    if (systemctl({QStringLiteral("daemon-reload")}) != 0 ||
        systemctl({QStringLiteral("enable"), QStringLiteral("--now"), timerName()}) != 0)
        return "systemctl --user enable failed; units are in " + unitDir().string();
    return {};
}

bool rewriteStaleService() {
    const auto path = unitFile(".service");
    const auto exe = selfExe();
    const auto old = readAll(path);
    if (old.find("ExecStart=\"" + exe + "\" record --quiet\n") == std::string::npos)
        return false;
    const auto want = serviceText(exe);
    if (old == want)
        return false;
    std::ofstream(path, std::ios::trunc) << want;
    return true;
}

void reloadUnits() {
    systemctl({QStringLiteral("daemon-reload")});
}

std::string disableTimer() {
    systemctl({QStringLiteral("disable"), QStringLiteral("--now"), timerName()});
    std::error_code ec;
    fs::remove(unitFile(".timer"), ec);
    fs::remove(unitFile(".service"), ec);
    systemctl({QStringLiteral("daemon-reload")});
    return {};
}

} // namespace hx::history
