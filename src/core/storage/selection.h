// Reviewing cleanup suggestions in bulk: grouped by category and rule with totals, and the user's selection
#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/storage/suggest.h"

namespace hx::storage {

struct RuleGroup {
    const Rule *rule = nullptr;
    // indices into the suggestion list, largest first
    std::vector<std::size_t> items;
    std::uint64_t bytes = 0;
};

struct CategoryGroup {
    Category category;
    // largest first
    std::vector<RuleGroup> rules;
    std::uint64_t bytes = 0;
    std::size_t count = 0;
    // items that can be picked (info-only rules cannot)
    std::size_t selectable = 0;
    std::vector<std::size_t> items() const;
};

// categories in kCategories order, only those with items
std::vector<CategoryGroup> groupSuggestions(const std::vector<Suggestion> &list);

enum class Check { None, Some, All };
std::string_view checkKey(Check c);

// picked suggestion ids; info-only suggestions are never picked
class Selection {
public:
    bool contains(const std::string &id) const { return ids_.contains(id); }
    // false when the suggestion cannot be picked
    bool toggle(const Suggestion &s);
    void set(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items, bool on);
    void setAll(const std::vector<Suggestion> &list, bool on);
    void clear() { ids_.clear(); }
    // forget ids that are no longer in the list (removed, or a new scan)
    void retain(const std::vector<Suggestion> &list);
    Check state(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const;
    std::size_t count() const { return ids_.size(); }
    std::uint64_t bytes(const std::vector<Suggestion> &list) const;
    std::uint64_t bytes(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const;
    std::size_t count(const std::vector<Suggestion> &list, const std::vector<std::size_t> &items) const;
    // every picked item may be deleted for good
    bool permanentOk(const std::vector<Suggestion> &list) const;
    // the picked suggestions in list order
    std::vector<Suggestion> picked(const std::vector<Suggestion> &list) const;

private:
    std::set<std::string> ids_;
};

} // namespace hx::storage
