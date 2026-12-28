#pragma once

// GLSL ES 3.00 for the "electric" and "plasma" pointer styles. Drawn with
// Shaders::VERT into a small framebuffer around the pointer and its trail;
// coordinates are output px with (0,0) at the box's top-left. Output is
// premultiplied alpha. The motion itself (trail physics, particles, springs)
// is simulated on the CPU in FxSim.hpp; this only lights it up.

namespace Smoke::Shaders {

    inline constexpr const char* FX = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform vec2  uBox;       // box size, px
uniform float uTime;      // seconds, wraps
uniform vec3  uColor;
uniform int   uStyle;     // 1 = electric, 2 = plasma
uniform int   uCount;
uniform vec4  uSeg[80];   // a.xy, b.xy (px)
uniform vec4  uSegD[80];  // brightness at a, at b; path distance at a, at b (px)
uniform int   uPartCount;
uniform vec4  uPart[32];  // plasma wisps: x, y, radius, brightness (px)
uniform vec2  uHead;      // the pointer, px
uniform float uHeadR;     // electric: spark radius; plasma: orb radius (px)
uniform float uHeadI;     // brightness of the head, 0..1
uniform float uWidth;     // electric: bolt core width; plasma: tail radius (px)
uniform float uGlow;      // halo strength
uniform float uScale;     // px per logical px
uniform vec2  uVel;       // pointer velocity, px/s (smoothed)
uniform vec2  uSlosh;     // plasma: core offset from the pointer, px (a lagging spring)
uniform float uEnergy;    // 0..1: eased speed
uniform float uFlash;     // electric: strike flash
uniform float uPhase;     // plasma: filament phase
uniform int   uStylus;    // plasma: 1 = the tail is a stylus stroke (uSegD = width factor a, b; distance a, b)

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), u.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = mat2(0.8, 0.6, -0.6, 0.8) * p * 2.03 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

// Straight colour c at coverage a, over what's already there (premultiplied).
void over(inout vec4 acc, vec3 c, float a) {
    a = clamp(a, 0.0, 1.0);
    acc.rgb = c * a + acc.rgb * (1.0 - a);
    acc.a   = a + acc.a * (1.0 - a);
}

// Light added on top: brightens without covering (alpha grows a little so it
// still shows on light windows).
void add(inout vec4 acc, vec3 c, float a) {
    a = clamp(a, 0.0, 1.0);
    acc.rgb = min(acc.rgb + c * a, vec3(1.0));
    acc.a   = clamp(acc.a + a * 0.6, 0.0, 1.0);
}

