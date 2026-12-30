#pragma once
#include <set>

namespace modmenu::compat {
// A press that reached the game must get its release too, even when the menu opened in between:
// the game otherwise keeps the button held and loses the first click after the menu closes.
// Not synchronised: use one per input thread.
class HeldPresses {
    std::set<unsigned> held_;

  public:
    // Whether this press or release goes to the game.
    bool pass(unsigned button, bool down, bool blocked) {
        if (down) {
            if (blocked)
                return false;
            held_.insert(button);
            return true;
        }
        return held_.erase(button) != 0 || !blocked;
    }
};
} // namespace modmenu::compat
