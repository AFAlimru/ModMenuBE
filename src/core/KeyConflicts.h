#pragma once

#include "core/KeyScan.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace modmenu {

// The key bindings found in the installed mods' settings files, and which of them clash. Windows only.
class KeyConflicts {
public:
    using Result = std::map<std::string, std::vector<keys::Row>>; // by mod name; no entry = no keys found

    static KeyConflicts& instance();

    // Reads the files again on a worker thread. Calls made while one runs cause one more run after it.
    void refresh();
    // The last finished result; null before the first one.
    std::shared_ptr<Result const> result() const;
    enum class Level { None, Overlap, Same }; // the worst one of the mod's keys
    Level level(std::string const& mod) const;

private:
    void run();

    mutable std::mutex            mutex_;
    std::shared_ptr<Result const> result_;
    bool                          running_ = false, again_ = false;
};

} // namespace modmenu
