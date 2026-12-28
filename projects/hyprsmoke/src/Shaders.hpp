#pragma once

// GLSL ES 3.00 sources for the smoke simulation.
//
// Every pass draws one oversized triangle, so no vertex buffers are needed.
// Texture space: uv (0,0) is the TOP-left of the monitor (row 0 of each
// framebuffer is the top), which is how Hyprland samples the final texture.
//
// Velocity is stored in velocity-grid texels per second (xy).
// Dye is stored as linear "light" that the display pass tone-maps.

namespace Smoke::Shaders {

    inline constexpr const char* VERT = R"(#version 300 es
precision highp float;
uniform vec2 uTexel;
out vec2 vUv;
out vec2 vL;
out vec2 vR;
out vec2 vT;
out vec2 vB;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = p;
    vL = vUv - vec2(uTexel.x, 0.0);
    vR = vUv + vec2(uTexel.x, 0.0);
    vT = vUv + vec2(0.0, uTexel.y);
    vB = vUv - vec2(0.0, uTexel.y);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

    // Adds the mouse path of this frame: up to MAX_SEGMENTS line segments.
    // Segments use max() rather than sum so joints don't double up.
    inline constexpr int MAX_SEGMENTS = 32;

    inline constexpr const char* SPLAT = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uTarget;
uniform float uAspect;     // width / height
uniform float uRadius;     // in uv-height units
uniform int   uCount;
uniform vec4  uSeg[32];    // a.xy, b.xy in uv
uniform vec4  uVal[32];    // value to add at full weight (rgb, or xy velocity)
uniform float uDissolve;   // 1 = add as-is
void main() {
    vec4 base = texture(uTarget, vUv);
    float best = 0.0;
    vec4  add  = vec4(0.0);
    vec2  p    = vec2(vUv.x * uAspect, vUv.y);
    for (int i = 0; i < 32; ++i) {
        if (i >= uCount) break;
        vec2 a = vec2(uSeg[i].x * uAspect, uSeg[i].y);
        vec2 b = vec2(uSeg[i].z * uAspect, uSeg[i].w);
        vec2 ab = b - a;
        float t = clamp(dot(p - a, ab) / max(dot(ab, ab), 1e-9), 0.0, 1.0);
        vec2 d = p - (a + ab * t);
        float w = exp(-dot(d, d) / (uRadius * uRadius));
        if (w > best) {
            best = w;
            add  = uVal[i];
        }
    }
    fragColor = base + add * best * uDissolve;
}
)";

    inline constexpr const char* ADVECT = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uVelocity;
uniform sampler2D uSource;
uniform vec2  uVelTexel;
uniform float uDt;
uniform float uDissipation;
void main() {
    vec2 coord = vUv - uDt * texture(uVelocity, vUv).xy * uVelTexel;
    vec4 result = texture(uSource, coord);
    fragColor = result / (1.0 + uDissipation * uDt);
}
)";

    inline constexpr const char* CURL = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec2 vL;
in vec2 vR;
in vec2 vT;
in vec2 vB;
out vec4 fragColor;
uniform sampler2D uVelocity;
void main() {
    float L = texture(uVelocity, vL).y;
    float R = texture(uVelocity, vR).y;
    float T = texture(uVelocity, vT).x;
    float B = texture(uVelocity, vB).x;
    fragColor = vec4(0.5 * (R - L - T + B), 0.0, 0.0, 1.0);
}
)";

    inline constexpr const char* VORTICITY = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec2 vL;
