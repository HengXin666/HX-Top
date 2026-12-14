#include "core/desktop.h"

#include <QString>
#include <algorithm>
#include <cstdlib>
#include <mutex>

#include "core/devices/sysfs.h"
#include "core/format.h"
#include "core/paths.h"

namespace hx::desktop {
namespace {

std::string lower(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())).toLower().toStdString(); }

std::vector<std::string> applicationDirs() {
    const char *home = std::getenv("HOME");
    const char *dh = std::getenv("XDG_DATA_HOME");
    std::string dataHome = dh && *dh ? dh : paths::join(home ? home : "", ".local/share");
    const char *dd = std::getenv("XDG_DATA_DIRS");
    std::string dirs = dd && *dd ? dd : "/usr/local/share:/usr/share";
    std::vector<std::string> out{paths::join(dataHome, "applications")};
    std::size_t pos = 0;
    while (pos <= dirs.size()) {
        auto c = dirs.find(':', pos);
        auto d = dirs.substr(pos, c == std::string::npos ? std::string::npos : c - pos);
        if (!d.empty())
            out.push_back(paths::join(d, "applications"));
        if (c == std::string::npos)
            break;
        pos = c + 1;
    }
    return out;
}

const std::map<std::string, std::string> &entries() {
    static std::once_flag once;
    static std::map<std::string, std::string> map;
    std::call_once(once, [] {
        for (const auto &dir : applicationDirs())
            for (const auto &f : devices::sysfs::list(dir))
                if (format::endsWith(f, ".desktop"))
                    parseDesktop(format::readFile(paths::join(dir, f)), map);
    });
    return map;
}

} // namespace

std::optional<std::string> execProgram(std::string_view exec) {
    for (auto t : format::splitWs(exec)) {
        while (!t.empty() && t.front() == '"')
            t.remove_prefix(1);
        while (!t.empty() && t.back() == '"')
            t.remove_suffix(1);
        if (t == "env" || t.find('=') != std::string_view::npos || (!t.empty() && t.front() == '-'))
            continue;
        auto name = lower(paths::fileName(std::string(t)));
        if (name.empty() || name == "flatpak")
            return std::nullopt;
        return name;
    }
    return std::nullopt;
}

void parseDesktop(std::string_view text, std::map<std::string, std::string> &out) {
    std::optional<std::string> exec, icon, wm;
    bool inEntry = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        auto end = text.find('\n', pos);
        auto line = format::trim(text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        pos = end == std::string_view::npos ? text.size() : end + 1;
        if (!line.empty() && line.front() == '[') {
            inEntry = line == "[Desktop Entry]";
            continue;
        }
        if (!inEntry)
            continue;
        if (format::startsWith(line, "Exec="))
            exec = execProgram(line.substr(5));
        else if (format::startsWith(line, "Icon="))
            icon = std::string(format::trim(line.substr(5)));
        else if (format::startsWith(line, "StartupWMClass="))
            wm = lower(format::trim(line.substr(15)));
    }
    if (!icon || icon->empty())
        return;
    for (auto *k : {&exec, &wm})
        if (*k)
            out.emplace(**k, *icon);
}

std::optional<std::string> desktopIcon(std::string_view hint) {
    const auto &m = entries();
    if (auto it = m.find(lower(format::trim(hint))); it != m.end())
        return it->second;
    return std::nullopt;
}

std::vector<std::string> candidates(std::string_view hint) {
    auto l = lower(format::trim(hint));
    auto cut = std::min({l.find(' '), l.find("·"), l.find('/')});
    std::string first = l.substr(0, cut);
    std::vector<std::string> out;
    if (l == "vs code" || l == "code" || l == "code-oss")
        out = {"visual-studio-code", "vscode", "code"};
    else if (l == "jetbrains")
        out = {"jetbrains-toolbox"};
    else if (l == "gnome terminal")
        out = {"org.gnome.terminal"};
    else if (l == "konsole")
        out = {"utilities-terminal"};
    auto dashed = l;
    std::replace(dashed.begin(), dashed.end(), ' ', '-');
    out.push_back(dashed);
    if (!first.empty()) {
        out.push_back(first);
        out.push_back("org.kde." + first);
    }
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string monogram(std::string_view name, int letters) {
    auto word = QString::fromUtf8(format::trim(name).data(), qsizetype(format::trim(name).size()));
    word = word.section(QChar(' '), 0, 0);
    QString chars;
    for (QChar c : word)
        if (c.isLetterOrNumber() || c.unicode() > 127)
            chars += c;
    if (chars.isEmpty())
        return "?";
    QString out = chars.left(1).toUpper();
    if (letters > 1 && chars[0].unicode() < 128 && chars.size() > 1 && chars[1].unicode() < 128 && chars[1].isLetter())
        out += chars[1].toLower();
    return out.toStdString();
}

} // namespace hx::desktop
