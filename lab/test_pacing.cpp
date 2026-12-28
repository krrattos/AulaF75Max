// SPDX-License-Identifier: GPL-2.0-or-later
#include "live_pacing.h"
#include <cassert>

int main() {
    max75::LivePacing pacing;
    auto clean = [&](unsigned frames, bool compact) {
        bool resumed = false;
        for (unsigned i = 0; i < frames; ++i) {
            pacing.beginFrame();
            pacing.acknowledged(true, true, compact);
            pacing.acknowledged(false, true, compact);
            resumed |= pacing.completed(compact);
        }
        return resumed;
    };

    assert(pacing.pageDelay == 2 && pacing.tailDelay == 2 && pacing.betweenFrames == 0);
    for (unsigned i = 0; i < 20; ++i) {
        pacing.rejected(true);
        pacing.rejected(false);
    }
    assert(pacing.betweenFrames == 6 && pacing.tailDelay == 6);
    clean(480, true);
    assert(pacing.betweenFrames == 0 && pacing.tailDelay == 2);

    auto now = std::chrono::steady_clock::now();
    pacing.failed(false, true, now);
    pacing.failed(false, true, now);
    assert(pacing.pageDelay == 3 && !pacing.fallback);
    pacing.failed(false, true, now);
    assert(pacing.fallback);
    assert(!clean(179, false));
    pacing.beginFrame();
    pacing.acknowledged(true, false, false);
    pacing.acknowledged(false, true, false);
    assert(!pacing.completed(false));
    assert(pacing.fallback);
    assert(clean(180, false));
    assert(!pacing.fallback);
    clean(180, true);
    assert(pacing.pageDelay == 2);
}
