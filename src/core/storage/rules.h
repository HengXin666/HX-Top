// What can be cleaned: a table of rules in plain Chinese; suggest.cpp matches them
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace hx::storage {

enum class Risk { Low, Mid, High };
std::string_view riskLabel(Risk r);
std::string_view riskKey(Risk r);

enum class Category { Cache, Build, Worktree, Trash, Info };
inline constexpr Category kCategories[] = {Category::Cache, Category::Build, Category::Worktree, Category::Trash,
                                           Category::Info};
std::string_view categoryLabel(Category c);
std::string_view categoryKey(Category c);

enum class TargetKind {
    Home,        // a path under $HOME
    Abs,         // a path outside $HOME, shown for information only
    OldVersions, // old entries of a versioned directory under $HOME, keeping the newest `keep` per group
    Artifact,    // a build output directory found by the scan, next to one of `markers`
    Worktree,    // a git worktree inside `path` (or the directory itself), clean and merged
};

struct Rule {
    std::string_view id, title, what;
    Risk risk;
    bool regenerable;
    // may be deleted for good when the user asks for it explicitly
    bool permanentOk;
    // can go to the trash; false for the trash itself
    bool trashOk;
    bool infoOnly;
    // untouched for at least this long
    std::uint64_t minAgeDays;
    TargetKind kind;
    // Home/Abs: the path; OldVersions: the dir; Artifact: the directory name; Worktree: the parent
    std::string_view path;
    // OldVersions: group by name stem (else all), keep
    bool byStem = false;
    std::size_t keep = 0;
    std::span<const std::string_view> markers = {};
    bool needGit = true;

    Category category() const;
};

std::span<const Rule> cleanRules();
const Rule *cleanRule(std::string_view id);

} // namespace hx::storage