in vec2 vR;
in vec2 vT;
in vec2 vB;
out vec4 fragColor;
uniform sampler2D uVelocity;
uniform sampler2D uCurl;
uniform float uCurlStrength;
uniform float uDt;
void main() {
    float L = texture(uCurl, vL).x;
    float R = texture(uCurl, vR).x;
    float T = texture(uCurl, vT).x;
    float B = texture(uCurl, vB).x;
    float C = texture(uCurl, vUv).x;
    vec2 force = 0.5 * vec2(abs(T) - abs(B), abs(R) - abs(L));
    force /= length(force) + 0.0001;
    force *= uCurlStrength * C;
    force.y *= -1.0;
    vec2 vel = texture(uVelocity, vUv).xy + force * uDt;
    vel = clamp(vel, vec2(-2000.0), vec2(2000.0));
    fragColor = vec4(vel, 0.0, 1.0);
}
)";

    inline constexpr const char* DIVERGENCE = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec2 vL;
in vec2 vR;
in vec2 vT;
in vec2 vB;
out vec4 fragColor;
uniform sampler2D uVelocity;
void main() {
    float L = texture(uVelocity, vL).x;
    float R = texture(uVelocity, vR).x;
    float T = texture(uVelocity, vT).y;
    float B = texture(uVelocity, vB).y;
    vec2 C = texture(uVelocity, vUv).xy;
    if (vL.x < 0.0) L = -C.x;
    if (vR.x > 1.0) R = -C.x;
    if (vT.y > 1.0) T = -C.y;
    if (vB.y < 0.0) B = -C.y;
    fragColor = vec4(0.5 * (R - L + T - B), 0.0, 0.0, 1.0);
}
)";

    inline constexpr const char* SCALE = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uTexture;
uniform float uValue;
void main() {
    fragColor = uValue * texture(uTexture, vUv);
}
)";

    inline constexpr const char* PRESSURE = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec2 vL;
in vec2 vR;
in vec2 vT;
in vec2 vB;
out vec4 fragColor;
uniform sampler2D uPressure;
uniform sampler2D uDivergence;
void main() {
    float L = texture(uPressure, vL).x;
    float R = texture(uPressure, vR).x;
    float T = texture(uPressure, vT).x;
    float B = texture(uPressure, vB).x;
    float div = texture(uDivergence, vUv).x;
    fragColor = vec4((L + R + B + T - div) * 0.25, 0.0, 0.0, 1.0);
}
)";

    inline constexpr const char* GRADIENT = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec2 vL;
in vec2 vR;
in vec2 vT;
in vec2 vB;
out vec4 fragColor;
uniform sampler2D uPressure;
uniform sampler2D uVelocity;
void main() {
    float L = texture(uPressure, vL).x;
    float R = texture(uPressure, vR).x;
    float T = texture(uPressure, vT).x;
    float B = texture(uPressure, vB).x;
    vec2 vel = texture(uVelocity, vUv).xy - vec2(R - L, T - B);
    fragColor = vec4(vel, 0.0, 1.0);
}
)";

    // Dye -> premultiplied RGBA. Dense smoke saturates every channel, which
    // turns the core white-hot while thin wisps keep the tint. The tip is a
    // small bright dot at the pointer that is only visible while moving.
    inline constexpr const char* DISPLAY = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform sampler2D uDye;
