#pragma once

// The motion behind the "electric" and "plasma" pointer styles, kept free of
// Hyprland types so test/fxpreview.cpp can run the very same simulation.
//
// What makes the smoke style feel alive is physics: momentum, swirl, follow-
// through after the mouse stops, and a gradual fade. The same ideas drive
// these two styles:
//   - trail nodes keep some of the mouse's momentum, feel drag, and are pushed
//     around by a slowly changing flow field (curl-like noise), so the tail
//     swings, curls and spreads instead of being pinned to the exact path;
//   - particles: electric sheds sparks (drawn as motion streaks), plasma
//     sheds wisps of energy;
//   - springs: speed feeds a critically damped "energy" level (brighter,
//     faster, bigger while moving, easing back after), and the plasma core is
//     a loosely sprung follower that sloshes behind the pointer and settles
//     (secondary motion, follow-through);
//   - the bolt's joints wander with smooth noise in time, keyed to fixed
//     distances along the path so they move with it instead of sliding; forks
//     grow and fade over their lifetime instead of popping.
// All positions are monitor-local logical px; build() converts to output px.

#include "FxGeom.hpp"
#include "Head.hpp"

#include <deque>

namespace Smoke::Fx {

    enum eStyle : uint8_t {
        STYLE_SMOKE    = 0,
        STYLE_ELECTRIC = 1,
        STYLE_PLASMA   = 2,
    };

    struct SFxParams {
        eStyle style    = STYLE_ELECTRIC;
        float  rgb[3]   = {0.48F, 0.64F, 0.97F};
        bool   idle     = false; // the head stays lit while the mouse is still
        float  idleMs   = 0.F;   // ... for this long, then fades out (0 = for good)
        float  fade     = 0.35F; // seconds of trail
        float  width    = 3.F;   // electric: bolt core width; plasma: tail radius (logical px)
        float  head     = 9.F;   // electric: spark radius; plasma: orb radius (logical px)
        float  glow     = 1.F;
        float  chaos    = 1.F;   // electric: how jagged
        float  branches = 1.F;   // electric: how many forks
        float  arcs     = 1.F;   // electric: arc length out of the pointer, x head
        float  flicker  = 14.F;  // electric: re-strikes per second
        float  swirl    = 1.F;   // plasma: filament speed
        float  sparks   = 1.F;   // particles shed (sparks / wisps), x
        float  drift    = 1.F;   // how much the trail swirls and drifts, x
        bool   stylus   = true;  // plasma: the tail is a crisp, tapered stylus stroke (false = drifting energy)
        float  thinning = 0.35F; // plasma stylus: how much faster strokes get thinner (0 - 1), like pen pressure
        float  streamline = 0.4F; // plasma stylus: input smoothing (0 - 0.9)
    };

    inline constexpr int MAX_PARTS = 32;

    // What the shader gets, in output px.
    struct SFxFrame {
        std::vector<SSeg>  segs;
        std::vector<float> parts; // x, y, radius, brightness
        V2                 head;
        float              headI  = 0.F;
        V2                 vel;          // smoothed pointer velocity, px/s
        V2                 slosh;        // plasma core offset from the pointer, px
        float              energy = 0.F; // 0..1, eased speed
        float              flash  = 0.F; // electric: strike flash
        float              phase  = 0.F; // plasma: filament phase (integrated, so speed changes never jump)
        float              spin   = 0.F; // electric: arc rotation (integrated)
        float              tailLen = 0.F; // plasma stylus: stroke length, px
        bool               stylus = false;
    };

    // Smooth 1D value noise in [-1, 1]; ch picks an independent channel.
    inline float smooth1(uint32_t ch, float x) {
        const float fl = std::floor(x);
        const float f  = x - fl;
        const float u  = f * f * (3.F - 2.F * f);
        const auto  i  = uint32_t(int32_t(fl));
        const float a  = unitf(hash(ch * 0x9E3779B9U ^ i));
        const float b  = unitf(hash(ch * 0x9E3779B9U ^ (i + 1)));
        return (a + (b - a) * u) * 2.F - 1.F;
    }

