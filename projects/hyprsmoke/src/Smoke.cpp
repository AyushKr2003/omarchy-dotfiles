#include "Smoke.hpp"
#include "Shaders.hpp"
#include "GlUtil.hpp"
#include "Head.hpp"

#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/types.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/debug/log/Logger.hpp>

#include <drm_fourcc.h>

#include <algorithm>
#include <cmath>

using namespace Smoke;

// ---------------------------------------------------------------------------
// GL programs
// ---------------------------------------------------------------------------

GLint SProgram::loc(const char* name) {
    auto it = uniforms.find(name);
    if (it != uniforms.end())
        return it->second;
    const GLint L = glGetUniformLocation(id, name);
    uniforms.emplace(name, L);
    return L;
}

static GLuint compileShader(GLenum type, const char* src, const char* label) {
    const GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        LOG(Log::ERR, "[hyprsmoke] shader '{}' failed: {}", label, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Smoke::linkProgram(SProgram& out, const char* frag, const char* label) {
    const GLuint vs = compileShader(GL_VERTEX_SHADER, Shaders::VERT, label);
    const GLuint fs = compileShader(GL_FRAGMENT_SHADER, frag, label);
    if (!vs || !fs) {
        if (vs)
            glDeleteShader(vs);
        if (fs)
            glDeleteShader(fs);
        return false;
    }
    const GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        LOG(Log::ERR, "[hyprsmoke] program '{}' link failed: {}", label, log);
        glDeleteProgram(p);
        return false;
    }
    out.id = p;
    out.uniforms.clear();
    return true;
}

SGLResources& Smoke::gl() {
    static SGLResources res;
    return res;
}

bool SGLResources::ensure() {
    if (ready)
        return true;
    if (failed)
        return false;

    bool ok = true;
    ok      = ok && linkProgram(splat, Shaders::SPLAT, "splat");
    ok      = ok && linkProgram(advect, Shaders::ADVECT, "advect");
    ok      = ok && linkProgram(curl, Shaders::CURL, "curl");
    ok      = ok && linkProgram(vorticity, Shaders::VORTICITY, "vorticity");
    ok      = ok && linkProgram(divergence, Shaders::DIVERGENCE, "divergence");
    ok      = ok && linkProgram(scale, Shaders::SCALE, "scale");
    ok      = ok && linkProgram(pressure, Shaders::PRESSURE, "pressure");
    ok      = ok && linkProgram(gradient, Shaders::GRADIENT, "gradient");
    ok      = ok && linkProgram(display, Shaders::DISPLAY, "display");

    if (!ok) {
        failed = true;
        destroy();
        return false;
    }

    glGenVertexArrays(1, &vao);
    ready = true;
    return true;
}

void SGLResources::destroy() {
    for (auto* p : {&splat, &advect, &curl, &vorticity, &divergence, &scale, &pressure, &gradient, &display}) {
        if (p->id)
            glDeleteProgram(p->id);
        p->id = 0;
        p->uniforms.clear();
    }
    if (vao)
        glDeleteVertexArrays(1, &vao);
    vao   = 0;
    ready = false;
}

using namespace Smoke::GLUtil;

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------

CSim::CSim(PHLMONITOR monitor) : m_monitor(monitor) {
    ;
}

CSim::~CSim() {
    // Framebuffers release their GL objects in their own destructors.
}

void CSim::queueSegment(const Vector2D& a, const Vector2D& b) {
    m_segments.push_back({a, b});
}

void CSim::setTip(std::optional<Vector2D> pos) {
    m_tip = pos;
    if (pos)
        m_lastMove = Clock::now();
}

bool CSim::simulating(Clock::time_point now) const {
    return now < m_activeUntil || !m_segments.empty();
}

bool CSim::active(Clock::time_point now, const SParams& P) const {
    if (simulating(now))
        return true;
    return m_tip && P.tip > 0.F && headVisibility(std::chrono::duration<float>(now - m_lastMove).count(), P.idle, P.idleMs) > 0.003F;
}

bool CSim::headChanging(Clock::time_point now, const SParams& P) const {
    return m_tip && Smoke::headChanging(std::chrono::duration<float>(now - m_lastMove).count(), P.idle, P.idleMs);
}

std::optional<CBox> CSim::headBox(const SParams& P) const {
    const auto MON = m_monitor.lock();
    if (!MON || !m_tip)
        return std::nullopt;
    const double r = std::max(P.tipSize, 0.5F) * 4.0 + 8.0;
    return CBox{m_tip->x - r, m_tip->y - r, 2 * r, 2 * r}.translate(MON->m_position);
}

void CSim::markActive(Clock::time_point now, float fadeSeconds) {
    // Simulate a bit past the visual fade so the last wisps don't pop.
    const auto until = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(std::max(fadeSeconds, 0.2F) * 1.6F));
    m_activeUntil    = std::max(m_activeUntil, until);
}