vec4 electric(vec2 p) {
    float core = 0.0, glow = 0.0, bloom = 0.0;
    float g    = 7.0 * uScale * max(uGlow, 0.05) * (1.0 + 0.5 * uFlash);
    for (int i = 0; i < 80; ++i) {
        if (i >= uCount) break;
        vec2  a  = uSeg[i].xy;
        vec2  ab = uSeg[i].zw - a;
        float t  = clamp(dot(p - a, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
        float d  = length(p - a - ab * t);
        float I  = mix(uSegD[i].x, uSegD[i].y, t);
        float wf = max(mix(uSegD[i].z, uSegD[i].w, t), 0.05); // channel width factor
        float w  = uWidth * wf * (0.55 + 0.45 * I) * (1.0 + 0.35 * uFlash);
        // a hot channel with a crisp edge, inside a glow that scales with it
        float edge = 1.0 - smoothstep(w * 0.75 - 0.6 * uScale, w * 0.75 + 0.6 * uScale, d);
        core  = max(core, I * max(edge, exp(-d * d / (w * w))));
        glow  = max(glow, I * exp(-d / (g * (0.45 + 0.55 * wf))));
        bloom = max(bloom, I * wf * exp(-d / (g * 4.5)));
    }

    // The spark ball at the pointer: a white-hot point in a flickering corona
    // that swells with speed.
    float r   = length(p - uHead);
    float R   = max(uHeadR, 0.5) * (1.0 + 0.35 * uEnergy);
    float fl  = 0.78 + 0.22 * vnoise(vec2(uTime * 23.0, 3.7));
    float ang = atan(p.y - uHead.y, p.x - uHead.x);
    float cor = fbm(vec2(ang * 2.0, r / R * 1.5 - uTime * 6.0));
    // a white-hot ball with a crisp edge, inside a softer core
    float ball = 1.0 - smoothstep(0.26 * R - 0.7 * uScale, 0.26 * R + 0.7 * uScale, r);
    core  = max(core, uHeadI * max(ball, fl * exp(-r * r / (0.3 * R * R))));
    glow  = max(glow, uHeadI * fl * exp(-r / (0.85 * R)) * (0.6 + 0.6 * cor));
    bloom = max(bloom, uHeadI * exp(-r / (2.6 * R)));

    float lift = 1.0 + 0.6 * uFlash;
    vec4  acc  = vec4(0.0);
    // A faint dark backing, so the light still reads over a white window.
    over(acc, vec3(0.0), glow * 0.22);
    add(acc, uColor * 0.5, bloom * (0.2 + 0.45 * uFlash + 0.12 * uEnergy) * clamp(uGlow, 0.0, 1.5));
    // the strike lights up the air around it
    add(acc, mix(uColor, vec3(1.0), 0.3) * 0.5, bloom * bloom * uFlash * 0.55);
    over(acc, uColor * 0.95 + 0.03, glow * 0.88 * clamp(uGlow, 0.0, 1.5) * lift);
    add(acc, uColor * 0.6, glow * glow * 0.5 * lift);
    over(acc, mix(uColor, vec3(1.0), 0.85), core);
    return acc;
}

vec4 plasma(vec2 p) {
    float R     = max(uHeadR, 1.0) * (1.0 + 0.12 * uEnergy);
    float hi    = uHeadI;
    float speed = length(uVel) / max(uScale, 0.01);
    vec2  dir   = speed > 1.0 ? uVel / length(uVel) : vec2(1.0, 0.0);
    vec2  nrm   = vec2(-dir.y, dir.x);

    // ---- the energy tail: widens and dims as it ages, like smoke ----
    // Cheap pass over the segments for the strongest one here and the glow;
    // the streaming noise is then evaluated once, for that segment only.
    float tglow = 0.0, best = 0.0, bestS = 0.0, bestSide = 0.0, bestW = 1.0;
    for (int i = 0; i < 80; ++i) {
        if (i >= uCount) break;
        vec2  a  = uSeg[i].xy;
        vec2  ab = uSeg[i].zw - a;
        float t  = clamp(dot(p - a, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
        vec2  dv = p - a - ab * t;
        float d2 = dot(dv, dv);
        float I  = max(mix(uSegD[i].x, uSegD[i].y, t), 0.0);
        float w  = uWidth * (0.55 + 1.15 * (1.0 - I)) * (0.7 + 0.3 * I) + 0.3;
        float v  = pow(I, 1.3) * exp(-d2 / (w * w));
        tglow    = max(tglow, I * exp(-sqrt(d2) / (w * 2.0 * max(uGlow, 0.05))));
        if (v > best) {
            best     = v;
            bestS    = mix(uSegD[i].z, uSegD[i].w, t);
            bestSide = dot(dv, normalize(vec2(-ab.y, ab.x) + 1e-5));
            bestW    = w;
        }
    }
    float tail = 0.0;
    if (uStylus == 0 && best > 0.002)
        tail = best * (0.4 + 0.95 * fbm(vec2(bestS / (11.0 * uScale) - uTime * 6.0, bestSide / max(bestW, 0.5) * 1.2 + uTime * 0.7)));

    // ---- stylus: a crisp ribbon, tapered to a point, with a hot core line ----
    float ribbon = 0.0, coreLine = 0.0, sheen = 0.0;
    if (uStylus == 1) {
        tglow = 0.0;
        float bestE = 1e9, bD = 0.0, bW = 0.0, bS = 0.0, bSide = 0.0;
        for (int i = 0; i < 80; ++i) {
            if (i >= uCount) break;
            vec2  a  = uSeg[i].xy;
            vec2  ab = uSeg[i].zw - a;
            float t  = clamp(dot(p - a, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
            vec2  dv = p - a - ab * t;
            float d  = length(dv);
            float wf = max(mix(uSegD[i].x, uSegD[i].y, t), 0.0);
            float w  = uWidth * wf;
            float e  = d - w; // signed distance to the ribbon's edge
            tglow    = max(tglow, min(wf * 2.5, 1.0) * exp(-max(e, 0.0) / (min(uWidth, 6.0 * uScale) * 1.4 * max(uGlow, 0.05))));
            if (e < bestE) {
                bestE = e;
                bD    = d;
                bW    = w;
                bS    = mix(uSegD[i].z, uSegD[i].w, t);
                bSide = dot(dv, normalize(vec2(-ab.y, ab.x) + 1e-5));
            }
        }
        float aa = 0.8 * uScale;
        ribbon   = (1.0 - smoothstep(-aa, aa, bestE)) * smoothstep(0.0, 0.6 * uScale, bW);
        coreLine = (1.0 - smoothstep(-aa, aa, bD - max(bW * 0.36, 0.35 * uScale))) * smoothstep(0.4 * uScale, 1.6 * uScale, bW);
        // energy running down the stroke, away from the orb
        sheen = fbm(vec2(bS / (16.0 * uScale) - uTime * 4.5, bSide / max(bW, 0.5) * 0.8));
    }

    // ---- wisps shed by the orb ----
    float wisp = 0.0;
    for (int i = 0; i < 32; ++i) {
        if (i >= uPartCount) break;
        vec2  d  = p - uPart[i].xy;
        float rr = max(uPart[i].z, 0.5);
        wisp += uPart[i].w * exp(-dot(d, d) / (rr * rr));
    }
    wisp = min(wisp, 1.2) * (0.6 + 0.6 * vnoise(p / (4.0 * uScale) + uTime * 2.0));

    // ---- the orb: a plasma globe, squashed and stretched by its speed ----
    float st     = clamp(speed / 2600.0, 0.0, 0.32);
    vec2  qw     = (p - uHead) / R;
    vec2  q      = vec2(dot(qw, dir) / (1.0 + st), dot(qw, nrm) * (1.0 + 0.55 * st));
    q            = q.x * dir + q.y * nrm;
    float r      = length(q);
    // The core and filaments ride a lagging spring: they slosh behind the
    // pointer and settle back (follow-through).
    vec2  qc     = q - uSlosh / R * 0.8;
    float rc     = length(qc);
    float tt     = uPhase;
    float inside = 1.0 - smoothstep(0.94, 1.04, r);
    float ang    = atan(qc.y, qc.x);
    // Filaments, as in a plasma globe: more of them with more "voltage"
    // (energy), drifting up with the hot gas, pulled toward the direction of
    // motion the way a touch on the glass pulls them (the easier path to
    // ground), and splashing into a bright foot where they meet the glass.
    float fil = 0.0, foot = 0.0;
    float lean = atan(dir.y, dir.x);
    for (int k = 0; k < 8; ++k) {
        float fk   = float(k);
        float on   = k < 5 ? 1.0 : smoothstep(0.15 + 0.2 * (fk - 5.0), 0.45 + 0.2 * (fk - 5.0), uEnergy);
        if (on <= 0.0) continue;
        float ph   = fk * 0.7854 * 1.6 + tt * 0.7 + 0.9 * sin(tt * 1.1 + fk * 2.3);
        // pulled toward the motion (more for some filaments than others), and up
        float pull = uEnergy * (0.35 + 0.35 * sin(fk * 1.9 + 0.5));
        float dl   = lean - ph;
        ph        += atan(sin(dl), cos(dl)) * pull;
        float du   = -1.5708 - ph;
        ph        += atan(sin(du), cos(du)) * 0.12;
        float bend = 1.3 * sin(rc * 3.0 - tt * 2.6 + fk * 1.7) * rc;
        float da   = ang - ph - bend;
        da         = abs(atan(sin(da), cos(da)));
        float wd   = 0.04 + 0.11 * rc;
        float bri  = on * (0.55 + 0.45 * sin(tt * 3.0 + fk * 4.1));
        fil  += exp(-da * da / (wd * wd)) * smoothstep(0.05, 0.3, rc) * bri;
        foot += exp(-da * da / 0.045) * exp(-pow((r - 0.93) / 0.075, 2.0)) * bri;
    }
    fil *= inside * (0.65 + 0.5 * fbm(qc * 3.0 + vec2(tt, -tt * 0.7))) * (1.0 + 0.5 * uEnergy);
    float body  = inside * (0.35 + 0.5 * fbm(q * 2.2 + vec2(tt * 0.5, -tt * 0.35)));
    float rim   = exp(-pow((r - 0.98) / 0.07, 2.0)) * (1.0 + 0.4 * uEnergy);
    float pulse = 0.88 + 0.12 * sin(uTime * 3.2);
    float core  = exp(-rc * rc / 0.045) * pulse;
    float halo  = exp(-max(r - 0.95, 0.0) * 2.4 / max(uGlow * (1.0 + 0.5 * uEnergy), 0.05)) * (1.0 - inside * 0.6);

    // Sparks orbiting the orb on tilted rings.
    float spark = 0.0;
    for (int k = 0; k < 3; ++k) {
        float fk = float(k);
        float a  = tt * (1.8 + 0.5 * fk) + fk * 2.094;
        vec2  o  = vec2(cos(a), sin(a) * 0.38) * (1.45 + 0.12 * fk);
        o        = mat2(cos(fk * 1.05), sin(fk * 1.05), -sin(fk * 1.05), cos(fk * 1.05)) * o;
        vec2  dd = (q - o) * R / uScale;
        float vis = sin(a) > 0.0 ? 1.0 : 1.0 - inside;
        spark += vis * exp(-dot(dd, dd) / 1.6);
    }

    vec4 acc = vec4(0.0);
    over(acc, vec3(0.0), max(max(tglow, wisp * 0.6), halo * hi) * 0.24); // backing for light windows
    over(acc, uColor * 0.9, tglow * 0.6 * clamp(uGlow, 0.0, 1.5));
    add(acc, mix(uColor, vec3(1.0), 0.2), wisp * 0.55);
    over(acc, uColor, halo * 0.55 * hi);
    over(acc, uColor * 0.32 + 0.02, body * 0.92 * hi); // the dark glass
    // The stroke comes out of the glass; it doesn't cover the globe.
    float outside = mix(1.0, smoothstep(0.82, 1.02, r), hi);
    over(acc, mix(uColor, vec3(1.0), 0.35), clamp(tail, 0.0, 1.0) * outside);
    if (uStylus == 1) {
        over(acc, mix(uColor * 0.95, mix(uColor, vec3(1.0), 0.45), sheen), ribbon * outside);
        over(acc, mix(uColor, vec3(1.0), 0.88), coreLine * 0.95 * outside);
    }
    add(acc, mix(uColor, vec3(1.0), 0.4), rim * 0.8 * hi);
    add(acc, mix(uColor, vec3(1.0), 0.55), clamp(fil, 0.0, 1.0) * hi);
    add(acc, mix(uColor, vec3(1.0), 0.7), clamp(foot, 0.0, 1.0) * 0.9 * hi);
    over(acc, mix(uColor, vec3(1.0), 0.85), clamp(core * hi, 0.0, 1.0));
    add(acc, mix(uColor, vec3(1.0), 0.7), clamp(spark, 0.0, 1.0) * hi);
    return acc;
}

void main() {
    vec2 p    = vUv * uBox;
    fragColor = uStyle == 2 ? plasma(p) : electric(p);
}
)";
}
