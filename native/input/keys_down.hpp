#pragma once

#include "content/bindings.hpp"
#include "input/driving.hpp"

#include <set>
#include <string>

namespace lcd {

/// The keys physically down (the web's `held-keys.ts`), so that one held as a menu closes drives at once
class KeysDown {
public:
    /// Who had the keyboard as a key went down
    enum class Owner { Drive, Menu, SeatPanel };

    /// @param repeated by the keyboard itself, as the key stays down
    /// @param withAlt held with Alt, which makes it another key
    void press(const std::string& code, Owner owner, bool repeated = false, bool withAlt = false);
    void release(const std::string& code);
    /// The window lost the keyboard: their releases go elsewhere
    void clear();

    /// What the keys down do while held. Those that a menu used up (Enter on Resume) do nothing until pressed
    /// again.
    HeldKeys held(const std::map<std::string, KeyAction>& lookup) const;
    /// An Alt key that is bound itself is down: it makes no other keys of the rest
    bool altDrives(const std::map<std::string, KeyAction>& lookup) const;
    /// One of an action's keys is down, to drive with
    bool down(const std::map<std::string, KeyAction>& lookup, KeyAction action) const;
    /// Down at this moment, whatever it does
    bool isDown(const std::string& code) const { return down_.contains(code); }
    /// The high beam's
    bool flash(const std::map<std::string, KeyAction>& lookup) const {
        return down(lookup, KeyAction::HeadlightFlash);
    }

private:
    std::vector<std::string> driving(const std::map<std::string, KeyAction>& lookup) const;

    std::set<std::string> down_;
    std::set<std::string> spent_;
    std::set<std::string> withAlt_;
};

} // namespace lcd
