// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <chrono>

namespace max75 {

// Tune the gap before each command. An explicit rejection arrives after the
// command was processed, so a longer wait before reading that reply alone
// cannot make the command succeed.
struct LivePacing {
    unsigned pageDelay = 2;
    unsigned tailDelay = 2;
    unsigned betweenFrames = 0;
    bool fallback = false;

    void beginFrame() { cleanFrame = true; }

    void acknowledged(bool header, bool firstReply, bool compact) {
        cleanFrame &= firstReply;
        if (!compact) return;
        auto& streak = header ? cleanHeaders : cleanApplies;
        auto& delay = header ? betweenFrames : tailDelay;
        const unsigned minimum = header ? 0 : 2;
        if (!firstReply) streak = 0;
        else if (++streak >= 80) {
            if (delay > minimum) --delay;
            streak = 0;
        }
    }

    unsigned rejected(bool header) {
        cleanFrame = false;
        auto& streak = header ? cleanHeaders : cleanApplies;
        auto& delay = header ? betweenFrames : tailDelay;
        streak = 0;
        delay = std::min(6u, delay + 1);
        return std::max(2u, delay);
    }

    void failed(bool header, bool compact,
                std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) {
        interrupt();
        if (!compact) return;
        if (now - lastFailure > std::chrono::seconds(15)) failures = 0;
        lastFailure = now;
        ++failures;
        if (failures >= 2 && !header) pageDelay = 3;
        if (failures >= 3) fallback = true;
    }

    // After sustained clean playback, restore compact timing and allow
    // another compact attempt even if the connection has not changed.
    bool completed(bool compact) {
        if (!cleanFrame) {
            cleanFrames = 0;
            return false;
        }
        if (++cleanFrames < 180) return false;
        cleanFrames = 0;
        failures = 0;
        if (compact) pageDelay = 2;
        if (!fallback) return false;
        fallback = false;
        return true;
    }

    void interrupt() {
        cleanHeaders = cleanApplies = cleanFrames = 0;
        cleanFrame = false;
    }

private:
    unsigned cleanHeaders = 0;
    unsigned cleanApplies = 0;
    unsigned cleanFrames = 0;
    unsigned failures = 0;
    bool cleanFrame = false;
    std::chrono::steady_clock::time_point lastFailure{};
};

} // namespace max75