    inline float smooth2(uint32_t ch, float x, float y) {
        const float fx = std::floor(x), fy = std::floor(y);
        const float tx = x - fx, ty = y - fy;
        const float ux = tx * tx * (3.F - 2.F * tx), uy = ty * ty * (3.F - 2.F * ty);
        auto        h  = [&](int32_t ix, int32_t iy) { return unitf(hash(ch * 0x9E3779B9U ^ hash(uint32_t(ix) * 0x85EBCA6BU ^ uint32_t(iy) * 0xC2B2AE35U))); };
        const auto  ix = int32_t(fx), iy = int32_t(fy);
        const float a = h(ix, iy), b = h(ix + 1, iy), c = h(ix, iy + 1), d = h(ix + 1, iy + 1);
        return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
    }

    // A slowly turning flow field: unit direction at p, time t.
    inline V2 flow(V2 p, float t) {
        const float a = smooth2(77, p.x / 70.F + t * 0.21F, p.y / 70.F - t * 0.17F) * 6.2832F * 1.6F;
        return {std::cos(a), std::sin(a)};
    }

    class CFxSim {
      public:
        struct SNode {
            V2       p, v;
            double   t   = 0.0;
            double   odo = 0.0; // path distance travelled when this node was laid
            uint32_t serial = 0;
            float    press  = 1.F; // stylus: simulated pen pressure (width), from speed
        };
        struct SPart {
            V2       p, v;
            float    age = 0.F, life = 0.5F, size = 1.F;
        };

        void addPoint(V2 p, double t) {
            if (m_hasHead && (p - m_head).len() > 600.F) {
                m_nodes.clear(); // a warp: don't draw across the screen
                m_vel = {};
                m_hasHead = false;
            }
            if (!m_hasHead) {
                m_follow  = p;
                m_followV = {};
            }
            const double d   = m_hasHead ? (p - m_head).len() : 0.F;
            const double dtE = std::max(t - m_lastEvent, 1.0 / 500.0);
            if (m_hasHead && t - m_lastEvent < 0.1) {
                const V2 inst = (p - m_head) * float(1.0 / dtE);
                m_vel         = m_vel + (inst - m_vel) * 0.35F;
            }
            m_odo += d;
            m_head      = p;
            m_hasHead   = true;
            m_lastEvent = t;
            m_lastMove  = t;
            if (m_nodes.empty() || (p - m_nodes.back().p).len() >= 1.F || t - m_nodes.back().t > 0.05) {
                // Stylus: streamline the input (each node only goes part of the
                // way to the pointer), which takes the jitter out of the line;
                // simulated pressure thins it when the mouse is fast.
                V2    np    = p;
                float press = 1.F - m_thinning * std::clamp(m_vel.len() / 1800.F, 0.F, 1.F);
                if (m_streamline > 0.F && !m_nodes.empty()) {
                    np    = m_nodes.back().p + (p - m_nodes.back().p) * (1.F - m_streamline);
                    press = m_nodes.back().press + (press - m_nodes.back().press) * 0.3F;
                }
                m_nodes.push_back({np, m_vel * m_inherit, t, m_odo, ++m_serial, press});
            }
            while (m_nodes.size() > 600)
                m_nodes.pop_front();
        }

        void leave() {
            m_hasHead = false;
        }
        bool hasPointer() const {
            return m_hasHead;
        }

        float headIntensity(double now, const SFxParams& P) const {
            if (!m_hasHead)
                return 0.F;
            return Smoke::headVisibility(float(now - m_lastMove), P.idle, P.idleMs);
        }

        bool active(double now, const SFxParams& P) const {
            return !m_nodes.empty() || !m_parts.empty() || headIntensity(now, P) > 0.003F;
        }

