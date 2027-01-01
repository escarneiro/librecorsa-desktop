#pragma once

#include "net/messages.hpp"

#include <vector>

/// Translated to C++ and changed from AssettoServer's AutoModerationPlugin (EntryCarAutoModeration.cs and
/// AutoModerationConfiguration.cs), https://github.com/compujuckel/AssettoServer, by way of LibreCorsa's
/// `auto-moderation.ts`. Copyright (c) compujuckel and the AssettoServer contributors, licensed under the GNU
/// Affero General Public License v3.0, as this program is
namespace lcd::net {

/// Who drives the wrong way or parks on the road is warned, sent to the pits, and in the end taken out
class RoadModeration {
public:
    struct Action {
        /// `Warning`, `ToPits` or `Removed`
        CallKind kind = CallKind::Warning;
        /// `WrongWay` or `Blocking`
        CallReason reason = CallReason::WrongWay;
        /// What follows a warning, and in how long (s)
        CallKind next = CallKind::ToPits;
        int in = 0;
    };
    /// Once a second of the race
    std::vector<Action> update(bool wrongWay, bool blocking);

private:
    struct Count {
        CallReason reason;
        /// That it may last before something happens: half of it before the warning (s)
        int allowed;
        int seconds = 0;
        bool warned = false;
        int trips = 0;

        void update(bool on, std::vector<Action>& out);
    };
    Count wrongWay_{.reason = CallReason::WrongWay, .allowed = 20};
    Count blocking_{.reason = CallReason::Blocking, .allowed = 30};
    bool removed_ = false;
};

} // namespace lcd::net
