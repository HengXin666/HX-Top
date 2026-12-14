#include "core/storage/selection.h"

#include <algorithm>

namespace hx::storage {
namespace {
bool pickable(const Suggestion &s) {
    return s.rule && !s.rule->infoOnly;
}
} // namespace

std::vector<std::size_t> CategoryGroup::items() const {
    std::vector<std::size_t> out;
    for (const auto &r : rules)
        out.insert(out.end(), r.items.begin(), r.items.end());
    return out;
}

std::vector<CategoryGroup> groupSuggestions(const std::vector<Suggestion> &list) {
    std::vector<CategoryGroup> out;
    for (auto c : kCategories) {
        CategoryGroup g{c};
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto &s = list[i];
            if (!s.rule || s.rule->category() != c)
                continue;
            auto it =
                std::find_if(g.rules.begin(), g.rules.end(), [&](const RuleGroup &r) { return r.rule == s.rule; });
            if (it == g.rules.end()) {
                g.rules.push_back({s.rule});
                it = g.rules.end() - 1;
            }
            it->items.push_back(i);
            it->bytes += s.bytes;
            g.bytes += s.bytes;
            ++g.count;
            if (pickable(s))
                ++g.selectable;
        }
        if (g.count == 0)
            continue;
        for (auto &r : g.rules)
            std::stable_sort(r.items.begin(), r.items.end(),
                             [&](std::size_t a, std::size_t b) { return list[a].bytes > list[b].bytes; });
        std::stable_sort(g.rules.begin(), g.rules.end(),
                         [](const RuleGroup &a, const RuleGroup &b) { return a.bytes > b.bytes; });
        out.push_back(std::move(g));
    }
    return out;
}

std::string_view checkKey(Check c) {
    switch (c) {
    case Check::None: return "none";
    case Check::Some: return "some";
    case Check::All: return "all";
    }
    return {};
}

bool Selection::toggle(const Suggestion &s) {
    if (!pickable(s))
        return false;
    if (!ids_.erase(s.id))
        ids_.insert(s.id);
    return true;
}

void Selection::set(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items, bool on) {
    for (auto i : items) {
        if (i >= list.size() || !pickable(list[i]))
            continue;
        if (on)
            ids_.insert(list[i].id);
        else
            ids_.erase(list[i].id);
    }
}

void Selection::setAll(const std::vector<Suggestion> &list, bool on) {
    if (!on) {
        ids_.clear();
        return;
    }
    for (const auto &s : list)
        if (pickable(s))
            ids_.insert(s.id);
}

void Selection::retain(const std::vector<Suggestion> &list) {
    std::set<std::string> keep;
    for (const auto &s : list)
        if (ids_.contains(s.id) && pickable(s))
            keep.insert(s.id);
    ids_ = std::move(keep);
}

Check Selection::state(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const {
    std::size_t total = 0, on = 0;
    for (auto i : items) {
        if (i >= list.size() || !pickable(list[i]))
            continue;
        ++total;
        on += ids_.contains(list[i].id);
    }
    return on == 0 ? Check::None : on == total ? Check::All : Check::Some;
}

std::uint64_t Selection::bytes(const std::vector<Suggestion> &list) const {
    std::uint64_t t = 0;
    for (const auto &s : list)
        if (ids_.contains(s.id))
            t += s.bytes;
    return t;
}

std::uint64_t Selection::bytes(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const {
    std::uint64_t t = 0;
    for (auto i : items)
        if (i < list.size() && ids_.contains(list[i].id))
            t += list[i].bytes;
    return t;
}

std::size_t Selection::count(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const {
    std::size_t n = 0;
    for (auto i : items)
        n += i < list.size() && ids_.contains(list[i].id);
    return n;
}

bool Selection::permanentOk(const std::vector<Suggestion> &list) const {
    bool any = false;
    for (const auto &s : list)
        if (ids_.contains(s.id)) {
            any = true;
            if (!s.rule->permanentOk)
                return false;
        }
    return any;
}

std::vector<Suggestion> Selection::picked(const std::vector<Suggestion> &list) const {
    std::vector<Suggestion> out;
    for (const auto &s : list)
        if (ids_.contains(s.id))
            out.push_back(s);
    return out;
}

} // namespace hx::storage