uniform vec2  uTexel;      // dye texel
uniform float uExposure;
uniform float uGlow;       // halo strength
uniform float uGlowRadius; // in dye texels
uniform float uAspect;
uniform vec2  uTip;        // uv
uniform float uTipRadius;  // uv-height units
uniform vec3  uTipColor;   // premultiplied by tip strength
vec3 dye(vec2 uv) { return max(texture(uDye, uv).rgb, vec3(0.0)); }
void main() {
    vec3 d = dye(vUv);

    // Cheap halo: two rings of taps around the pixel.
    vec3 halo = vec3(0.0);
    for (int i = 0; i < 8; ++i) {
        float a = float(i) * 0.785398 + 0.39;
        vec2  o = vec2(cos(a), sin(a)) * uTexel * uGlowRadius;
        halo += dye(vUv + o) + dye(vUv + o * 2.2);
    }
    halo /= 16.0;

    vec2 t = vec2((vUv.x - uTip.x) * uAspect, vUv.y - uTip.y);
    float tipW = exp(-dot(t, t) / (uTipRadius * uTipRadius));
    float tipHalo = exp(-dot(t, t) / (9.0 * uTipRadius * uTipRadius));
    d += uTipColor * (tipW + 0.25 * tipHalo);

    vec3 core = vec3(1.0) - exp(-d * uExposure);
    vec3 glow = vec3(1.0) - exp(-halo * uExposure * uGlow);
    vec3 c = clamp(core + glow * (1.0 - core), 0.0, 1.0);

    // Alpha below the colour = partly additive, which reads as light.
    float a = clamp(max(core.r, max(core.g, core.b)) * 0.85 + max(glow.r, max(glow.g, glow.b)) * 0.35, 0.0, 1.0);
    fragColor = vec4(c, a);
}
)";


    // Window-border smoke / burn. Drawn over the window (and around it) into a
    // framebuffer covering the window plus the outer band; coordinates are
    // logical px with (0,0) at the top-left. Output is premultiplied alpha.
    //
    // The edge "burns" into the window up to uInner px along a ragged, slowly
    // moving front: past the front the window is charred away, just inside it
    // the paper is scorched, the front itself glows like an ember, and smoke
    // (or flames, in the burn style) pour off it outward up to uBand px
    // outside the window.
    inline constexpr const char* BORDER = R"(#version 300 es
precision highp float;
in vec2 vUv;
out vec4 fragColor;
uniform vec2  uFull;       // whole box, logical px
uniform vec4  uInner;      // window rect inside the box: x, y, w, h
uniform float uRadius;     // corner radius of that rect
uniform float uBand;       // how far the smoke reaches outside the window
uniform float uDepth;      // how far the burn eats into the window
uniform float uTime;
uniform vec3  uColor;
uniform float uIntensity;
uniform float uSpeed;
uniform float uTurb;
uniform float uScale;
uniform float uStyle;      // 0 = smoke, 1 = burn (fire)
uniform float uActive;     // 0..1, focus strength of the smoke / flames
uniform float uChar;       // scorch strength
uniform float uEmber;      // glowing front strength
uniform float uCut;        // 1: the eaten part shows what's behind the window
uniform sampler2D uBg;     // what's behind the window, over this whole box

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash(i);
    float b = hash(i + vec2(1.0, 0.0));
    float c = hash(i + vec2(0.0, 1.0));
    float d = hash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

const mat2 ROT = mat2(0.8, 0.6, -0.6, 0.8);

float fbm(vec2 p) {
    float v = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += amp * vnoise(p);
        p = ROT * p * 2.03 + vec2(1.7, 9.2);
        amp *= 0.5;
    }
    return v;
}

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

vec3 fire(float f) {
    f = clamp(f, 0.0, 1.0);
    return vec3(min(1.0, f * 1.9), pow(f, 1.5) * 1.15, pow(f, 3.5) * 1.1);
}

bool isBurnStyle(float s) {
    return s > 0.5;
}

void over(inout vec4 acc, vec3 c, float a) {
    a = clamp(a, 0.0, 1.0);
    acc.rgb = c * a + acc.rgb * (1.0 - a);
    acc.a   = a + acc.a * (1.0 - a);
}