void CSim::reset() {
    m_vel        = {};
    m_dye        = {};
    m_pressure   = {};
    m_curl       = nullptr;
    m_div        = nullptr;
    m_out        = nullptr;
    m_velSize    = {};
    m_dyeSize    = {};
    m_needsClear = true;
}

bool CSim::ensureTargets(const Vector2D& velSize, const Vector2D& dyeSize) {
    if (m_out && velSize == m_velSize && dyeSize == m_dyeSize)
        return true;

    reset();

    auto make = [](const char* name, const Vector2D& size, uint32_t fmt) -> SP<Render::IFramebuffer> {
        auto fb = g_pHyprRenderer->createFB(name);
        if (!fb || !fb->alloc(sc<int>(size.x), sc<int>(size.y), fmt))
            return nullptr;
        return fb;
    };

    constexpr uint32_t F16 = DRM_FORMAT_ABGR16161616F;
    for (int i = 0; i < 2; ++i) {
        m_vel[i]      = make("hyprsmoke velocity", velSize, F16);
        m_dye[i]      = make("hyprsmoke dye", dyeSize, F16);
        m_pressure[i] = make("hyprsmoke pressure", velSize, F16);
    }
    m_curl = make("hyprsmoke curl", velSize, F16);
    m_div  = make("hyprsmoke divergence", velSize, F16);
    m_out  = make("hyprsmoke output", dyeSize, DRM_FORMAT_ABGR8888);

    const bool ok = m_vel[0] && m_vel[1] && m_dye[0] && m_dye[1] && m_pressure[0] && m_pressure[1] && m_curl && m_div && m_out;
    if (!ok) {
        LOG(Log::ERR, "[hyprsmoke] failed to allocate simulation framebuffers");
        reset();
        return false;
    }

    m_velSize    = velSize;
    m_dyeSize    = dyeSize;
    m_needsClear = true;
    return true;
}