        // Moving (draw every frame) rather than just a resting head.
        bool animating(double now, const SFxParams& P) const {
            return !m_nodes.empty() || !m_parts.empty() || (m_hasHead && now - m_lastMove < 0.6) || m_energy > 0.01F ||
                (m_follow - m_head).len() > 0.05F;
        }

        void step(double now, const SFxParams& P) {
            float dt = m_lastStep == 0.0 ? 1.F / 60.F : float(now - m_lastStep);
            m_lastStep = now;
            if (dt <= 0.F)
                return;
            dt = std::min(dt, 0.05F);

            const bool  plasma = P.style == STYLE_PLASMA;
            const float tN     = float(std::fmod(now, 1000.0));
            const bool stylus  = plasma && P.stylus;
            m_inherit          = stylus ? 0.F : plasma ? 0.16F : 0.06F;
            m_streamline       = stylus ? std::clamp(P.streamline, 0.F, 0.9F) : 0.F;
            m_thinning         = stylus ? std::clamp(P.thinning, 0.F, 1.F) : 0.F;

            // Trail: drop what has faded, move the rest.
            const double fade = std::max(P.fade, 0.05F);
            while (!m_nodes.empty() && now - m_nodes.front().t > fade)
                m_nodes.pop_front();
            const float drag  = plasma ? 3.F : 6.F;
            const float force = (stylus ? 0.F : plasma ? 170.F : 45.F) * P.drift; // a stylus line stays where it was drawn
            const float keep  = std::exp(-drag * dt);
            for (size_t i = 0; i + 1 < m_nodes.size(); ++i) { // the newest stays on the pointer
                auto&       n   = m_nodes[i];
                const float age = float((now - n.t) / fade);
                n.v             = n.v * keep + flow(n.p, tN) * (force * age * dt);
                n.p             = n.p + n.v * dt;
            }

            // The pointer's speed eases off once the mouse stops.
            if (now - m_lastEvent > 0.03)
                m_vel = m_vel * std::exp(-12.F * dt);
            const float speed = m_vel.len();

            // Springs, in small fixed steps so they stay stable at any frame rate.
            float left = dt;
            while (left > 0.F) {
                const float h = std::min(left, 1.F / 240.F);
                left -= h;
                // energy: critically damped toward speed
                const float target = std::clamp(speed / 1400.F, 0.F, 1.F);
                const float w      = 9.F;
                m_energyV += (w * w * (target - m_energy) - 2.F * w * m_energyV) * h;
                m_energy += m_energyV * h;
                // plasma core: an underdamped follower of the pointer
                const float wf = 15.F, zf = 0.38F;
                m_followV      = m_followV + ((m_head - m_follow) * (wf * wf) - m_followV * (2.F * zf * wf)) * h;
                m_follow       = m_follow + m_followV * h;
            }
            m_energy = std::clamp(m_energy, 0.F, 1.2F);
            const V2 off = m_follow - m_head;
            if (off.len() > P.head * 0.5F)
                m_follow = m_head + off.norm() * (P.head * 0.5F);

            // Integrated phases: the speed they turn at may change, the phase never jumps.
            m_phase += dt * P.swirl * (1.F + 1.6F * m_energy);
            m_spin += dt * (2.2F + 5.F * m_energy);

            // Electric: the flash cycle of real lightning. A new flash starts
            // with a stepped leader growing out of the pointer along the path
            // (dim, branched, ~40 ms); then the return stroke: the whole
            // channel blazes and decays in a few tens of ms. The same channel
            // then re-strikes (dart leaders) a few times, 40-80 ms apart, each
            // dimmer and without its branches, and in ~30% of them the
            // channel forges a new path partway down. Then a new flash.
            if (!plasma) {
                if (now >= m_nextStroke) {
                    const double gap = (1.0 / std::clamp(P.flicker, 1.F, 120.F)) * (0.6 + 0.8 * rnd(m_seed, 7 + m_strokeIdx));
                    if (m_strokesLeft <= 0) {
                        m_seed        = hash(m_seed + 0x9E37U);
                        m_seedDev     = m_seed;
                        m_strokeIdx   = 0;
                        m_strokesLeft = 2 + int(rnd(m_seed, 3) * 3.F); // 2-4 re-strikes
                        m_leaderAt    = now;
                        m_strokeAt    = now + 0.04;
                    } else {
                        ++m_strokeIdx;
                        --m_strokesLeft;
                        m_strokeAt = now;
                        if (rnd(m_seed, 20 + m_strokeIdx) < 0.3F)
                            m_seedDev = hash(m_seedDev + 0x51ED27U);
                    }
                    m_nextStroke = m_strokeAt + gap;
                }
                if (now < m_strokeAt) { // the leader is still growing
                    m_leader = std::clamp(float((now - m_leaderAt) / std::max(m_strokeAt - m_leaderAt, 1e-3)), 0.F, 1.F);
                    m_bright = 0.5F;
                    m_flash  = 0.F;
                } else {
                    const float since = float(now - m_strokeAt);
                    const float peak  = std::pow(0.72F, float(m_strokeIdx)); // later strokes are weaker
                    m_leader          = 1.F;
                    m_bright          = 0.45F + 0.55F * peak * std::exp(-since / 0.03F);
                    m_flash           = peak * std::exp(-since / 0.022F) * (0.7F + 0.3F * m_energy);
                }
            }

            // Particles.
            const float hi = headIntensity(now, P);
            for (auto& q : m_parts) {
                q.age += dt;
                q.v = q.v * std::exp(-(plasma ? 2.2F : 4.5F) * dt) + flow(q.p, tN + 3.F) * ((plasma ? 140.F : 30.F) * P.drift * dt);
                q.p = q.p + q.v * dt;
            }
            std::erase_if(m_parts, [](const SPart& q) { return q.age >= q.life; });
            if (m_hasHead && hi > 0.01F && P.sparks > 0.F) {
                const float rate = (plasma ? (speed * 0.022F + 5.F * hi) * (stylus ? 0.45F : 1.F) : speed * 0.03F + 3.5F * hi) * P.sparks;
                m_emit += rate * dt;
                while (m_emit >= 1.F) {
                    m_emit -= 1.F;
                    if (int(m_parts.size()) >= (plasma ? MAX_PARTS : 18))
                        break;
                    const uint32_t s   = hash(++m_partSerial * 0x27D4EB2DU);
                    const float    ang = rnd(s, 1) * 6.2832F;
                    const V2       dir = {std::cos(ang), std::sin(ang)};
                    SPart          q;
                    if (plasma) {
                        q.p    = m_head + dir * (P.head * (0.4F + 0.6F * rnd(s, 2)));
                        q.v    = m_vel * 0.12F + dir * (25.F + 70.F * rnd(s, 3));
                        q.life = 0.45F + 0.6F * rnd(s, 4);
                        q.size = P.head * (0.16F + 0.22F * rnd(s, 5));
                    } else {
                        q.p    = m_head + dir * (P.head * 0.3F);
                        q.v    = m_vel * 0.3F + dir * (110.F + 300.F * rnd(s, 3));
                        q.life = 0.14F + 0.3F * rnd(s, 4);
                        q.size = 1.F;
                    }
                    m_parts.push_back(q);
                }
            } else
                m_emit = 0.F;
        }