void main() {
    vec2  p     = vUv * uFull;
    vec2  half_ = uInner.zw * 0.5;
    vec2  lp    = p - (uInner.xy + half_);
    float r     = min(uRadius, min(half_.x, half_.y));
    float d     = sdRoundBox(lp, half_, r); // > 0 outside the window, < 0 inside

    float charW = 6.0 + 0.25 * uDepth;
    if (d < -(uDepth + charW * 5.0 + 2.0)) {
        fragColor = vec4(0.0);
        return;
    }

    // Outward direction, measured from a core rectangle shrunk past
    // everything we draw: that keeps it smooth everywhere we draw (also across
    // the window's real edge and around the corners).
    float coreIn = uDepth + charW * 5.0 + 4.0;
    vec2  core   = max(half_ - coreIn, vec2(0.0));
    vec2  nv     = lp - clamp(lp, -core, core);
    vec2  n      = dot(nv, nv) > 1e-6 ? normalize(nv) : vec2(0.0, -1.0);

    float t  = uTime * uSpeed;
    vec2  sp = p / (52.0 * max(uScale, 0.05));

    vec2  w     = vec2(fbm(sp * 0.8 + vec2(0.0, -t * 0.5)), fbm(sp * 0.8 + vec2(5.2, 1.3) + vec2(t * 0.35, 0.0)));
    // Outward drift as a flow map: two samples whose offsets loop and are
    // cross-faded, so the offset never grows (an ever-growing one would smear
    // the noise wherever the direction turns, i.e. at the corners).
    vec2  base  = sp + uTurb * 1.8 * (w - 0.5) + vec2(0.0, t * 0.3);
    float ph1   = fract(t * 0.6);
    float ph2   = fract(t * 0.6 + 0.5);
    float mixW  = abs(ph1 * 2.0 - 1.0);
    vec2  flowA = base - n * ph1 * 1.5;
    vec2  flowB = base - n * ph2 * 1.5 + vec2(4.3, 2.9);
    float smoke = mix(fbm(flowA * 1.3 + vec2(3.1, 7.7)), fbm(flowB * 1.3 + vec2(3.1, 7.7)), mixW);
    float wisp  = mix(fbm(flowA * 2.4 - vec2(t * 0.2, 0.0)), fbm(flowB * 2.4 - vec2(t * 0.2, 0.0)), mixW);
    float puff  = fbm(sp * 0.45 + vec2(t * 0.12, -t * 0.08));

    // The burn front: how deep into the window the edge has burned here.
    // Big slow shapes so it reads as torn, burnt paper, plus a little fray.
    float lobes = fbm(sp * 0.3 + vec2(11.0 - t * 0.05, t * 0.04));
    float fray  = fbm(sp * 2.2 + w * 0.6);
    float erode = clamp(0.1 + 1.25 * (lobes - 0.3) + 0.3 * (fray - 0.5), 0.04, 1.0);
    float front = -uDepth * erode;
    float dl    = d - front; // > 0 on the burned-away side of the front

    vec4  acc   = vec4(0.0);
    float inWin = 1.0 - smoothstep(-0.5, 0.5, d);
    // Burn style: a crisp torn edge. Smoke style: the edge dissolves softly.
    float soft   = isBurnStyle(uStyle) ? 0.8 : (3.0 + 0.12 * uDepth) * (0.6 + 0.8 * wisp);
    float burned = smoothstep(-soft, soft, dl);
    bool  isBurn = isBurnStyle(uStyle);
    // Smoke style: solid right up to the window's real edge (continuity there).
    float edgeIn = smoothstep(-(3.0 + 0.08 * uDepth), 0.0, d);
    float solid  = isBurn ? burned : max(burned, edgeIn);
    float boxFade = 1.0 - smoothstep(0.8, 1.0, max(d, 0.0) / max(uBand, 1.0));

    // 1. Inside the window, past the front, the paper is gone: charred black.
    // The char doesn't stop at the window's real edge: it fades out raggedly
    // outside it too, so the window's rectangle never shows.
    if (isBurn) {
        vec3  ash    = vec3(0.02, 0.012, 0.01);
        float ashOut = exp(-max(d, 0.0) / max(uBand * (0.15 + 0.35 * smoke), 1.0)) * (0.6 + 0.4 * smoke);
        over(acc, ash, burned * mix(ashOut, 1.0, inWin));
    } else {
        // Smoke style: the eaten part of the window is filled with thick smoke
        // (dark where it's thin, lit by the accent where it's dense).
        // It continues past the window's real edge and thins out there, so
        // the window's rectangle never shows.
        float lit     = smoothstep(0.3, 0.75, smoke * 0.8 + wisp * 0.4);
        vec3  body    = mix(vec3(0.035), uColor * 0.55, lit);
        // Everything here is continuous across the window's real edge (d = 0),
        // so the window's rectangle never shows: solid right at the edge, then
        // outside only the lit smoke carries on and thins out (no dark halo).
        float fadeOut = exp(-max(d, 0.0) / max(uBand * (0.2 + 0.45 * smoke), 1.0)) * boxFade;
        float litOut  = mix(lit, 1.0, exp(-max(d, 0.0) / max(uBand * 0.3 + 0.1 * uDepth, 1.0)));
        float cover   = solid * (d <= 0.0 ? 1.0 : fadeOut * litOut);
        if (uCut > 0.5) {
            // The eaten part of the window is gone: what's behind it shows
            // through, with the smoke drifting over it.
            over(acc, texture(uBg, vUv).rgb, burned * inWin);
            if (d <= 0.0)
                cover = burned * mix(0.15, 0.8, lit);
        }
        over(acc, body, cover);
    }

    // 2. Scorch: the remaining paper browns and darkens toward the front.
    float scorch = (1.0 - solid) * exp(-max(-dl, 0.0) / charW) * (0.55 + 0.45 * fray) * uChar;
    if (isBurn) {
        over(acc, vec3(0.16, 0.06, 0.015), scorch * 0.92 * inWin);
    } else {
        // Smoky haze creeping into the window past the edge.
        vec3 haze = mix(vec3(0.04), uColor * 0.45, smoke);
        over(acc, haze, scorch * 0.8 * smoothstep(0.25, 0.7, smoke + 0.3 * wisp) * inWin);
    }

    // 3. Smoke / flames pouring off the front, outward.
    float reachPx = uBand + (-front);
    float dn      = max(dl, 0.0) / max(reachPx, 1.0);
    float reach   = clamp(0.25 + 1.1 * (puff - 0.3) + 0.5 * (smoke - 0.5) * uTurb, 0.12, 1.0);
    float fall    = exp(-dn / (reach * 0.75));
    float dens    = fall * smoothstep(0.22, 0.72, smoke * 0.8 + wisp * 0.4 + 0.4 * (1.0 - dn)) * burned;
    float boxEdge = 1.0 - smoothstep(0.8, 1.0, max(d, 0.0) / max(uBand, 1.0));
    dens *= boxEdge * uActive;

    float sa = 1.0 - exp(-dens * 2.8 * uIntensity);
    vec3  sc;
    if (isBurn) {
        // Flame tongues: noise stretched along the outward direction, hot at
        // the front, licking outward, then cooling into dark smoke.
        vec2  tongueP = vec2(dot(p, vec2(-n.y, n.x)) / 14.0, dl / 40.0 - t * 1.6) / max(uScale, 0.05);
        float tongue  = fbm(tongueP + w * 0.8);
        float flame   = smoothstep(0.0, 1.0, (tongue + 0.15) - dn * 1.6) * burned;
        float heat    = clamp(flame * 1.25 + dens * 0.25, 0.0, 1.0);
        sc = mix(vec3(0.07, 0.06, 0.06), fire(heat * 0.82), smoothstep(0.05, 0.35, heat));
        sa = max(sa, clamp(flame * 1.3, 0.0, 1.0) * boxEdge * mix(0.55, 1.0, uActive));
    } else {
        sc = uColor * (0.5 + 0.85 * smoke);
    }
    over(acc, sc, sa);

    // 4. The glowing front, flickering.
    float flick = 0.75 + 0.25 * sin(uTime * 6.0 + fray * 20.0);
    float ember = exp(-abs(dl) / (0.9 + 0.015 * uDepth)) * (0.4 + 0.7 * wisp) * flick * uEmber;
    ember *= isBurn ? 1.0 : 0.0; // smoke style: no line, only smoke
    vec3 emberCol = isBurn ? fire(0.62 + 0.18 * wisp) : uColor * 1.3 + vec3(0.15);
    over(acc, emberCol, ember * boxEdge);

    fragColor = acc;
}
)";
}
