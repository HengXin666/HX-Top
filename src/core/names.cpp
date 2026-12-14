#include "core/names.h"

#include <regex>
#include <sstream>
#include <vector>

namespace hx::names {
namespace {

std::string firstWords(const std::string &s, std::size_t n) {
    std::istringstream in(s);
    std::string w, out;
    for (std::size_t i = 0; i < n && in >> w; ++i)
        out += (out.empty() ? "" : " ") + w;
    return out;
}

} // namespace

std::string cpu(const std::string &model) {
    static const std::regex re(R"((^|[^A-Za-z0-9_])(i[3579]-\d{4,5}\w*|Ultra \d \d{3}\w*|Ryzen(?: AI)? (?:\d|Threadripper) \w+|Xeon\S* \S+|EPYC \w+|Apple M\d\w*(?: \w+)?))",
                               std::regex::icase);
    std::smatch m;
    if (std::regex_search(model, m, re))
        return m[2].str();
    static const std::regex junk(R"(\((r|tm)\)|\bcpu\b|\bprocessor\b|@.*$|\b(intel|amd|corporation)\b)",
                                 std::regex::icase);
    return firstWords(std::regex_replace(model, junk, " "), 3);
}

std::string gpu(const std::string &nameIn) {
    static const std::regex brackets(R"(\[.*?\]|\(.*?\))");
    std::string name = std::regex_replace(nameIn, brackets, " ");
    static const std::regex family(R"(\b(UHD|Iris|Arc|Radeon|HD Graphics)\b.*)");
    std::smatch m;
    if (std::regex_search(name, m, family))
        return firstWords(m[0].str(), 4);
    static const std::regex junk(R"(\b(nvidia|geforce|corporation|advanced micro devices, inc\.|gpu)\b)",
                                 std::regex::icase);
    return firstWords(std::regex_replace(name, junk, " "), 4);
}

std::string disk(const std::string &model) {
    static const std::regex cap(R"(^\d+(\.\d+)?[GT]B?$)", std::regex::icase);
    std::istringstream in(model);
    std::string w, out;
    std::size_t n = 0;
    while (n < 3 && in >> w)
        if (!std::regex_match(w, cap)) {
            out += (out.empty() ? "" : " ") + w;
            ++n;
        }
    return out;
}

} // namespace hx::names
