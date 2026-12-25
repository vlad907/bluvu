// When to drop an NDI connection and make it again by name.
//
// Why: once connected, the NDI library goes back to the network address it had when the signal
// drops, without asking whose it is now. When a program with several streams starts again, its
// streams can come back at each other's ports, and an input then shows another stream under its own
// name until someone takes it off the wall (Pour House, 2026-12-23: a score screen showed the odds
// board). Discovery lists the right address by then; the connection doesn't look.
//
// So a connection is made again:
//   - as soon as its signal drops (Dropped). That alone isn't enough: for a second or so after a
//     restart discovery still lists the old address, and a new connection goes there too;
//   - when discovery then lists the name at another address than when the connection was made (Moved);
//   - when the source is still connected but has sent nothing for a while (Silent), less and less often.
// A connection that never dropped is left alone while discovery still lists its address.
//
// No clock and no threads in here: `--source-watch-self-test` runs it against made-up events.
#pragma once

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace mosaic {

class SourceWatch {
public:
    using Time = std::chrono::steady_clock::time_point;
    using Addresses = std::vector<std::string>;  // where discovery lists the name, sorted; empty: nowhere
    enum class Act { None, Dropped, Moved, Silent };

    static constexpr std::chrono::seconds kSettled{10};    // no other address for this long after a move: it's the right one
    static constexpr std::chrono::seconds kSilentFirst{10}, kSilentMost{60};

    // A connection has just been made, with discovery listing the name at `listed`.
    void made(const Addresses& listed, Time now) {
        madeAt_ = listed;
        up_ = false;
        since_ = now;
    }

    // Often: `connections` of the receiver, whether anything arrived since the last call, and where
    // discovery lists the name now. Other than None: make the connection again, then call made().
    Act step(int connections, bool arrived, const Addresses& listed, Time now) {
        if (arrived) {
            since_ = now;
            everArrived_ = true;
            silent_ = kSilentFirst;
        }
        if (connections > 0) {
            up_ = true;
        } else if (up_) {
            // It may come back at another stream's address from here on.
            doubt_ = true;
            settledBy_ = {};
            return Act::Dropped;
        }
        // Nowhere is no news: the source is off, or discovery is between two answers.
        if (!listed.empty() && listed != madeAt_) {
            if (madeAt_.empty()) {
                madeAt_ = listed;  // the first answer, which the library connects by as well
            } else if (doubt_ || !overlap(listed, madeAt_)) {
                doubt_ = true;
                settledBy_ = now + kSettled;  // discovery can go through an address or two more
                return Act::Moved;
            }
        }
        if (doubt_ && settledBy_ != Time{} && now >= settledBy_) doubt_ = false;
        if (everArrived_ && connections > 0 && now - since_ >= silent_) {
            silent_ = std::min(silent_ * 2, kSilentMost);
            return Act::Silent;
        }
        return Act::None;
    }

private:
    static bool overlap(const Addresses& a, const Addresses& b) {
        return std::any_of(a.begin(), a.end(), [&](const std::string& x) { return std::find(b.begin(), b.end(), x) != b.end(); });
    }

    Addresses madeAt_;         // where discovery listed the name when this connection was made
    bool up_ = false;          // this connection has been up
    bool doubt_ = false;       // it dropped, and discovery hasn't given its new address since
    bool everArrived_ = false;
    Time settledBy_{}, since_{};
    std::chrono::seconds silent_ = kSilentFirst;
};

}  // namespace mosaic
