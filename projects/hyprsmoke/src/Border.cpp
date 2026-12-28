#include "Border.hpp"
#include "GlUtil.hpp"
#include "Shaders.hpp"

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>

#include <drm_fourcc.h>

#include <algorithm>
#include <cmath>

using namespace Smoke;
using namespace Smoke::GLUtil;

// ---------------------------------------------------------------------------
// GL program (separate from the cursor's, so one failing doesn't stop the other)
// ---------------------------------------------------------------------------

namespace {
    struct SBorderGL {
        bool     ready = false, failed = false;
        GLuint   vao   = 0;
        SProgram prog;

        bool     ensure() {
            if (ready)
                return true;
            if (failed)
                return false;
            if (!linkProgram(prog, Shaders::BORDER, "border")) {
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

    SBorderGL& bgl() {
        static SBorderGL g;
        return g;
    }
}

void Smoke::destroyBorderGL() {
    bgl().destroy();
}

// ---------------------------------------------------------------------------
// Decoration
// ---------------------------------------------------------------------------

CSmokeBorder::CSmokeBorder(PHLWINDOW window) : IHyprWindowDecoration(window), m_window(window) {
    ;
}

float CSmokeBorder::extentPx() const {
    const auto W = m_window.lock();
    if (!W || !borderOn())
        return 0.F;
    if (W->backend().traits().suggestsNoBorder || W->backend().traits().overrideRedirect)
        return 0.F;
    return std::max(0.F, currentBorderParams().width) + sc<float>(W->presentation().borderSize());
}

bool CSmokeBorder::wantsSmoke() const {
    const auto W = m_window.lock();
    if (!borderOn() || !validMapped(W) || W->isHidden())
        return false;
    const auto TRAITS = W->backend().traits();
    if (TRAITS.suggestsNoBorder || TRAITS.overrideRedirect)
        return false;
    if (!W->m_ruleApplicator->decorate().valueOrDefault())
        return false;
    if (Fullscreen::controller()->isFullscreen(W))
        return false;
    return true;
}

SDecorationPositioningInfo CSmokeBorder::getPositioningInfo() {
    const double E = extentPx();
    m_extents      = {{E, E}, {E, E}};

    SDecorationPositioningInfo info;
    info.policy         = DECORATION_POSITION_ABSOLUTE;
    info.edges          = DECORATION_EDGE_BOTTOM | DECORATION_EDGE_LEFT | DECORATION_EDGE_RIGHT | DECORATION_EDGE_TOP;
    info.desiredExtents = m_extents;
    info.reserved       = false; // never takes space from the layout
    return info;
}

void CSmokeBorder::onPositioningReply(const SDecorationPositioningReply& reply) {
    ;
}

void CSmokeBorder::updateWindow(PHLWINDOW) {
    ;
}

eDecorationType CSmokeBorder::getDecorationType() {
    return DECORATION_CUSTOM;
}

eDecorationLayer CSmokeBorder::getDecorationLayer() {
    return DECORATION_LAYER_OVER; // on top of the window, so the burn can eat into it
}

uint64_t CSmokeBorder::getDecorationFlags() {
    return DECORATION_NON_SOLID;
}

std::string CSmokeBorder::getDisplayName() {
    return "Hyprsmoke border";
}

void CSmokeBorder::reposition() {
    g_pDecorationPositioner->repositionDeco(this);
    damageEntire();
}

CBox CSmokeBorder::innerBoxGlobal() const {
    const auto W = m_window.lock();
    if (!W)
        return {};
    const auto pos  = W->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    const auto size = W->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    return CBox{pos, size}.expand(W->presentation().borderSize());
}

void CSmokeBorder::damageEntire() {
    const auto W = m_window.lock();
    if (!W)
        return;
    const auto PRES = W->presentation().renderPresentation();
    CBox       box  = innerBoxGlobal().expand(currentBorderParams().width + 2).translate(PRES.workspaceOffset + PRES.floatingOffset);
    g_pHyprRenderer->damageBox(box);
}

void CSmokeBorder::damageBand() {
    const auto W = m_window.lock();
    if (!W)
        return;
    const auto PRES  = W->presentation().renderPresentation();
    const auto SHIFT = PRES.workspaceOffset + PRES.floatingOffset;
    const CBox inner = innerBoxGlobal().translate(SHIFT);
    const auto P     = currentBorderParams();
    const CBox full  = CBox{inner}.expand(P.width + 2);

    CRegion    band{full};
    // The burn and scorch reach this far into the window; leave the rest alone.
    const CBox core = CBox{inner}.expand(-burnReach(P));
    if (core.w > 0 && core.h > 0)
        band.subtract(CRegion{core});
    g_pHyprRenderer->damageRegion(band);
}

void CSmokeBorder::draw(Render::CRenderContext& ctx, PHLMONITOR, float const& a, const Render::SWindowRenderPresentation& presentation) {
    if (!wantsSmoke() || a <= 0.001F)
        return;
    g_pHyprRenderer->addPassElement(ctx, makeUnique<CBorderPass>(self(), a, presentation));
}

void CSmokeBorder::renderPass(Render::CRenderContext& ctx, float a, const Render::SWindowRenderPresentation& presentation) {
    const auto W   = m_window.lock();
    const auto MON = ctx.m_data.pMonitor.lock();
    if (!W || !MON)
        return;

    const SBorderParams P = currentBorderParams();
    if (P.width < 1.F)
        return;

    // Ease the smoke toward full strength when focused, faint when not.
    const auto  now    = Clock::now();
    const float dt     = m_lastDraw == Clock::time_point{} ? 1.F : std::chrono::duration<float>(now - m_lastDraw).count();
    m_lastDraw         = now;
    const float target = W == Desktop::focusState()->window() ? 1.F : std::clamp(P.inactiveAlpha, 0.F, 1.F);
    m_focusMix += (target - m_focusMix) * std::clamp(dt * 8.F, 0.F, 1.F);

    // Focus only weakens the smoke; the burnt edge itself stays put.
    const float alpha = a;
    if (alpha <= 0.002F)
        return;

    CBox inner, full, pixelBox;
    if (!pixelBoxes(MON, presentation, inner, full, pixelBox)) {
        m_bgValid = false;
        return;
    }
    // The backdrop was copied just before the window was drawn, this frame.
    const bool CUT = m_bgValid && m_bg && P.cut && !P.burn;
    m_bgValid      = false;

    const float    q      = std::clamp(P.quality, 0.2F, 1.F);
    const Vector2D fbSize = {std::max(8.0, std::round(pixelBox.w * q)), std::max(8.0, std::round(pixelBox.h * q))};

    if (!bgl().ensure())
        return;

    {
        Render::GL::CFramebufferBindingGuard fbGuard{Render::GL::g_pHyprOpenGL};
        SRawGlState                          saved;
        saved.save();

        if (!m_fb || fbSize != m_fbSize) {
            m_fb = g_pHyprRenderer->createFB("hyprsmoke border");
            if (!m_fb || !m_fb->alloc(sc<int>(fbSize.x), sc<int>(fbSize.y), DRM_FORMAT_ABGR8888)) {
                LOG(Log::ERR, "[hyprsmoke] failed to allocate border framebuffer");
                m_fb = nullptr;
                saved.restore();
                return;
            }
            m_fbSize = fbSize;
        }

        g_pHyprRenderer->disableScissor();
        Render::GL::g_pHyprOpenGL->blend(false);
        glDisable(GL_STENCIL_TEST);
        glBindVertexArray(bgl().vao);

        auto&       G       = bgl().prog;
        const float RADIUS  = W->presentation().rounding() > 0 ? W->presentation().rounding() + W->presentation().borderSize() : 0.F;
        const float TEXEL[2] = {1.F / sc<float>(fbSize.x), 1.F / sc<float>(fbSize.y)};

        glUseProgram(G.id);
        glUniform2fv(G.loc("uTexel"), 1, TEXEL);
        glUniform2f(G.loc("uFull"), sc<float>(full.w), sc<float>(full.h));
        glUniform4f(G.loc("uInner"), P.width, P.width, sc<float>(inner.w), sc<float>(inner.h));
        glUniform1f(G.loc("uRadius"), RADIUS);
        glUniform1f(G.loc("uBand"), P.width);
        glUniform1f(G.loc("uTime"), borderTime());
        glUniform3fv(G.loc("uColor"), 1, P.rgb);
        glUniform1f(G.loc("uIntensity"), P.intensity);
        glUniform1f(G.loc("uSpeed"), P.speed);
        glUniform1f(G.loc("uTurb"), P.turbulence);
        glUniform1f(G.loc("uScale"), P.scale);
        glUniform1f(G.loc("uDepth"), std::max(0.F, P.depth));
        glUniform1f(G.loc("uStyle"), P.burn ? 1.F : 0.F);
        glUniform1f(G.loc("uActive"), m_focusMix);
        glUniform1f(G.loc("uChar"), P.charAmt);
        glUniform1f(G.loc("uEmber"), P.ember);
        glUniform1f(G.loc("uCut"), CUT ? 1.F : 0.F);
        if (CUT)
            bindTex(0, m_bg);
        glUniform1i(G.loc("uBg"), 0);
        drawTo(m_fb);

        saved.restore();
    }

    Render::GL::g_pHyprOpenGL->blend(true);
    Render::GL::g_pHyprOpenGL->renderTexture(ctx, m_fb->getTexture(), pixelBox, {.a = alpha, .allowDim = false});
}

bool CSmokeBorder::pixelBoxes(PHLMONITOR mon, const Render::SWindowRenderPresentation& presentation, CBox& inner, CBox& full, CBox& pixelBox) const {
    // Boxes in monitor-local logical px, and the whole box in physical px.
    inner = innerBoxGlobal().translate(presentation.workspaceOffset + presentation.floatingOffset - mon->m_position);
    full  = CBox{inner}.expand(currentBorderParams().width);
    if (inner.w < 1 || inner.h < 1)
        return false;
    pixelBox = CBox{full}.scale(mon->m_scale).round();
    return pixelBox.w >= 1 && pixelBox.h >= 1;
}

void CSmokeBorder::captureBackdrop(Render::CRenderContext& ctx, const Render::SWindowRenderPresentation& presentation) {
    m_bgValid      = false;
    const auto W   = m_window.lock();
    const auto MON = ctx.m_data.pMonitor.lock();
    if (!W || !MON || !wantsSmoke())
        return;
    const SBorderParams P = currentBorderParams();
    if (!P.cut || P.burn || P.depth <= 0.F || P.width < 1.F)
        return;
    // The copy below assumes the target's pixels line up with the monitor.
    if (MON->m_transform != WL_OUTPUT_TRANSFORM_NORMAL)
        return;

    CBox inner, full, pixelBox;
    if (!pixelBoxes(MON, presentation, inner, full, pixelBox))
        return;

    const int BW = sc<int>(pixelBox.w), BH = sc<int>(pixelBox.h);
    if (!m_bg || m_bg->m_size != Vector2D{sc<double>(BW), sc<double>(BH)}) {
        m_bg = g_pHyprRenderer->createFB("hyprsmoke backdrop");
        if (!m_bg || !m_bg->alloc(BW, BH, DRM_FORMAT_ABGR8888)) {
            LOG(Log::ERR, "[hyprsmoke] failed to allocate backdrop framebuffer");
            m_bg = nullptr;
            return;
        }
    }
    const auto GLBG = dynamic_cast<Render::GL::CGLFramebuffer*>(m_bg.get());
    if (!GLBG)
        return;

    GLint target = 0, prevRead = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevRead);
    GLint vp[4] = {};
    glGetIntegerv(GL_VIEWPORT, vp);
    const GLboolean SCISSOR = glIsEnabled(GL_SCISSOR_TEST);

    // Framebuffer rows run bottom-up; the box is top-down.
    const int  X0 = sc<int>(pixelBox.x);
    const int  Y0 = sc<int>(MON->m_pixelSize.y) - sc<int>(pixelBox.y) - BH;

    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLBG->getFBID());
    glBlitFramebuffer(X0, Y0, X0 + BW, Y0 + BH, 0, 0, BW, BH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prevRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (SCISSOR)
        glEnable(GL_SCISSOR_TEST);

    m_bgValid = true;
}

// ---------------------------------------------------------------------------
// Backdrop decoration: under the window, copies what's behind its edge
// ---------------------------------------------------------------------------

CSmokeBackdrop::CSmokeBackdrop(PHLWINDOW window, WP<IHyprWindowDecoration> border) : IHyprWindowDecoration(window), m_border(std::move(border)) {
    ;
}

SDecorationPositioningInfo CSmokeBackdrop::getPositioningInfo() {
    SDecorationPositioningInfo info;
    info.policy   = DECORATION_POSITION_ABSOLUTE;
    info.edges    = DECORATION_EDGE_BOTTOM | DECORATION_EDGE_LEFT | DECORATION_EDGE_RIGHT | DECORATION_EDGE_TOP;
    info.reserved = false;
    return info;
}

void CSmokeBackdrop::onPositioningReply(const SDecorationPositioningReply& reply) {
    ;
}

void CSmokeBackdrop::draw(Render::CRenderContext& ctx, PHLMONITOR, float const& a, const Render::SWindowRenderPresentation& presentation) {
    const auto B = m_border.lock();
    if (!B || a <= 0.001F || !sc<CSmokeBorder*>(B.get())->wantsSmoke())
        return;
    // Only the smoke style with cut on uses the copy; skip it (and keep
    // Hyprland's occlusion culling) otherwise.
    const SBorderParams P = currentBorderParams();
    if (!P.cut || P.burn || P.depth <= 0.F)
        return;
    auto pass = makeUnique<CBackdropPass>(m_border, presentation);

    // A window with an active transformer (e.g. hyprimate) is drawn into a
    // framebuffer of its own first, which has nothing behind the window in
    // it. The copy has to come from the main pass instead, where this lands
    // right before the transformed window is composited.
    const auto W = sc<CSmokeBorder*>(B.get())->window();
    if (W && W->effects().hasActiveTransformers()) {
        if (ctx.m_renderingSnapshot || ctx.m_renderingCapture || !ctx.m_currentPass || ctx.m_currentPass == &ctx.m_pass)
            return;
        ctx.m_pass.add(std::move(pass));
        return;
    }
    g_pHyprRenderer->addPassElement(ctx, std::move(pass));
}

eDecorationType CSmokeBackdrop::getDecorationType() {
    return DECORATION_CUSTOM;
}

void CSmokeBackdrop::updateWindow(PHLWINDOW) {
    ;
}

void CSmokeBackdrop::damageEntire() {
    ;
}

eDecorationLayer CSmokeBackdrop::getDecorationLayer() {
    return DECORATION_LAYER_BOTTOM; // before the window, so the copy is what's behind it
}

uint64_t CSmokeBackdrop::getDecorationFlags() {
    return DECORATION_NON_SOLID;
}

std::string CSmokeBackdrop::getDisplayName() {
    return "Hyprsmoke backdrop";
}

CBackdropPass::CBackdropPass(WP<IHyprWindowDecoration> border, const Render::SWindowRenderPresentation& presentation) :
    m_border(std::move(border)), m_presentation(presentation) {
    ;
}

std::vector<UP<IPassElement>> CBackdropPass::draw(Render::CRenderContext& ctx) {
    const auto B = m_border.lock();
    if (B)
        sc<CSmokeBorder*>(B.get())->captureBackdrop(ctx, m_presentation);
    return {};
}

std::optional<CBox> CBackdropPass::boundingBox(Render::CRenderContext& ctx) {
    return std::nullopt; // never culled: the border pass above relies on it
}

// ---------------------------------------------------------------------------
// Pass element
// ---------------------------------------------------------------------------

CBorderPass::CBorderPass(WP<IHyprWindowDecoration> deco, float a, const Render::SWindowRenderPresentation& presentation) :
    m_deco(std::move(deco)), m_a(a), m_presentation(presentation) {
    ;
}

std::vector<UP<IPassElement>> CBorderPass::draw(Render::CRenderContext& ctx) {
    const auto D = m_deco.lock();
    if (D)
        sc<CSmokeBorder*>(D.get())->renderPass(ctx, m_a, m_presentation);
    return {};
}

std::optional<CBox> CBorderPass::boundingBox(Render::CRenderContext& ctx) {
    const auto D   = m_deco.lock();
    const auto MON = ctx.m_data.pMonitor.lock();
    if (!D || !MON)
        return std::nullopt;
    const auto W = sc<CSmokeBorder*>(D.get())->window();
    if (!W)
        return std::nullopt;
    const auto pos  = W->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    const auto size = W->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    return CBox{pos, size}
        .expand(W->presentation().borderSize() + currentBorderParams().width)
        .translate(m_presentation.workspaceOffset + m_presentation.floatingOffset - MON->m_position);
}
