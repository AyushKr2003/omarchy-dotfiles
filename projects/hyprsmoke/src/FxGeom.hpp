#pragma once

// Geometry for the "electric" and "plasma" pointer styles, kept free of
// Hyprland types so test/fxpreview.cpp can render the very same thing
// offscreen.
//
// Both styles draw from a list of line segments that the FX shader lights up:
//   electric: a jagged lightning bolt along the recent mouse path, forks off
//             it, and short arcs crackling out of the pointer.
//   plasma:   the mouse path itself, which the shader turns into a flowing
//             energy tail behind the orb.
// Every segment carries a brightness at each end (1 = fresh, 0 = gone) and,
// for the plasma tail, its distance from the pointer along the path.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Smoke::Fx {

    struct V2 {
        float x = 0.F, y = 0.F;
        V2    operator+(V2 o) const { return {x + o.x, y + o.y}; }
        V2    operator-(V2 o) const { return {x - o.x, y - o.y}; }
        V2    operator*(float k) const { return {x * k, y * k}; }
        float len() const { return std::sqrt(x * x + y * y); }
        V2    perp() const { return {-y, x}; }
        V2    norm() const {
            const float l = len();
            return l > 1e-6F ? V2{x / l, y / l} : V2{1.F, 0.F};
        }
        V2 rot(float a) const {
            const float c = std::cos(a), s = std::sin(a);
            return {x * c - y * s, x * s + y * c};
        }
    };

    // A point of the mouse path, oldest first. life: 1 = just now, 0 = expired.
    struct STrailPt {
        V2    p;
        float life = 1.F;
    };

    struct SSeg {
        V2    a, b;
        float ia = 1.F, ib = 1.F; // brightness at a and b
        float sa = 0.F, sb = 0.F; // path distance from the pointer at a and b
    };

    inline constexpr int MAX_SEGS = 80;

    // Small, fast, good-enough hash -> [0, 1).
    inline uint32_t hash(uint32_t x) {
        x ^= x >> 16;
        x *= 0x7feb352dU;
        x ^= x >> 15;
        x *= 0x846ca68bU;
        x ^= x >> 16;
        return x;
    }
    inline float unitf(uint32_t h) {
        return float(h >> 8) / float(1U << 24);
    }
    inline float rnd(uint32_t seed, uint32_t k) {
        return unitf(hash(seed * 0x9E3779B9U + k * 0x85EBCA6BU + 0x632BE5ABU));
    }
    inline float srnd(uint32_t seed, uint32_t k) { // [-1, 1)
        return rnd(seed, k) * 2.F - 1.F;
    }

    // The path resampled to even steps from the pointer backwards: element 0
    // is the pointer. Each point keeps its life and its distance along the path.
    struct SSample {
        V2    p;
        float life = 1.F;
        float s    = 0.F;
    };

    inline std::vector<SSample> resample(const std::vector<STrailPt>& pts, V2 head, float headLife, float step) {
        std::vector<SSample> out;
        out.push_back({head, headLife, 0.F});
        if (pts.empty())
            return out;

        // Walk backwards from the head.
        V2    prev     = head;
        float prevLife = headLife;
        float acc      = 0.F; // distance walked since the last sample
        float s        = 0.F;
        for (int i = int(pts.size()) - 1; i >= 0; --i) {
            const V2    cur     = pts[i].p;
            const float curLife = pts[i].life;
            const float segLen  = (cur - prev).len();
            if (segLen < 1e-4F) {
                prevLife = std::min(prevLife, curLife);
                continue;
            }
            float t0 = 0.F;
            while (acc + segLen * (1.F - t0) >= step) {
                const float need = step - acc;
                t0 += need / segLen;
                const V2    p    = prev + (cur - prev) * t0;
                const float life = prevLife + (curLife - prevLife) * t0;
                s += step;
                out.push_back({p, life, s});
                acc = 0.F;
            }
            acc += segLen * (1.F - t0);
            prev     = cur;
            prevLife = curLife;
        }
        if (acc > step * 0.3F)
            out.push_back({prev, prevLife, s + acc});
        return out;
    }

    inline float pathLength(const std::vector<STrailPt>& pts, V2 head) {
        float l    = 0.F;
        V2    prev = head;
        for (int i = int(pts.size()) - 1; i >= 0; --i) {
            l += (pts[i].p - prev).len();
            prev = pts[i].p;
        }
        return l;
    }

    // One jagged arc from a to b: n pieces, each joint knocked sideways.
    // wa / wb: width factor at a and b (electric keeps it in sa / sb).
    inline void jaggedArc(std::vector<SSeg>& out, V2 a, V2 b, float ia, float ib, int n, float amp, uint32_t seed, float wa = 1.F, float wb = 1.F) {
        const V2 dir  = b - a;
        const V2 side = dir.perp().norm();
        V2       prev = a;
        float    pi   = ia, pw = wa;
        for (int k = 1; k <= n && int(out.size()) < MAX_SEGS; ++k) {
            const float t    = float(k) / float(n);
            V2          p    = a + dir * t;
            const float i    = ia + (ib - ia) * t;
            const float w    = wa + (wb - wa) * t;
            if (k < n) // zigzag: kinks alternate sides
                p = p + side * ((k % 2 ? 1.F : -1.F) * (0.5F + 0.5F * rnd(seed, k)) * amp * std::sin(t * 3.14159F));
            out.push_back({prev, p, pi, i, pw, w});
            prev = p;
            pi   = i;
            pw   = w;
        }
    }

    // Lightning along the path. seed changes a couple of dozen times a
    // second, which re-strikes the bolt in a new shape: that is the flicker.
    //   headLen  arc length out of the pointer, px
    //   chaos    how jagged (0 = straight)
    //   branches how many forks (0 = none)
    //   scale    logical -> output px
    inline std::vector<SSeg> electric(const std::vector<STrailPt>& pts, V2 head, float headI, uint32_t seed, float chaos, float branches, float headLen, float scale) {
        std::vector<SSeg> out;
        out.reserve(MAX_SEGS);

        const float total = pathLength(pts, head);
        if (!pts.empty() && total > 2.F * scale) {
            // ~18 pieces along the bolt, each split once more below.
            const float step = std::clamp(total / 18.F, 6.F * scale, 60.F * scale);
            auto        smp  = resample(pts, head, pts.back().life, step);

            // Knock every joint sideways; the pointer end stays put.
            std::vector<V2> j(smp.size());
            for (size_t k = 0; k < smp.size(); ++k) {
                V2 dir = (k + 1 < smp.size() ? smp[k + 1].p : smp[k].p) - (k > 0 ? smp[k - 1].p : smp[k].p);
                const float amp = chaos * std::min(step * 0.55F, 14.F * scale) * (0.35F + 0.65F * (1.F - smp[k].life));
                j[k]            = k == 0 ? smp[k].p : smp[k].p + dir.perp().norm() * (srnd(seed, 100 + k) * amp);
            }
            for (size_t k = 0; k + 1 < smp.size() && int(out.size()) + 2 <= MAX_SEGS - 12; ++k) {
                const float ia  = smp[k].life * smp[k].life;
                const float ib  = smp[k + 1].life * smp[k + 1].life;
                const V2    mid = (j[k] + j[k + 1]) * 0.5F + (j[k + 1] - j[k]).perp().norm() * (srnd(seed, 300 + k) * chaos * step * 0.22F);
                out.push_back({j[k], mid, ia, (ia + ib) * 0.5F, 0.F, 0.F});
                out.push_back({mid, j[k + 1], (ia + ib) * 0.5F, ib, 0.F, 0.F});
            }

            // Forks: short jagged offshoots from points on the bolt.
            const int nFork = std::clamp(int(std::round(branches * 3.F)), 0, 6);
            for (int f = 0; f < nFork && smp.size() > 3; ++f) {
                if (rnd(seed, 500 + f) > 0.75F)
                    continue; // not every strike forks the same number of times
                const size_t k    = 1 + size_t(rnd(seed, 510 + f) * float(smp.size() - 2));
                const float  life = smp[k].life;
                if (life < 0.25F)
                    continue;
                const V2    dir  = (smp[k + 1 < smp.size() ? k + 1 : k].p - smp[k - 1].p).norm();
                const float ang  = (0.45F + 0.6F * rnd(seed, 520 + f)) * (rnd(seed, 530 + f) < 0.5F ? -1.F : 1.F);
                const float len  = (8.F + 22.F * rnd(seed, 540 + f)) * scale * (0.5F + 0.5F * life) * std::max(chaos, 0.4F);
                const V2    end  = j[k] + dir.rot(ang) * len;
                jaggedArc(out, j[k], end, life * life * 0.8F, 0.F, 3, len * 0.35F * chaos, seed ^ (0xF00 + f));
            }
        }

        // Arcs crackling out of the pointer. While still, fewer and shorter,
        // and they don't fire every time.
        if (headI > 0.01F && headLen > 0.F) {
            const bool  moving = headI > 0.9F;
            const int   nArc   = moving ? 3 : 2;
            const float base   = rnd(seed, 900) * 6.2832F;
            for (int a = 0; a < nArc; ++a) {
                if (!moving && rnd(seed, 910 + a) < 0.4F)
                    continue;
                const float ang = base + float(a) * (6.2832F / float(nArc)) + srnd(seed, 920 + a) * 0.9F;
                const float len = headLen * scale * (0.7F + 0.7F * rnd(seed, 930 + a));
                const V2    end = head + V2{std::cos(ang), std::sin(ang)} * len;
                jaggedArc(out, head, end, headI * 0.95F, 0.F, 3, len * 0.4F * std::max(chaos, 0.3F), seed ^ (0xA00 + a));
            }
        }

        if (int(out.size()) > MAX_SEGS)
            out.resize(MAX_SEGS);
        return out;
    }

    // The plasma tail: the path itself, through the real mouse points (not
    // resampled from the pointer, which would make the chords slide along the
    // path every frame and the tail shimmer). Long paths are thinned by a
    // power-of-two stride on each point's serial number, so the same points
    // stay picked from frame to frame.
    inline std::vector<SSeg> plasmaTail(const std::vector<STrailPt>& pts, const std::vector<uint32_t>& serial, V2 head, float scale) {
        std::vector<SSeg> out;
        if (pts.empty())
            return out;
        uint32_t stride = 1;
        while (pts.size() / stride > size_t(MAX_SEGS - 2))
            stride *= 2;
        V2    prev = head;
        float prevI = pts.back().life, s = 0.F;
        for (int i = int(pts.size()) - 1; i >= 0 && int(out.size()) < MAX_SEGS; --i) {
            if (i != 0 && serial[i] % stride != 0)
                continue;
            const V2    p = pts[i].p;
            const float l = (p - prev).len();
            if (l < 0.5F * scale && i != 0)
                continue;
            out.push_back({prev, p, prevI, pts[i].life, s, s + l});
            s += l;
            prev  = p;
            prevI = pts[i].life;
        }
        return out;
    }
}
