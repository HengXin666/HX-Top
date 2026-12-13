// Streaming JSON writer whose output matches serde_json byte for byte (key order as written, ryu floats)
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hx::json {

// Shortest round-trip text of a double laid out like Rust's ryu: 1.0, 0.5, 1e21, 1.5e-7; non-finite is null
std::string number(double v);
void appendString(std::string &out, std::string_view s);

class Writer {
public:
    Writer &beginObject();
    Writer &endObject();
    Writer &beginArray();
    Writer &endArray();
    Writer &key(std::string_view k);

    Writer &null();
    Writer &value(std::string_view s);
    Writer &value(const std::string &s) { return value(std::string_view(s)); }
    Writer &value(const char *s) { return value(std::string_view(s)); }
    Writer &value(bool b);
    Writer &value(double d);
    Writer &value(int v) { return integer(v); }
    Writer &value(long v) { return integer(v); }
    Writer &value(long long v) { return integer(v); }
    Writer &value(unsigned v) { return uinteger(v); }
    Writer &value(unsigned long v) { return uinteger(v); }
    Writer &value(unsigned long long v) { return uinteger(v); }
    template <class T> Writer &value(const std::optional<T> &v) { return v ? value(*v) : null(); }
    template <class T> Writer &value(const std::vector<T> &v) {
        beginArray();
        for (const auto &x : v)
            value(x);
        return endArray();
    }
    // Pre-rendered JSON, inserted as one value
    Writer &raw(std::string_view json);

    template <class T> Writer &field(std::string_view k, const T &v) {
        key(k);
        return value(v);
    }

    const std::string &str() const { return out_; }
    std::string take() { return std::move(out_); }

private:
    void sep();
    Writer &integer(long long v);
    Writer &uinteger(unsigned long long v);
    std::string out_;
    std::vector<bool> first_;
    bool afterKey_ = false;
};

} // namespace hx::json
