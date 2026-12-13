// AppImage self-update: the latest GitHub release (from the releases/latest redirect, which has no API rate limit),
// its .zsync for length and SHA-1, a verified download next to $APPIMAGE and an atomic rename over it; curl does
// the HTTP, only when asked
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace hx::json {
class Writer;
}

namespace hx::update {

inline constexpr const char *kReleases = "https://github.com/HengXin666/HX-Top/releases";

// how this copy was installed, which decides who updates it
struct Install {
    enum Kind { AppImage, Flatpak, Package } kind = Package;
    std::string path; // the AppImage file
    static Install detect();
    // why this copy does not update itself, empty for an AppImage
    std::string_view managedBy() const;
    void write(json::Writer &w) const;
};

struct Release {
    std::string tag, version, asset, url;
    std::uint64_t size = 0;
    // hex SHA-1 of the whole AppImage, from its .zsync
    std::string sha1;
    std::string page;
    void write(json::Writer &w) const;
};

bool isNewer(std::string_view latest, std::string_view current);
// "https://github.com/o/r/releases/tag/v0.2.0" -> "v0.2.0"; nullopt when there is no release yet
std::optional<std::string> tagFromRedirect(std::string_view url);
// length and SHA-1 from the header lines of a .zsync file; error text in err
std::optional<std::pair<std::uint64_t, std::string>> parseZsync(std::string_view head, std::string *err = nullptr);

// throws std::runtime_error with a message for the user
Release latest();

struct Check {
    std::string current;
    Install install;
    std::optional<Release> latest;
    bool updateAvailable = false;
    void write(json::Writer &w) const;
};
Check check(std::string_view current);

// downloads the release next to target, checks size, digest and format, then renames it over target keeping its
// mode; progress(done, total) about five times a second; throws std::runtime_error
void install(const Release &release, const std::string &target, const std::function<void(std::uint64_t, std::uint64_t)> &progress);
std::string sha1Of(const std::string &path);

// $XDG_CONFIG_HOME/hx-top/update: auto=0|1 and last=<unix seconds> lines
struct State {
    bool autoCheck = true;
    std::uint64_t last = 0;
    static State parse(std::string_view text);
    static State load();
    void save() const;
    // whether a launch check is due at now: on, and none in the last day
    bool due(std::uint64_t now) const;
};
std::uint64_t now();

} // namespace hx::update
