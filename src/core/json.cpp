#include "core/json.h"

#include <charconv>
#include <cmath>

namespace hx::json {

std::string number(double v) {
    if (!std::isfinite(v))
        return "null";
    if (v == 0)
        return std::signbit(v) ? "-0.0" : "0.0";
    char buf[64];
    auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::scientific);
    std::string_view sci(buf, end - buf);
    bool neg = sci.front() == '-';
    if (neg)
        sci.remove_prefix(1);
    auto e = sci.find('e');
    std::string digits;
    for (char c : sci.substr(0, e))
        if (c != '.')
            digits += c;
    int exp10 = std::stoi(std::string(sci.substr(e + 1)));
    int n = int(digits.size());
    int kk = exp10 + 1; // 10^(kk-1) <= v < 10^kk
    int k = kk - n;
    std::string out = neg ? "-" : "";
    if (k >= 0 && kk <= 16) {
        out += digits;
        out.append(k, '0');
        out += ".0";
    } else if (kk > 0 && kk <= 16) {
        out += digits.substr(0, kk);
        out += '.';
        out += digits.substr(kk);
    } else if (kk > -5 && kk <= 0) {
        out += "0.";
        out.append(-kk, '0');
        out += digits;
    } else {
        out += digits[0];
        if (n > 1) {
            out += '.';
            out += digits.substr(1);
        }
        out += 'e';
        out += std::to_string(kk - 1);
    }
    return out;
}

void appendString(std::string &out, std::string_view s) {
    static constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 15];
            } else {
                out += char(c);
            }
        }
    }
    out += '"';
}

void Writer::sep() {
    if (afterKey_) {
        afterKey_ = false;
        return;
    }
    if (!first_.empty()) {
        if (!first_.back())
            out_ += ',';
        first_.back() = false;
    }
}

Writer &Writer::beginObject() {
    sep();
    out_ += '{';
    first_.push_back(true);
    return *this;
}

Writer &Writer::endObject() {
    out_ += '}';
    first_.pop_back();
    return *this;
}

Writer &Writer::beginArray() {
    sep();
    out_ += '[';
    first_.push_back(true);
    return *this;
}

Writer &Writer::endArray() {
    out_ += ']';
    first_.pop_back();
    return *this;
}

Writer &Writer::key(std::string_view k) {
    sep();
    appendString(out_, k);
    out_ += ':';
    afterKey_ = true;
    return *this;
}

Writer &Writer::null() {
    sep();
    out_ += "null";
    return *this;
}

Writer &Writer::value(std::string_view s) {
    sep();
    appendString(out_, s);
    return *this;
}

Writer &Writer::value(bool b) {
    sep();
    out_ += b ? "true" : "false";
    return *this;
}

Writer &Writer::value(double d) {
    sep();
    out_ += number(d);
    return *this;
}

Writer &Writer::integer(long long v) {
    sep();
    out_ += std::to_string(v);
    return *this;
}

Writer &Writer::uinteger(unsigned long long v) {
    sep();
    out_ += std::to_string(v);
    return *this;
}

Writer &Writer::raw(std::string_view json) {
    sep();
    out_ += json;
    return *this;
}

} // namespace hx::json
