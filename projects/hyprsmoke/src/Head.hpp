#pragma once

// One rule for every pointer style (smoke, electric, plasma): how bright the
// head at the pointer is, from how long ago the mouse last moved.
//   moving:            full
//   stopped, idle off: holds a moment, then eases out
//   stopped, idle on:  eases down to a resting glow; with idle_timeout, that
//                      eases out too, idle_timeout ms after the mouse stopped

#include <algorithm>

namespace Smoke {
    inline constexpr float HEAD_HOLD = 0.08F; // s the head holds after the mouse stops
    inline constexpr float HEAD_EASE = 0.25F; // s it takes to ease down / out
    inline constexpr float HEAD_REST = 0.72F; // resting glow, idle on

    inline float easeInOut(float x) {
        x = std::clamp(x, 0.F, 1.F);
        return x * x * (3.F - 2.F * x);
    }

    inline float headVisibility(float sinceMove, bool idle, float idleMs) {
        const float rest = idle ? HEAD_REST : 0.F;
        float       v    = 1.F + (rest - 1.F) * easeInOut((sinceMove - HEAD_HOLD) / HEAD_EASE);
        if (idle && idleMs > 0.F)
            v *= 1.F - easeInOut((sinceMove - idleMs / 1000.F) / HEAD_EASE);
        return v;
    }

    // Still changing (fading) at this moment, so worth redrawing.
    inline bool headChanging(float sinceMove, bool idle, float idleMs) {
        if (sinceMove < HEAD_HOLD + HEAD_EASE + 0.05F)
            return true;
        return idle && idleMs > 0.F && sinceMove > idleMs / 1000.F - 0.02F && sinceMove < idleMs / 1000.F + HEAD_EASE + 0.05F;
    }
}
