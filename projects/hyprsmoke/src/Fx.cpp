#include "Fx.hpp"
#include "Border.hpp"
#include "FxShaders.hpp"
#include "GlUtil.hpp"
#include "Shaders.hpp"

#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/debug/log/Logger.hpp>

#include <drm_fourcc.h>

#include <algorithm>
#include <cmath>

using namespace Smoke;
using namespace Smoke::GLUtil;

namespace {
    struct SFxGL {
        bool     ready = false, failed = false;
        GLuint   vao   = 0;
        SProgram prog;

        bool     ensure() {
            if (ready)
                return true;
            if (failed)
                return false;
            if (!linkProgram(prog, Shaders::FX, "fx")) {
                failed = true;
                return false;
            }
            glGenVertexArrays(1, &vao);
            ready = true;
            return true;
        }
        void destroy() {
            if (prog.id)
                glDeleteProgram(prog.id);
            prog.id = 0;
            prog.uniforms.clear();
            if (vao)
                glDeleteVertexArrays(1, &vao);
            vao   = 0;
            ready = false;
        }
    };

    SFxGL& fgl() {
        static SFxGL g;
        return g;
    }

    // Logical px around the trail / head that the glow, arcs and sparks reach.
    float margin(const SFxParams& P) {
        if (P.style == STYLE_PLASMA)
            return std::max(P.head * (1.F + 3.F * P.glow), P.head * 1.9F) * 1.15F + P.width * 10.F * P.glow + 6.F;
        const float headLen = P.head * 2.2F * P.arcs;
        return std::max(headLen * 1.45F, 32.F * std::max(P.chaos, 0.4F)) + 14.F * P.chaos + 30.F * P.glow * 1.4F + 12.F;
    }

    // The monitor-pixel box that is drawn: the logical box, rounded up to
    // 64 px steps so the framebuffer isn't reallocated on every move.
    CBox pixelBoxFor(const CBox& logical, float scale) {
        const double x0 = std::floor(logical.x * scale), y0 = std::floor(logical.y * scale);
        double       w  = std::ceil((logical.x + logical.w) * scale) - x0;
        double       h  = std::ceil((logical.y + logical.h) * scale) - y0;
        w               = std::max(64.0, std::ceil(w / 64.0) * 64.0);
        h               = std::max(64.0, std::ceil(h / 64.0) * 64.0);
        return {x0, y0, w, h};
    }
}

void Smoke::destroyFxGL() {
    fgl().destroy();
}

CFx::CFx(PHLMONITOR monitor) : m_monitor(monitor) {
    ;
}

void CFx::addPoint(const Vector2D& local) {
    m_sim.addPoint({sc<float>(local.x), sc<float>(local.y)}, secs(Clock::now()));
}

void CFx::leave() {
    m_sim.leave();
}

bool CFx::active(Clock::time_point now, const SFxParams& P) const {
    return m_sim.active(secs(now), P);
}

bool CFx::animating(Clock::time_point now, const SFxParams& P) const {
    return m_sim.animating(secs(now), P);
}

std::optional<CBox> CFx::box(const SFxParams& P) const {
    Fx::V2 lo, hi;
    if (!m_sim.bounds(lo, hi))
        return std::nullopt;
    const double m = margin(P);
    return CBox{lo.x - m, lo.y - m, (hi.x - lo.x) + 2 * m, (hi.y - lo.y) + 2 * m};
}

void CFx::damage(const SFxParams& P) {
    const auto MON = m_monitor.lock();
    if (!MON)
        return;
    if (m_drawn)
        g_pHyprRenderer->damageBox(*m_drawn);
    if (!active(Clock::now(), P)) {
        m_drawn.reset();
        return;
    }
    if (auto b = box(P)) {
        // render() may draw a larger, reused framebuffer anchored at the same
        // corner: damage that much.
        CBox px = pixelBoxFor(*b, MON->m_scale);
        px.w    = std::max(px.w * 1.25 + 64.0, m_fbSize.x);
        px.h    = std::max(px.h * 1.25 + 64.0, m_fbSize.y);
        g_pHyprRenderer->damageBox(CBox{px}.scale(1.0 / MON->m_scale).translate(MON->m_position).expand(1));
    }
}