        bool bounds(V2& lo, V2& hi) const {
            bool any = false;
            lo       = {1e9F, 1e9F};
            hi       = {-1e9F, -1e9F};
            auto grow = [&](V2 p) {
                lo  = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
                hi  = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
                any = true;
            };
            for (auto& n : m_nodes)
                grow(n.p);
            for (auto& q : m_parts)
                grow(q.p);
            if (m_hasHead)
                grow(m_head);
            return any;
        }

        SFxFrame build(double now, const SFxParams& P, float scale, V2 origin) const {
            SFxFrame F;
            auto     px   = [&](V2 p) { return p * scale - origin; };
            F.headI       = headIntensity(now, P);
            F.head        = px(m_hasHead ? m_head : (m_nodes.empty() ? V2{-1e4F, -1e4F} : m_nodes.back().p));
            F.vel         = m_vel * scale;
            F.slosh       = (m_follow - m_head) * scale;
            F.energy      = std::min(m_energy, 1.F);
            F.flash       = m_flash;
            const float B = m_bright; // electric: flash-cycle brightness
            F.phase       = m_phase;
            F.spin        = m_spin;
            const double fade = std::max(P.fade, 0.05F);
            const float  tN   = float(std::fmod(now, 1000.0));
            auto         life = [&](const SNode& n) { return std::clamp(1.F - float((now - n.t) / fade), 0.F, 1.F); };

            if (P.style == STYLE_PLASMA && P.stylus) {
                F.stylus = true;
                buildStylus(F, now, P, scale, origin);
                for (auto& q : m_parts) {
                    const float k = q.age / q.life;
                    F.parts.insert(F.parts.end(), {px(q.p).x, px(q.p).y, q.size * scale * (0.6F + 0.8F * k), 0.7F * std::sin(k * 3.14159F) * (1.F - k * 0.4F)});
                }
                return F;
            }
            if (P.style == STYLE_PLASMA) {
                // Tail through the nodes, newest first; distance along the path
                // comes from the odometer, so the shader's flowing noise stays put
                // on the path while the path itself drifts.
                if (!m_nodes.empty()) {
                    uint32_t stride = 1;
                    while (m_nodes.size() / stride > size_t(MAX_SEGS - 2))
                        stride *= 2;
                    V2    prev  = F.head;
                    float prevI = life(m_nodes.back()), prevS = 0.F;
                    for (int i = int(m_nodes.size()) - 1; i >= 0 && int(F.segs.size()) < MAX_SEGS; --i) {
                        const auto& n = m_nodes[i];
                        if (i != 0 && n.serial % stride != 0)
                            continue;
                        const V2    p = px(n.p);
                        const float s = float(m_odo - n.odo) * scale;
                        if ((p - prev).len() < 0.5F * scale && i != 0)
                            continue;
                        const float I = life(n);
                        F.segs.push_back({prev, p, prevI, I, prevS, s});
                        prev  = p;
                        prevI = I;
                        prevS = s;
                    }
                }
                for (auto& q : m_parts) {
                    const float k = q.age / q.life;
                    F.parts.insert(F.parts.end(), {px(q.p).x, px(q.p).y, q.size * scale * (0.7F + 1.1F * k), std::sin(k * 3.14159F) * (1.F - k * 0.4F)});
                }
                return F;
            }

            // ---- electric ----
            auto& out = F.segs;
            if (!m_nodes.empty() && m_odo - m_nodes.front().odo > 2.0) {
                // Joints at fixed path distances (multiples of step), newest first.
                const double odoOld = m_nodes.front().odo;
                float       step   = 16.F;
                while (float(m_odo - odoOld) / step > 22.F)
                    step *= 2.F;

                // Position / life at a path distance, between the (drifting) nodes.
                auto at = [&](double odo, V2& p, float& l) {
                    if (odo >= m_nodes.back().odo) {
                        const float span = float(m_odo - m_nodes.back().odo);
                        const float t    = span > 1e-3F ? float(odo - m_nodes.back().odo) / span : 1.F;
                        p                = m_nodes.back().p + (m_head - m_nodes.back().p) * t;
                        l                = life(m_nodes.back());
                        return;
                    }
                    size_t lo = 0, hi = m_nodes.size() - 1;
                    while (hi - lo > 1) {
                        const size_t mid = (lo + hi) / 2;
                        (m_nodes[mid].odo <= odo ? lo : hi) = mid;
                    }
                    const auto& A = m_nodes[lo];
                    const auto& B = m_nodes[hi];
                    const float t = B.odo - A.odo > 1e-3 ? std::clamp(float((odo - A.odo) / (B.odo - A.odo)), 0.F, 1.F) : 0.F;
                    p             = A.p + (B.p - A.p) * t;
                    l             = life(A) + (life(B) - life(A)) * t;
                };

                struct SJ {
                    V2       p;
                    float    l;
                    uint32_t k;
                };
                std::vector<SJ> J;
                J.push_back({m_head, life(m_nodes.back()), 0xFFFFFFFFU});
                for (double o = std::floor(m_odo / step) * step; o > odoOld; o -= step) {
                    if (m_odo - o < step * 0.35)
                        continue;
                    SJ j;
                    at(o, j.p, j.l);
                    j.k = uint32_t(int64_t(std::llround(o / step)));
                    J.push_back(j);
                }
                {
                    SJ j;
                    at(odoOld, j.p, j.l);
                    j.k = uint32_t(int64_t(std::llround(odoOld / step))) + 0x5000U;
                    J.push_back(j);
                }

                // Knock the joints sideways: smooth wander in time plus a part
                // that changes with the flash (the channel's shape).
                const float     devCut = (0.25F + 0.5F * rnd(m_seed, 11)) * float(J.size());
                std::vector<V2> jp(J.size());
                for (size_t i = 0; i < J.size(); ++i) {
                    if (i == 0) {
                        jp[i] = px(J[i].p);
                        continue;
                    }
                    const V2    a   = J[i - 1].p;
                    const V2    b   = i + 1 < J.size() ? J[i + 1].p : J[i].p;
                    // A thunderbolt: hard kinks that mostly alternate sides
                    // (straight runs between them), not a wiggle.
                    const float amp = P.chaos * std::min(step * 0.7F, 20.F) * (0.7F + 0.3F * (1.F - J[i].l));
                    // Past the deviation point, a re-strike may have forged a new path.
                    const uint32_t sd  = float(i) > devCut ? m_seedDev : m_seed;
                    const float    zig = ((J[i].k + (sd & 1U)) % 2U ? 1.F : -1.F) * (0.45F + 0.55F * rnd(sd, J[i].k));
                    const float    off = amp * (0.8F * (rnd(sd, J[i].k + 77U) < 0.18F ? -zig : zig) + 0.2F * smooth1(J[i].k, tN * 5.F));
                    jp[i]           = px(J[i].p + (b - a).perp().norm() * off);
                }
                // The leader grows from the pointer outward; its tip is brightest.
                const size_t reach = std::max<size_t>(1, size_t(std::ceil(m_leader * float(J.size() - 1))));
                for (size_t i = 0; i + 1 < J.size() && i < reach && int(out.size()) + 2 <= MAX_SEGS - 34; ++i) {
                    const float tip = (m_leader < 1.F && i + 1 == reach) ? 1.6F : 1.F;
                    const float ia  = J[i].l * J[i].l * B;
                    const float ib  = std::min(J[i + 1].l * J[i + 1].l * B * tip, 1.F);
                    const uint32_t sd = float(i) > devCut ? m_seedDev : m_seed;
                    const V2    d   = jp[i + 1] - jp[i];
                    // a small crinkle in each straight run
                    const float o   = P.chaos * d.len() * 0.09F * (0.4F * smooth1(J[i].k + 0x777U, tN * 8.F) + 0.6F * srnd(sd, J[i].k + 999U));
                    const V2    mid = (jp[i] + jp[i + 1]) * 0.5F + d.perp().norm() * o;
                    // the channel is thickest at the pointer and tapers along the bolt
                    const float n1  = float(J.size() - 1);
                    const float wa  = 0.32F + 0.68F * std::pow(1.F - float(i) / n1, 0.8F);
                    const float wb  = 0.32F + 0.68F * std::pow(1.F - float(i + 1) / n1, 0.8F);
                    out.push_back({jp[i], mid, ia, (ia + ib) * 0.5F, wa, (wa + wb) * 0.5F});
                    out.push_back({mid, jp[i + 1], (ia + ib) * 0.5F, ib, (wa + wb) * 0.5F, wb});
                }

                // Branches belong to the stepped leader: they grow with it, blaze
                // in the return stroke, and are left dark by the dart leaders
                // that re-strike only the main channel. Picked once per flash.
                const int   nFork = std::clamp(int(std::round(P.branches * 3.F)), 0, 5);
                const float env   = (m_strokeIdx == 0 ? 1.F : 0.22F) * B;
                for (int f = 0; f < nFork && J.size() > 3; ++f) {
                    const uint32_t win = hash(m_seed * 31U + uint32_t(f));
                    if (rnd(win, 1) > 0.85F)
                        continue;
                    const size_t k = 1 + size_t(rnd(win, 2) * float(J.size() - 2));
                    if (J[k].l < 0.25F || k >= reach)
                        continue;
                    const V2    dir = (jp[std::min(k + 1, J.size() - 1)] - jp[k - 1]).norm() * -1.F;
                    const float ang = (0.45F + 0.6F * rnd(win, 3)) * (rnd(win, 4) < 0.5F ? -1.F : 1.F) + 0.25F * smooth1(900U + f, tN * 4.F);
                    const float len = (12.F + 28.F * rnd(win, 5)) * scale * (0.6F + 0.4F * J[k].l) * std::max(P.chaos, 0.4F);
                    jaggedArc(out, jp[k], jp[k] + dir.rot(ang) * len, J[k].l * J[k].l * 0.85F * env, 0.F, 3, len * 0.35F * P.chaos, m_seed ^ (0xF00U + f), 0.45F, 0.1F);
                }
            }

            // Arcs out of the pointer, turning, their length breathing; at
            // rest they flicker in and out smoothly.
            const float headLen = P.head * 2.2F * P.arcs;
            if (F.headI > 0.01F && headLen > 0.F) {
                const bool moving = F.headI > 0.9F;
                const int  nArc   = moving ? 3 : 2;
                for (int a = 0; a < nArc; ++a) {
                    const float ang  = m_spin * (a % 2 ? -1.F : 1.F) * 0.6F + float(a) * (6.2832F / float(nArc)) + 1.2F * smooth1(910U + a, tN * 1.7F);
                    const float len  = headLen * scale * (0.6F + 0.55F * (0.5F + 0.5F * smooth1(920U + a, tN * 8.F)));
                    float       inten = F.headI * 0.95F * (0.55F + 0.45F * std::min(B * 1.3F, 1.F));
                    if (!moving) {
                        const float e = std::clamp(0.5F + 0.9F * smooth1(930U + a, tN * 4.5F), 0.F, 1.F);
                        inten *= e * e;
                    }
                    if (inten < 0.02F)
                        continue;
                    const V2 dir = {std::cos(ang), std::sin(ang)};
                    jaggedArc(out, F.head, F.head + dir * len, inten, 0.F, 3, len * 0.4F * std::max(P.chaos, 0.3F), m_seed ^ (0xA00U + a), 0.6F, 0.12F);
                }
            }

            // Sparks: short streaks along their velocity (motion blur).
            for (auto& q : m_parts) {
                if (int(out.size()) >= MAX_SEGS)
                    break;
                const float k = 1.F - q.age / q.life;
                const V2    p = px(q.p);
                out.push_back({p, p - q.v * (0.028F * scale), k * 0.95F, k * 0.3F, 0.4F, 0.2F});
            }
            if (int(out.size()) > MAX_SEGS)
                out.resize(MAX_SEGS);
            return F;
        }

