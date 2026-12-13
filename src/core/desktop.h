// App icons by .desktop entry: which Icon= belongs to a program, theme names worth trying, monograms
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hx::desktop {

// Icon= of the .desktop entry that runs this program (scanned once per process)
std::optional<std::string> desktopIcon(std::string_view hint);
// theme names worth trying for a program or app name, most specific first
std::vector<std::string> candidates(std::string_view hint);
// one or two letters for a name: "Python 脚本" -> "Py", "BotArk" -> "B"
std::string monogram(std::string_view name, int letters);
// exposed for tests
std::optional<std::string> execProgram(std::string_view exec);
void parseDesktop(std::string_view text, std::map<std::string, std::string> &out);

} // namespace hx::desktop