void CFx::render(Render::CRenderContext& ctx, const SFxParams& P) {
    const auto MON = m_monitor.lock();
    if (!MON || MON->m_pixelSize.x < 1 || MON->m_pixelSize.y < 1)
        return;
    const double now = secs(Clock::now());
    m_sim.step(now, P);
    if (!m_sim.active(now, P))
        return;
    const auto logical = box(P);
    if (!logical)
        return;
    if (!fgl().ensure())
        return;

    const float scale = std::max(0.25F, sc<float>(MON->m_scale));
    CBox        pbox  = pixelBoxFor(*logical, scale);
    // Reuse a framebuffer that is already big enough (and not wastefully
    // big): reallocating while the box grows and shrinks costs frames.
    if (m_fb && m_fbSize.x >= pbox.w && m_fbSize.y >= pbox.h && m_fbSize.x * m_fbSize.y <= 3.0 * pbox.w * pbox.h) {
        pbox.w = m_fbSize.x;
        pbox.h = m_fbSize.y;
    } else {
        pbox.w = std::ceil(pbox.w * 1.25 / 64.0) * 64.0; // headroom to grow into
        pbox.h = std::ceil(pbox.h * 1.25 / 64.0) * 64.0;
    }

    const auto F = m_sim.build(now, P, scale, {sc<float>(pbox.x), sc<float>(pbox.y)});

    const size_t       nSeg = F.segs.size();
    std::vector<float> segA(std::max<size_t>(1, nSeg) * 4), segD(std::max<size_t>(1, nSeg) * 4);
    for (size_t i = 0; i < nSeg; ++i) {
        const auto& s   = F.segs[i];
        segA[i * 4 + 0] = s.a.x;
        segA[i * 4 + 1] = s.a.y;
        segA[i * 4 + 2] = s.b.x;
        segA[i * 4 + 3] = s.b.y;
        segD[i * 4 + 0] = s.ia;
        segD[i * 4 + 1] = s.ib;
        segD[i * 4 + 2] = s.sa;
        segD[i * 4 + 3] = s.sb;
    }
    const int          nPart = std::min<int>(F.parts.size() / 4, Fx::MAX_PARTS);
    std::vector<float> parts = F.parts;
    parts.resize(std::max(4, nPart * 4));

    const Vector2D fbSize = {pbox.w, pbox.h};
    {
        Render::GL::CFramebufferBindingGuard fbGuard{Render::GL::g_pHyprOpenGL};
        SRawGlState                          saved;
        saved.save();

        if (!m_fb || fbSize != m_fbSize) {
            m_fb = g_pHyprRenderer->createFB("hyprsmoke fx");
            if (!m_fb || !m_fb->alloc(sc<int>(fbSize.x), sc<int>(fbSize.y), DRM_FORMAT_ABGR8888)) {
                LOG(Log::ERR, "[hyprsmoke] failed to allocate fx framebuffer");
                m_fb = nullptr;
                saved.restore();
                return;
            }
            m_fbSize = fbSize;
        }

        g_pHyprRenderer->disableScissor();
        Render::GL::g_pHyprOpenGL->blend(false);
        glDisable(GL_STENCIL_TEST);
        glBindVertexArray(fgl().vao);

        auto&       G        = fgl().prog;
        const float TEXEL[2] = {1.F / sc<float>(fbSize.x), 1.F / sc<float>(fbSize.y)};
        glUseProgram(G.id);
        glUniform2fv(G.loc("uTexel"), 1, TEXEL);
        glUniform2f(G.loc("uBox"), sc<float>(fbSize.x), sc<float>(fbSize.y));
        glUniform1f(G.loc("uTime"), sc<float>(std::fmod(now, 1000.0)));
        glUniform3fv(G.loc("uColor"), 1, P.rgb);
        glUniform1i(G.loc("uStyle"), P.style == STYLE_PLASMA ? 2 : 1);
        glUniform1i(G.loc("uCount"), sc<int>(nSeg));
        glUniform4fv(G.loc("uSeg"), std::max<int>(1, nSeg), segA.data());
        glUniform4fv(G.loc("uSegD"), std::max<int>(1, nSeg), segD.data());
        glUniform1i(G.loc("uPartCount"), nPart);
        glUniform4fv(G.loc("uPart"), std::max(1, nPart), parts.data());
        glUniform2f(G.loc("uHead"), F.head.x, F.head.y);
        glUniform1f(G.loc("uHeadR"), P.head * scale);
        glUniform1f(G.loc("uHeadI"), F.headI);
        glUniform1f(G.loc("uWidth"), P.width * scale);
        glUniform1f(G.loc("uGlow"), P.glow);
        glUniform1f(G.loc("uScale"), scale);
        glUniform2f(G.loc("uVel"), F.vel.x, F.vel.y);
        glUniform2f(G.loc("uSlosh"), F.slosh.x, F.slosh.y);
        glUniform1f(G.loc("uEnergy"), F.energy);
        glUniform1f(G.loc("uFlash"), F.flash);
        glUniform1f(G.loc("uPhase"), F.phase);
        glUniform1i(G.loc("uStylus"), F.stylus ? 1 : 0);
        drawTo(m_fb);

        saved.restore();
    }

    Render::GL::g_pHyprOpenGL->blend(true);
    Render::GL::g_pHyprOpenGL->renderTexture(ctx, m_fb->getTexture(), pbox, {.a = 1.F, .allowDim = false});
    m_drawn = CBox{pbox}.scale(1.0 / scale).translate(MON->m_position).expand(1);
}

std::vector<UP<IPassElement>> CFxPass::draw(Render::CRenderContext& ctx) {
    if (m_fx)
        m_fx->render(ctx, m_params);
    return {};
}

std::optional<CBox> CFxPass::boundingBox(Render::CRenderContext& ctx) {
    const auto MON = ctx.m_data.pMonitor.lock();
    if (!MON || !m_fx)
        return std::nullopt;
    const auto b = m_fx->box(m_params);
    if (!b)
        return std::nullopt;
    return CBox{pixelBoxFor(*b, MON->m_scale)}.scale(1.0 / MON->m_scale);
}