      private:
        // The stylus stroke: a Catmull-Rom curve through the head and the
        // (thinned) nodes. Each segment end carries its width factor (pressure
        // x taper to a point at the tail x a soft fade-in of the last bit of
        // life) instead of a brightness, and its distance along the stroke.
        void buildStylus(SFxFrame& F, double now, const SFxParams& P, float scale, V2 origin) const {
            if (m_nodes.empty())
                return;
            const double fade = std::max(P.fade, 0.05F);
            struct SC {
                V2    p;
                float s, w;
            };
            std::vector<SC> C;
            uint32_t        stride = 1;
            while (m_nodes.size() / stride > 40)
                stride *= 2;
            auto lifeOf = [&](const SNode& n) { return std::clamp(1.F - float((now - n.t) / fade), 0.F, 1.F); };
            C.push_back({F.head, 0.F, m_nodes.back().press});
            for (int i = int(m_nodes.size()) - 1; i >= 0; --i) {
                const auto& n = m_nodes[i];
                if (i != 0 && n.serial % stride != 0)
                    continue;
                const V2    p = n.p * scale - origin;
                const float d = (p - C.back().p).len();
                if (d < 0.75F * scale && i != 0)
                    continue;
                const float l = lifeOf(n);
                C.push_back({p, C.back().s + d, n.press * (0.35F + 0.65F * std::min(l * 3.F, 1.F))});
            }
            if (C.size() < 2)
                return;
            const float total = std::max(C.back().s, 1.F);
            // Taper: full at the orb, easing to a point at the tail.
            // At the orb the stroke is the orb's full width; pressure thinning
            // only sets in further down.
            for (auto& c : C) {
                const float u   = c.s / total;
                const float lead = std::clamp(c.s / std::max(P.head * scale * 3.F, 1.F), 0.F, 1.F);
                c.w = (1.F + (c.w - 1.F) * lead) * std::pow(std::max(1.F - u, 0.F), 0.85F);
            }
            const int spans = int(C.size()) - 1;
            const int sub   = std::clamp(MAX_SEGS / std::max(spans, 1), 1, 6);
            auto      cr    = [](V2 a, V2 b, V2 c, V2 d, float t) {
                const float t2 = t * t, t3 = t2 * t;
                return (b * 2.F + (c - a) * t + (a * 2.F - b * 5.F + c * 4.F - d) * t2 + (b * 3.F - a - c * 3.F + d) * t3) * 0.5F;
            };
            for (int i = 0; i < spans && int(F.segs.size()) < MAX_SEGS; ++i) {
                const V2 a = C[std::max(i - 1, 0)].p, b = C[i].p, c = C[i + 1].p, d = C[std::min(i + 2, spans)].p;
                V2       prev = b;
                for (int k = 1; k <= sub && int(F.segs.size()) < MAX_SEGS; ++k) {
                    const float t0 = float(k - 1) / sub, t1 = float(k) / sub;
                    const V2    p  = k == sub ? c : cr(a, b, c, d, t1);
                    F.segs.push_back({prev, p, C[i].w + (C[i + 1].w - C[i].w) * t0, C[i].w + (C[i + 1].w - C[i].w) * t1,
                                      C[i].s + (C[i + 1].s - C[i].s) * t0, C[i].s + (C[i + 1].s - C[i].s) * t1});
                    prev = p;
                }
            }
            F.tailLen = total;
        }

        std::deque<SNode>  m_nodes;
        std::vector<SPart> m_parts;
        V2                 m_head, m_vel, m_follow, m_followV;
        bool               m_hasHead   = false;
        double             m_lastEvent = -1.0, m_lastMove = -1e9, m_lastStep = 0.0, m_lastStrike = 0.0;
        double             m_odo = 0.0;
        float              m_inherit = 0.06F, m_streamline = 0.F, m_thinning = 0.F;
        float              m_energy = 0.F, m_energyV = 0.F, m_flash = 0.F, m_phase = 0.F, m_spin = 0.F, m_emit = 0.F;
        // electric flash cycle
        double             m_nextStroke = 0.0, m_strokeAt = 0.0, m_leaderAt = 0.0;
        int                m_strokeIdx = 0, m_strokesLeft = 0;
        uint32_t           m_seedDev = 1;
        float              m_leader = 1.F, m_bright = 1.F;
        uint32_t           m_seed = 1, m_serial = 0, m_partSerial = 0;
    };
}
