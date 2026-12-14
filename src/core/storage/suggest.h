// Matches the rule table against fixed paths under $HOME and the directories a scan recorded
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/storage/rules.h"
#include "core/storage/scan.h"

namespace hx::storage {

struct Suggestion {
    std::string id;
    const Rule *rule = nullptr;
    std::string path;
    std::uint64_t bytes = 0;
    std::optional<std::string> note;
    void write(json::Writer &w) const;
};

// Ok (empty) for a worktree with nothing uncommitted whose HEAD is already in the main line, else why not
std::string worktreeNotDone(const std::string &dir);
// Every suggestion for this home directory, largest first; tree adds artifacts and worktrees
std::vector<Suggestion> suggest(const Tree *tree, const std::string &home);
// The scanned and cleaned home directory, resolved through symlinks
std::optional<std::string> home();

} // namespace hx::storage