void CSim::clearAll() {
    glClearColor(0.F, 0.F, 0.F, 0.F);
    for (auto* arr : {&m_vel, &m_dye, &m_pressure}) {
        for (auto& fb : *arr) {
            fb->bind();
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    for (auto* fb : {&m_curl, &m_div, &m_out}) {
        (*fb)->bind();
        glClear(GL_COLOR_BUFFER_BIT);
    }
    m_needsClear = false;
}

void CSim::step(const SParams& P, float dt) {
    const auto  MON    = m_monitor.lock();
    const float W      = std::max(1.0, MON->m_size.x);
    const float H      = std::max(1.0, MON->m_size.y);
    const float ASPECT = W / H;
    const float VTX[2] = {1.F / sc<float>(m_velSize.x), 1.F / sc<float>(m_velSize.y)};
    const float DTX[2] = {1.F / sc<float>(m_dyeSize.x), 1.F / sc<float>(m_dyeSize.y)};
    auto&       G      = gl();

    // ---- splats: this frame's mouse path ----
    if (!m_segments.empty()) {
        // Merge down to the shader's limit, keeping the path shape.
        while (m_segments.size() > sc<size_t>(Shaders::MAX_SEGMENTS)) {
            std::vector<SSegment> merged;
            merged.reserve(m_segments.size() / 2 + 1);
            for (size_t i = 0; i < m_segments.size(); i += 2) {
                if (i + 1 < m_segments.size())
                    merged.push_back({m_segments[i].a, m_segments[i + 1].b});
                else
                    merged.push_back(m_segments[i]);
            }
            m_segments = std::move(merged);
        }

        const Vector2D frameDelta = m_segments.back().b - m_segments.front().a;
        const Vector2D velPx      = frameDelta / std::max(dt, 1.F / 240.F); // logical px / s
        // logical px/s -> velocity-grid texels/s
        const float vx = sc<float>(velPx.x * (m_velSize.x / W)) * P.force;
        const float vy = sc<float>(velPx.y * (m_velSize.y / H)) * P.force;

        const int   N = sc<int>(m_segments.size());
        std::vector<float> seg(N * 4), velVal(N * 4), dyeVal(N * 4);
        for (int i = 0; i < N; ++i) {
            const auto& s   = m_segments[i];
            seg[i * 4 + 0]  = sc<float>(s.a.x / W);
            seg[i * 4 + 1]  = sc<float>(s.a.y / H);
            seg[i * 4 + 2]  = sc<float>(s.b.x / W);
            seg[i * 4 + 3]  = sc<float>(s.b.y / H);
            velVal[i * 4 + 0] = vx;
            velVal[i * 4 + 1] = vy;
            // Slow drags overlap the same spot every frame; deposit less so
            // they don't pile up into a blob.
            const float len  = sc<float>((s.b - s.a).size());
            const float k    = std::clamp(len / std::max(P.thickness * 3.F, 1.F), 0.12F, 1.F) * P.intensity;
            dyeVal[i * 4 + 0] = P.rgb[0] * k;
            dyeVal[i * 4 + 1] = P.rgb[1] * k;
            dyeVal[i * 4 + 2] = P.rgb[2] * k;
        }

        glUseProgram(G.splat.id);
        glUniform1i(G.splat.loc("uTarget"), 0);
        glUniform1f(G.splat.loc("uAspect"), ASPECT);
        glUniform1i(G.splat.loc("uCount"), N);
        glUniform4fv(G.splat.loc("uSeg"), N, seg.data());
        glUniform1f(G.splat.loc("uDissolve"), 1.F);

        // velocity: wider than the visible line so the air around it moves too
        glUniform2fv(G.splat.loc("uTexel"), 1, VTX);
        glUniform1f(G.splat.loc("uRadius"), std::max(P.thickness * 5.F, 8.F) / H);
        glUniform4fv(G.splat.loc("uVal"), N, velVal.data());
        bindTex(0, m_vel[m_vi]);
        drawTo(m_vel[1 - m_vi]);
        m_vi = 1 - m_vi;

        // dye
        glUniform2fv(G.splat.loc("uTexel"), 1, DTX);
        glUniform1f(G.splat.loc("uRadius"), std::max(P.thickness, 0.5F) / H);
        glUniform4fv(G.splat.loc("uVal"), N, dyeVal.data());
        bindTex(0, m_dye[m_di]);
        drawTo(m_dye[1 - m_di]);
        m_di = 1 - m_di;

        m_segments.clear();
    }

    // ---- curl + vorticity confinement (the curls in the smoke) ----
    glUseProgram(G.curl.id);
    glUniform2fv(G.curl.loc("uTexel"), 1, VTX);
    glUniform1i(G.curl.loc("uVelocity"), 0);
    bindTex(0, m_vel[m_vi]);
    drawTo(m_curl);

    glUseProgram(G.vorticity.id);
    glUniform2fv(G.vorticity.loc("uTexel"), 1, VTX);
    glUniform1i(G.vorticity.loc("uVelocity"), 0);
    glUniform1i(G.vorticity.loc("uCurl"), 1);
    glUniform1f(G.vorticity.loc("uCurlStrength"), P.curl);
    glUniform1f(G.vorticity.loc("uDt"), dt);
    bindTex(0, m_vel[m_vi]);
    bindTex(1, m_curl);
    drawTo(m_vel[1 - m_vi]);
    m_vi = 1 - m_vi;

    // ---- projection: make the flow incompressible ----
    glUseProgram(G.divergence.id);
    glUniform2fv(G.divergence.loc("uTexel"), 1, VTX);
    glUniform1i(G.divergence.loc("uVelocity"), 0);
    bindTex(0, m_vel[m_vi]);
    drawTo(m_div);

    glUseProgram(G.scale.id);
    glUniform2fv(G.scale.loc("uTexel"), 1, VTX);
    glUniform1i(G.scale.loc("uTexture"), 0);
    glUniform1f(G.scale.loc("uValue"), 0.8F);
    bindTex(0, m_pressure[m_pi]);
    drawTo(m_pressure[1 - m_pi]);
    m_pi = 1 - m_pi;

    glUseProgram(G.pressure.id);
    glUniform2fv(G.pressure.loc("uTexel"), 1, VTX);
    glUniform1i(G.pressure.loc("uPressure"), 0);
    glUniform1i(G.pressure.loc("uDivergence"), 1);
    bindTex(1, m_div);
    for (int i = 0; i < P.iterations; ++i) {
        bindTex(0, m_pressure[m_pi]);
        drawTo(m_pressure[1 - m_pi]);
        m_pi = 1 - m_pi;
    }

    glUseProgram(G.gradient.id);
    glUniform2fv(G.gradient.loc("uTexel"), 1, VTX);
    glUniform1i(G.gradient.loc("uPressure"), 0);
    glUniform1i(G.gradient.loc("uVelocity"), 1);
    bindTex(0, m_pressure[m_pi]);
    bindTex(1, m_vel[m_vi]);
    drawTo(m_vel[1 - m_vi]);
    m_vi = 1 - m_vi;

    // ---- advection ----
    const float dyeDissipation = 6.5F / std::max(P.fade, 0.1F); // ~1/700 left after `fade` s
    const float velDissipation = std::max(dyeDissipation * 0.5F, 1.0F);

    glUseProgram(G.advect.id);
    glUniform1i(G.advect.loc("uVelocity"), 0);
    glUniform1i(G.advect.loc("uSource"), 1);
    glUniform2fv(G.advect.loc("uVelTexel"), 1, VTX);
    glUniform1f(G.advect.loc("uDt"), dt);

    glUniform2fv(G.advect.loc("uTexel"), 1, VTX);
    glUniform1f(G.advect.loc("uDissipation"), velDissipation);
    bindTex(0, m_vel[m_vi]);
    bindTex(1, m_vel[m_vi]);
    drawTo(m_vel[1 - m_vi]);
    m_vi = 1 - m_vi;

    glUniform2fv(G.advect.loc("uTexel"), 1, DTX);
    glUniform1f(G.advect.loc("uDissipation"), dyeDissipation);
    bindTex(0, m_vel[m_vi]);
    bindTex(1, m_dye[m_di]);
    drawTo(m_dye[1 - m_di]);
    m_di = 1 - m_di;
}

void CSim::display(const SParams& P) {
    const auto  MON = m_monitor.lock();
    const float W   = std::max(1.0, MON->m_size.x);
    const float H   = std::max(1.0, MON->m_size.y);
    const float DTX[2] = {1.F / sc<float>(m_dyeSize.x), 1.F / sc<float>(m_dyeSize.y)};
    auto&       G   = gl();

    // The head only shows while the pointer is moving, fading in ~120ms.
    float tipStrength = 0.F;
    if (m_tip) {
        const float since = std::chrono::duration<float>(Clock::now() - m_lastMove).count();
        tipStrength       = headVisibility(since, P.idle, P.idleMs) * P.tip;
    }
    const Vector2D tip = m_tip.value_or(Vector2D{-1000, -1000});
    // The head is drawn whiter than the trail so it reads as the "pointer".
    const float tipColor[3] = {(0.6F + 0.4F * P.rgb[0]) * 3.F * tipStrength, (0.6F + 0.4F * P.rgb[1]) * 3.F * tipStrength,
                               (0.6F + 0.4F * P.rgb[2]) * 3.F * tipStrength};

    glUseProgram(G.display.id);
    glUniform2fv(G.display.loc("uTexel"), 1, DTX);
    glUniform1i(G.display.loc("uDye"), 0);
    glUniform1f(G.display.loc("uExposure"), P.exposure);
    glUniform1f(G.display.loc("uGlow"), P.glow);
    glUniform1f(G.display.loc("uGlowRadius"), std::max(2.F, 6.F * sc<float>(m_dyeSize.y) / H));
    glUniform1f(G.display.loc("uAspect"), W / H);
    glUniform2f(G.display.loc("uTip"), sc<float>(tip.x / W), sc<float>(tip.y / H));
    glUniform1f(G.display.loc("uTipRadius"), std::max(P.tipSize, 0.5F) / H);
    glUniform3fv(G.display.loc("uTipColor"), 1, tipColor);
    bindTex(0, m_dye[m_di]);
    drawTo(m_out);
}

void CSim::render(Render::CRenderContext& ctx, const SParams& P) {
    const auto MON = m_monitor.lock();
    if (!MON || MON->m_pixelSize.x < 1 || MON->m_pixelSize.y < 1)
        return;

    if (!gl().ensure())
        return;

    const float    q       = std::clamp(P.quality, 0.15F, 1.F);
    const Vector2D dyeSize = {std::max(16.0, std::round(MON->m_pixelSize.x * q)), std::max(16.0, std::round(MON->m_pixelSize.y * q))};
    const Vector2D velSize = {std::max(16.0, std::round(MON->m_pixelSize.x / 8.0)), std::max(16.0, std::round(MON->m_pixelSize.y / 8.0))};

    const auto     now = Clock::now();
    float          dt  = m_lastStep == Clock::time_point{} ? 1.F / 60.F : std::chrono::duration<float>(now - m_lastStep).count();
    // A long gap means we were idle: restart from a clean slate.
    if (dt > 0.5F)
        m_needsClear = true;
    dt         = std::clamp(dt, 1.F / 240.F, 1.F / 30.F);
    m_lastStep = now;

    {
        Render::GL::CFramebufferBindingGuard fbGuard{Render::GL::g_pHyprOpenGL};
        SRawGlState                          saved;
        saved.save();

        g_pHyprRenderer->disableScissor();
        Render::GL::g_pHyprOpenGL->blend(false);
        glDisable(GL_STENCIL_TEST);
        glBindVertexArray(gl().vao);

        const bool targetsOk = ensureTargets(velSize, dyeSize);
        if (targetsOk) {
            if (m_needsClear)
                clearAll();
            if (simulating(now)) {
                m_headOnly = false;
                step(P, dt);
            } else if (!m_headOnly) {
                // The smoke has faded: clear what's left and stop simulating;
                // only the resting head is drawn from here on.
                clearAll();
                m_headOnly = true;
            }
            display(P);
        }

        saved.restore();
        if (!targetsOk)
            return;
    }

    // Back on the compositor's target; let Hyprland composite (transform,
    // damage, colour management) the finished premultiplied texture.
    Render::GL::g_pHyprOpenGL->blend(true);
    const CBox box = {0, 0, MON->m_pixelSize.x, MON->m_pixelSize.y};
    Render::GL::g_pHyprOpenGL->renderTexture(ctx, m_out->getTexture(), box, {.a = 1.F, .allowDim = false});
}

// ---------------------------------------------------------------------------
// Pass element
// ---------------------------------------------------------------------------

std::vector<UP<IPassElement>> CSmokePass::draw(Render::CRenderContext& ctx) {
    if (m_sim)
        m_sim->render(ctx, m_params);
    return {};
}

std::optional<CBox> CSmokePass::boundingBox(Render::CRenderContext& ctx) {
    const auto MON = ctx.m_data.pMonitor.lock();
    if (!MON)
        return std::nullopt;
    return CBox{0, 0, MON->m_size.x, MON->m_size.y};
}
