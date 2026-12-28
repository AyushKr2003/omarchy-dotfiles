// hyprsmoke: the pointer is replaced by a trail of glowing smoke that only
// exists while the mouse moves.

#define WLR_USE_UNSTABLE

#include "Smoke.hpp"
#include "Border.hpp"
#include "Fx.hpp"

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/config/values/types/BoolValue.hpp>
#include <hyprland/src/config/values/types/ColorValue.hpp>
#include <hyprland/src/config/values/types/FloatValue.hpp>
#include <hyprland/src/config/values/types/StringValue.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopTimer.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/render/decorations/DecorationPositioner.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/pointer/PointerManager.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/state/MonitorState.hpp>

extern "C" {
#include <lua.h>
#include <lauxlib.h>
}

#include <cstdlib>
#include <fstream>
#include <regex>
#include <sstream>

using namespace Smoke;

inline HANDLE PHANDLE = nullptr;

namespace {
    struct SConfig {
        SP<Config::Values::CBoolValue>  enabled, hideCursor;
        SP<Config::Values::CColorValue> color;
        SP<Config::Values::CFloatValue> fade, curl, thickness, force, intensity, tip, tipSize, quality, exposure, glow;

        // pointer style: "smoke", "electric", "plasma"
        SP<Config::Values::CStringValue> style;
        SP<Config::Values::CBoolValue>   idle;
        SP<Config::Values::CFloatValue>  idleFps, idleTimeout;
        SP<Config::Values::CFloatValue>  eFade, eWidth, eHead, eGlow, eChaos, eBranches, eArcs, eFlicker, eSparks, eDrift;
        SP<Config::Values::CFloatValue>  pFade, pSize, pTail, pGlow, pSwirl, pWisps, pDrift, pThinning, pStreamline;
        SP<Config::Values::CStringValue> pTrail;

        // window-border smoke
        SP<Config::Values::CBoolValue>  bEnabled, bHideBorder, bCut;
        SP<Config::Values::CColorValue> bColor;
        SP<Config::Values::CFloatValue> bWidth, bIntensity, bSpeed, bTurbulence, bScale, bInactiveAlpha, bQuality, bFps, bDepth, bChar, bEmber;
        SP<Config::Values::CStringValue> bStyle;
    };

    struct SState {
        SConfig                    cfg;
        std::vector<UP<CSim>>      sims;
        std::vector<UP<CFx>>       fxs;
        SP<CEventLoopTimer>        fxTimer;
        std::optional<eStyle>      styleOverride; // set by hl.plugin.hyprsmoke.cycle_style()
        std::string                cfgStyleSeen;  // the config's style when the override was set
        eStyle                     lastStyle = STYLE_SMOKE;
        std::optional<Vector2D>    lastPos;
        bool                       runtimeEnabled = true; // flipped by hl.plugin.hyprsmoke.toggle()
        bool                       cursorHiddenByUs = false;

        // theme accent cache
        float                      themeRgb[3]   = {0.48F, 0.64F, 0.97F};
        std::string                themeGeneration;
        Clock::time_point          themeChecked{};

        std::vector<CHyprSignalListener> listeners;

        // window-border smoke
        bool                                   borderRuntimeEnabled = true; // hl.plugin.hyprsmoke.border_toggle()
        std::vector<WP<IHyprWindowDecoration>> borders;
        std::vector<WP<IHyprWindowDecoration>> backdrops;
        SP<CEventLoopTimer>                    borderTimer;
        Clock::time_point                      borderStart = Clock::now();
        bool                                   hyprBorderHidden = false; // we set general:border_size = 0
        int64_t                                savedBorderSize  = 2;
    };

    UP<SState> g_state;

    bool       isOn() {
        return g_state && g_state->runtimeEnabled && g_state->cfg.enabled->value();
    }

    // ---- theme colour -------------------------------------------------------

    std::string readFile(const std::string& path) {
        std::ifstream     f(path);
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }

    void refreshThemeColor(bool force = false) {
        const auto now = Clock::now();
        if (!force && now - g_state->themeChecked < std::chrono::seconds(1))
            return;
        g_state->themeChecked = now;

        const char* home = std::getenv("HOME");
        if (!home)
            return;
        const std::string base = std::string(home) + "/.local/state/omarchy/current/";
        const std::string gen  = readFile(base + "theme.generation");
        if (!force && gen == g_state->themeGeneration)
            return;
        g_state->themeGeneration = gen;

        static const std::regex RE(R"re(^\s*accent\s*=\s*"#?([0-9a-fA-F]{6})")re", std::regex::multiline);
        const std::string       toml = readFile(base + "theme/colors.toml");
        std::smatch             m;
        if (!std::regex_search(toml, m, RE))
            return;
        const unsigned v       = std::stoul(m[1].str(), nullptr, 16);
        g_state->themeRgb[0] = ((v >> 16) & 0xFF) / 255.F;
        g_state->themeRgb[1] = ((v >> 8) & 0xFF) / 255.F;
        g_state->themeRgb[2] = (v & 0xFF) / 255.F;
    }

    SParams currentParams() {
        auto&   c = g_state->cfg;
        SParams p;
        const auto col = sc<uint64_t>(c.color->value());
        if (((col >> 24) & 0xFF) != 0) {
            p.rgb[0] = ((col >> 16) & 0xFF) / 255.F;
            p.rgb[1] = ((col >> 8) & 0xFF) / 255.F;
            p.rgb[2] = (col & 0xFF) / 255.F;
        } else {
            refreshThemeColor();
            std::copy(std::begin(g_state->themeRgb), std::end(g_state->themeRgb), p.rgb);
        }
        p.fade      = c.fade->value();
        p.curl      = c.curl->value();
        p.thickness = c.thickness->value();
        p.force     = c.force->value();
        p.intensity = c.intensity->value();
        p.tip       = c.tip->value();
        p.tipSize   = c.tipSize->value();
        p.quality   = c.quality->value();
        p.exposure  = c.exposure->value();
        p.glow      = c.glow->value();
        p.idle      = c.idle->value();
        p.idleMs    = c.idleTimeout->value();
        return p;
    }

    // ---- pointer style ----------------------------------------------------------

    eStyle parseStyle(const std::string& s) {
        if (s == "electric" || s == "lightning" || s == "bolt")
            return STYLE_ELECTRIC;
        if (s == "plasma" || s == "orb" || s == "energy")
            return STYLE_PLASMA;
        return STYLE_SMOKE;
    }

    const char* styleName(eStyle s) {
        return s == STYLE_ELECTRIC ? "electric" : s == STYLE_PLASMA ? "plasma" : "smoke";
    }

    eStyle currentStyle() {
        if (g_state->styleOverride)
            return *g_state->styleOverride;
        return parseStyle(g_state->cfg.style->value());
    }

    bool fxStyle() {
        return currentStyle() != STYLE_SMOKE;
    }

    SFxParams currentFxParams() {
        auto&     c = g_state->cfg;
        SFxParams p;
        const SParams base = currentParams(); // colour
        std::copy(std::begin(base.rgb), std::end(base.rgb), p.rgb);
        p.style = currentStyle();
        p.idle   = c.idle->value();
        p.idleMs = c.idleTimeout->value();
        if (p.style == STYLE_PLASMA) {
            p.fade  = c.pFade->value();
            p.head  = c.pSize->value();
            p.width = c.pTail->value();
            p.glow  = c.pGlow->value();
            p.swirl  = c.pSwirl->value();
            p.sparks = c.pWisps->value();
            p.drift  = c.pDrift->value();
            p.stylus     = c.pTrail->value() != "energy";
            p.thinning   = c.pThinning->value();
            p.streamline = c.pStreamline->value();
            // The stylus stroke leaves the orb at the orb's own width, then tapers.
            if (p.stylus)
                p.width = p.head;
        } else {
            p.fade     = c.eFade->value();
            p.width    = c.eWidth->value();
            p.head     = c.eHead->value();
            p.glow     = c.eGlow->value();
            p.chaos    = c.eChaos->value();
            p.branches = c.eBranches->value();
            p.arcs     = c.eArcs->value();
            p.flicker  = c.eFlicker->value();
            p.sparks   = c.eSparks->value();
            p.drift    = c.eDrift->value();
        }
        return p;
    }

    std::chrono::milliseconds idleFrameInterval() {
        const float fps = std::clamp(g_state->cfg.idleFps->value(), 1.F, 240.F);
        return std::chrono::milliseconds(std::max(1, sc<int>(std::round(1000.F / fps))));
    }

    // ---- window-border smoke ------------------------------------------------------

    std::chrono::milliseconds borderFrameInterval() {
        const float fps = std::clamp(g_state->cfg.bFps->value(), 5.F, 240.F);
        return std::chrono::milliseconds(std::max(1, sc<int>(std::round(1000.F / fps))));
    }

    bool hasBorder(PHLWINDOW w) {
        return std::ranges::any_of(w->presentation().decorations(), [](const auto& d) { return d && d->getDisplayName() == "Hyprsmoke border"; });
    }

    void addBorder(PHLWINDOW w) {
        if (!g_state || !w || hasBorder(w))
            return;
        auto deco     = makeShared<CSmokeBorder>(w);
        auto backdrop = makeShared<CSmokeBackdrop>(w, deco);
        g_state->borders.emplace_back(deco);
        g_state->backdrops.emplace_back(backdrop);
        HyprlandAPI::addWindowDecoration(PHANDLE, w, std::move(deco));
        HyprlandAPI::addWindowDecoration(PHANDLE, w, std::move(backdrop));
    }

    void repositionBorders() {
        if (!g_state)
            return;
        std::erase_if(g_state->borders, [](const auto& d) { return d.expired(); });
        for (auto& d : g_state->borders) {
            if (auto D = d.lock())
                sc<CSmokeBorder*>(D.get())->reposition();
        }
    }

    // While the smoke border is on, Hyprland's own hard border line is hidden
    // (general:border_size = 0) so the window edge is only smoke; turning the
    // smoke off puts the configured size back. Runs later, from the event loop,
    // for the same re-entrancy reason as the cursor (see setCursorHidden).
    void syncHyprBorder() {
        if (!g_state)
            return;
        const bool want = Smoke::borderOn() && g_state->cfg.bHideBorder->value();
        if (want == g_state->hyprBorderHidden)
            return;
        g_state->hyprBorderHidden = want;
        int64_t size              = 0;
        if (want) {
            static auto PBORDER       = CConfigValue<Config::INTEGER>("general:border_size");
            g_state->savedBorderSize  = *PBORDER;
        } else
            size = g_state->savedBorderSize;
        g_pEventLoopManager->doLater([size] {
            HyprlandAPI::invokeHyprctlCommand("eval", std::format("hl.config({{ general = {{ border_size = {} }} }})", size));
            repositionBorders();
        });
    }

    // Damages every visible window's smoke band at the configured fps, which
    // is what keeps the smoke moving. Costs nothing while the border is off.
    void onBorderTick(SP<CEventLoopTimer> self, void*) {
        if (!g_state)
            return;
        if (Smoke::borderOn()) {
            std::erase_if(g_state->borders, [](const auto& d) { return d.expired(); });
            for (auto& d : g_state->borders) {
                const auto D = d.lock();
                if (!D)
                    continue;
                auto* B = sc<CSmokeBorder*>(D.get());
                if (!B->wantsSmoke())
                    continue;
                const auto W = B->window();
                if (!W || !g_pHyprRenderer->shouldRenderWindow(W))
                    continue;
                B->damageBand();
            }
        }
        self->updateTimeout(borderFrameInterval());
    }

    // ---- cursor visibility ----------------------------------------------------

    // Run later, from the event loop: this may be triggered from inside a Lua
    // call, and evaluating Lua re-entrantly there is not safe.
    void setCursorHidden(bool hide) {
        if (!g_state || hide == g_state->cursorHiddenByUs)
            return;
        g_state->cursorHiddenByUs = hide;
        g_pEventLoopManager->doLater([hide] {
            HyprlandAPI::invokeHyprctlCommand("eval", std::format("hl.config({{ cursor = {{ invisible = {} }} }})", hide ? "true" : "false"));
        });
    }

    void syncCursor() {
        setCursorHidden(isOn() && g_state->cfg.hideCursor->value());
    }

    // ---- monitors -------------------------------------------------------------

    CSim* simFor(PHLMONITOR mon) {
        for (auto& s : g_state->sims) {
            if (s->m_monitor.lock() == mon)
                return s.get();
        }
        return g_state->sims.emplace_back(makeUnique<CSim>(mon)).get();
    }

    CFx* fxFor(PHLMONITOR mon) {
        for (auto& f : g_state->fxs) {
            if (f->m_monitor.lock() == mon)
                return f.get();
        }
        return g_state->fxs.emplace_back(makeUnique<CFx>(mon)).get();
    }

    PHLMONITOR monitorAt(const Vector2D& pos) {
        for (auto const& m : State::monitorState()->monitors()) {
            if (!m || !m->m_enabled || m->isMirror())
                continue;
            if (CBox{m->m_position, m->m_size}.containsPoint(pos))
                return m;
        }
        return nullptr;
    }

    void kick(PHLMONITOR mon) {
        g_pHyprRenderer->damageMonitor(mon);
        mon->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
    }

    // ---- events -------------------------------------------------------------------

    void onMouseMoveFx(const Vector2D& pos, PHLMONITOR MON) {
        const auto P = currentFxParams();
        for (auto& f : g_state->fxs) {
            if (f->m_monitor.lock() != MON && f->hasPointer()) {
                f->leave();
                f->damage(P);
            }
        }
        g_state->lastPos = pos;
        if (!MON)
            return;
        auto* fx = fxFor(MON);
        fx->addPoint(pos - MON->m_position);
        fx->damage(P);
        MON->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
    }

    void onMouseMove() {
        if (!isOn())
            return;

        const Vector2D pos = Pointer::mgr()->position();
        const auto     MON = monitorAt(pos);
        if (fxStyle()) {
            onMouseMoveFx(pos, MON);
            return;
        }
        if (!MON) {
            g_state->lastPos = pos;
            return;
        }

        auto* sim  = simFor(MON);
        auto  prev = g_state->lastPos.value_or(pos);
        // Don't draw a line across a jump to another monitor / a warp.
        if (monitorAt(prev) != MON || (pos - prev).size() > 600.0)
            prev = pos;

        const Vector2D local = pos - MON->m_position;
        sim->queueSegment(prev - MON->m_position, local);
        sim->setTip(local);
        for (auto& s : g_state->sims) {
            if (s.get() != sim)
                s->setTip(std::nullopt);
        }
        sim->markActive(Clock::now(), g_state->cfg.fade->value());
        g_state->lastPos = pos;
        kick(MON);
    }

    void onRenderStage(const Event::SRenderStageEvent& ev) {
        if (!g_state || !ev.monitor)
            return;

        if (ev.stage == RENDER_LAST_MOMENT) {
            if (!isOn() || !ev.context)
                return;
            auto& ctx = ev.context->get();
            if (ctx.m_mode != Render::RENDER_MODE_NORMAL)
                return;
            if (fxStyle()) {
                const auto P = currentFxParams();
                for (auto& f : g_state->fxs) {
                    if (f->m_monitor.lock() == ev.monitor && f->active(Clock::now(), P)) {
                        ctx.m_pass.add(makeUnique<CFxPass>(f.get(), P));
                        break;
                    }
                }
                return;
            }
            for (auto& s : g_state->sims) {
                if (s->m_monitor.lock() == ev.monitor && s->active(Clock::now(), currentParams())) {
                    ctx.m_pass.add(makeUnique<CSmokePass>(s.get(), currentParams()));
                    break;
                }
            }
        } else if (ev.stage == RENDER_POST) {
            // Keep animating while smoke is still drifting.
            if (!isOn())
                return;
            if (fxStyle()) {
                // The trail moves every frame; a resting head is left to the
                // idle timer, at idle_fps.
                const auto P = currentFxParams();
                for (auto& f : g_state->fxs) {
                    if (f->m_monitor.lock() == ev.monitor && f->animating(Clock::now(), P)) {
                        f->damage(P);
                        ev.monitor->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
                    }
                }
                return;
            }
            for (auto& s : g_state->sims) {
                if (s->m_monitor.lock() == ev.monitor && s->simulating(Clock::now())) {
                    kick(ev.monitor);
                    break;
                }
            }
        }
    }

    // Keeps a resting electric spark / plasma orb alive at idle_fps, and
    // clears whatever was drawn last once nothing is left to draw.
    void onFxTick(SP<CEventLoopTimer> self, void*) {
        if (!g_state)
            return;
        if (isOn() && fxStyle()) {
            const auto P   = currentFxParams();
            const auto now = Clock::now();
            for (auto& f : g_state->fxs) {
                if (f->animating(now, P))
                    continue; // drawn every frame already
                f->damage(P);
            }
        } else if (isOn()) {
            // Smoke: once the smoke is gone, only the head is left; redraw
            // just its box while it eases out (or in, at idle_timeout).
            const auto P   = currentParams();
            const auto now = Clock::now();
            for (auto& s : g_state->sims) {
                if (s->simulating(now) || !s->headChanging(now, P))
                    continue;
                if (auto b = s->headBox(P)) {
                    g_pHyprRenderer->damageBox(*b);
                    if (auto M = s->m_monitor.lock())
                        M->scheduleFrame(Aquamarine::IOutput::AQ_SCHEDULE_ANIMATION);
                }
            }
        }
        self->updateTimeout(idleFrameInterval());
    }

    void dropSims() {
        if (!g_state)
            return;
        g_state->sims.clear();
        g_state->fxs.clear();
        for (auto const& m : State::monitorState()->monitors())
            if (m)
                g_pHyprRenderer->damageMonitor(m);
    }

    // ---- lua: hl.plugin.hyprsmoke.{toggle,enable,disable}() -----------------------

    int luaSet(bool on) {
        if (!g_state)
            return 0;
        g_state->runtimeEnabled = on;
        if (!on)
            dropSims();
        syncCursor();
        return 0;
    }

    // The style changed: drop the other style's state and redraw.
    void syncStyle() {
        if (!g_state)
            return;
        const eStyle s = currentStyle();
        if (s == g_state->lastStyle)
            return;
        g_state->lastStyle = s;
        dropSims();
    }

    int luaCycleStyle(lua_State*) {
        if (!g_state)
            return 0;
        const eStyle next = sc<eStyle>((currentStyle() + 1) % 3);
        g_state->styleOverride = next;
        g_state->cfgStyleSeen  = g_state->cfg.style->value();
        syncStyle();
        HyprlandAPI::addNotification(PHANDLE, std::format("[hyprsmoke] pointer: {}", styleName(next)), CHyprColor{0.6, 0.8, 1.0, 1.0}, 1500);
        return 0;
    }

    int luaToggle(lua_State*) {
        return luaSet(!(g_state && g_state->runtimeEnabled));
    }
    int luaEnable(lua_State*) {
        return luaSet(true);
    }
    int luaDisable(lua_State*) {
        return luaSet(false);
    }

    int luaBorderSet(bool on) {
        if (!g_state)
            return 0;
        g_state->borderRuntimeEnabled = on;
        repositionBorders();
        syncHyprBorder();
        return 0;
    }

    int luaBorderToggle(lua_State*) {
        return luaBorderSet(!(g_state && g_state->borderRuntimeEnabled));
    }
    int luaBorderEnable(lua_State*) {
        return luaBorderSet(true);
    }
    int luaBorderDisable(lua_State*) {
        return luaBorderSet(false);
    }
}

// ---- shared with Border.cpp ----------------------------------------------------

bool Smoke::borderOn() {
    return g_state && g_state->borderRuntimeEnabled && g_state->cfg.bEnabled->value();
}

SBorderParams Smoke::currentBorderParams() {
    SBorderParams p;
    if (!g_state)
        return p;
    auto&      c   = g_state->cfg;
    const auto col = sc<uint64_t>(c.bColor->value());
    if (((col >> 24) & 0xFF) != 0) {
        p.rgb[0] = ((col >> 16) & 0xFF) / 255.F;
        p.rgb[1] = ((col >> 8) & 0xFF) / 255.F;
        p.rgb[2] = (col & 0xFF) / 255.F;
    } else {
        refreshThemeColor();
        std::copy(std::begin(g_state->themeRgb), std::end(g_state->themeRgb), p.rgb);
    }
    p.width         = c.bWidth->value();
    p.intensity     = c.bIntensity->value();
    p.speed         = c.bSpeed->value();
    p.turbulence    = c.bTurbulence->value();
    p.scale         = c.bScale->value();
    p.inactiveAlpha = c.bInactiveAlpha->value();
    p.quality       = c.bQuality->value();
    p.depth         = c.bDepth->value();
    p.charAmt       = c.bChar->value();
    p.ember         = c.bEmber->value();
    p.burn          = c.bStyle->value() != "smoke";
    p.cut           = c.bCut->value();
    return p;
}

float Smoke::borderTime() {
    if (!g_state)
        return 0.F;
    // Wrap so float precision stays good; the jump once an hour is invisible
    // in the noise.
    return std::fmod(std::chrono::duration<float>(Clock::now() - g_state->borderStart).count(), 3600.F);
}

// Do NOT change this function.
APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    // Build the client hash here instead of calling __hyprland_api_get_client_hash():
    // that keeps the string in a function-local static, which glibc shares across
    // every hyprsmoke copy ever loaded in the process (a "unique" symbol that is
    // never unloaded). A copy built against stale headers would otherwise make
    // every later, correct copy fail this check until Hyprland restarts.
    const auto majorMinor = [](std::string_view v) { return std::string{v.contains('.') ? v.substr(0, v.find_last_of('.')) : v}; };
    const std::string HASH        = __hyprland_api_get_hash();
    const std::string CLIENT_HASH = std::format("{}_aq_{}_hu_{}_hg_{}_hc_{}_hlg_{}", GIT_COMMIT_HASH, majorMinor(AQUAMARINE_VERSION), majorMinor(HYPRUTILS_VERSION),
                                                majorMinor(HYPRGRAPHICS_VERSION), majorMinor(HYPRCURSOR_VERSION), majorMinor(HYPRLANG_VERSION));
    if (HASH != CLIENT_HASH) {
        HyprlandAPI::addNotification(PHANDLE, "[hyprsmoke] Version mismatch: rebuild the plugin against the running Hyprland", CHyprColor{1.0, 0.2, 0.2, 1.0}, 6000);
        throw std::runtime_error("[hyprsmoke] version mismatch");
    }

    g_state = makeUnique<SState>();
    auto& c = g_state->cfg;

    using namespace Config::Values;
    c.enabled    = makeShared<CBoolValue>("plugin:hyprsmoke:enabled", "Draw the smoke trail", true);
    c.hideCursor = makeShared<CBoolValue>("plugin:hyprsmoke:hide_cursor", "Hide the normal pointer while hyprsmoke is on", true);
    c.color      = makeShared<CColorValue>("plugin:hyprsmoke:color", "Smoke colour; 0x00000000 follows the Omarchy theme accent", 0x00000000);
    c.fade       = makeShared<CFloatValue>("plugin:hyprsmoke:fade", "Seconds until the trail has faded", 2.2, SFloatValueOptions{.min = 0.1, .max = 10.0});
    c.curl       = makeShared<CFloatValue>("plugin:hyprsmoke:curl", "How much the smoke swirls", 14.0, SFloatValueOptions{.min = 0.0, .max = 100.0});
    c.thickness  = makeShared<CFloatValue>("plugin:hyprsmoke:thickness", "Trail radius in logical pixels", 2.0, SFloatValueOptions{.min = 0.5, .max = 40.0});
    c.force      = makeShared<CFloatValue>("plugin:hyprsmoke:force", "How hard the pointer pushes the smoke", 0.35, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.intensity  = makeShared<CFloatValue>("plugin:hyprsmoke:intensity", "Amount of smoke laid down", 1.3, SFloatValueOptions{.min = 0.0, .max = 10.0});
    c.tip        = makeShared<CFloatValue>("plugin:hyprsmoke:tip", "Brightness of the head while moving", 1.0, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.tipSize    = makeShared<CFloatValue>("plugin:hyprsmoke:tip_size", "Head radius in logical pixels", 4.0, SFloatValueOptions{.min = 0.5, .max = 40.0});
    c.quality    = makeShared<CFloatValue>("plugin:hyprsmoke:quality", "Smoke resolution relative to the monitor", 0.5, SFloatValueOptions{.min = 0.15, .max = 1.0});
    c.exposure   = makeShared<CFloatValue>("plugin:hyprsmoke:exposure", "Brightness of the trail", 1.8, SFloatValueOptions{.min = 0.1, .max = 10.0});
    c.glow       = makeShared<CFloatValue>("plugin:hyprsmoke:glow", "Strength of the halo around the trail", 1.8, SFloatValueOptions{.min = 0.0, .max = 5.0});

    c.style     = makeShared<CStringValue>("plugin:hyprsmoke:style", "Pointer style: \"smoke\", \"electric\" (lightning) or \"plasma\" (energy orb)", "smoke");
    c.idle      = makeShared<CBoolValue>("plugin:hyprsmoke:idle", "Every style: the head stays lit while the mouse is still", false);
    c.idleFps   = makeShared<CFloatValue>("plugin:hyprsmoke:idle_fps", "Electric / plasma: how often a resting head moves", 60.0, SFloatValueOptions{.min = 1.0, .max = 240.0});
    c.idleTimeout = makeShared<CFloatValue>("plugin:hyprsmoke:idle_timeout", "Every style: ms the resting head stays lit before it eases out (0 = stays)", 0.0,
                                            SFloatValueOptions{.min = 0.0, .max = 600000.0});
    c.eFade     = makeShared<CFloatValue>("plugin:hyprsmoke:electric:fade", "Seconds of lightning trail", 0.35, SFloatValueOptions{.min = 0.05, .max = 5.0});
    c.eWidth    = makeShared<CFloatValue>("plugin:hyprsmoke:electric:width", "Bolt core width, logical px", 3.0, SFloatValueOptions{.min = 0.3, .max = 10.0});
    c.eHead     = makeShared<CFloatValue>("plugin:hyprsmoke:electric:head", "Spark radius at the pointer, logical px", 9.0, SFloatValueOptions{.min = 0.0, .max = 40.0});
    c.eGlow     = makeShared<CFloatValue>("plugin:hyprsmoke:electric:glow", "Halo around the bolt", 1.0, SFloatValueOptions{.min = 0.0, .max = 4.0});
    c.eChaos    = makeShared<CFloatValue>("plugin:hyprsmoke:electric:chaos", "How jagged the bolt is", 1.0, SFloatValueOptions{.min = 0.0, .max = 3.0});
    c.eBranches = makeShared<CFloatValue>("plugin:hyprsmoke:electric:branches", "How many forks", 1.0, SFloatValueOptions{.min = 0.0, .max = 2.0});
    c.eArcs     = makeShared<CFloatValue>("plugin:hyprsmoke:electric:arcs", "Length of the arcs out of the pointer", 1.0, SFloatValueOptions{.min = 0.0, .max = 4.0});
    c.eFlicker  = makeShared<CFloatValue>("plugin:hyprsmoke:electric:flicker", "Re-strikes per second", 14.0, SFloatValueOptions{.min = 1.0, .max = 120.0});
    c.eSparks   = makeShared<CFloatValue>("plugin:hyprsmoke:electric:sparks", "Sparks thrown off the pointer", 1.0, SFloatValueOptions{.min = 0.0, .max = 4.0});
    c.eDrift    = makeShared<CFloatValue>("plugin:hyprsmoke:electric:drift", "How much the trail drifts and curls", 1.0, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.pWisps    = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:wisps", "Wisps of energy shed by the orb", 1.0, SFloatValueOptions{.min = 0.0, .max = 4.0});
    c.pDrift    = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:drift", "How much the tail swirls and drifts", 1.0, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.pTrail      = makeShared<CStringValue>("plugin:hyprsmoke:plasma:trail", "\"stylus\" (a crisp tapered stroke) or \"energy\" (a drifting energy tail)", "stylus");
    c.pThinning   = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:thinning", "Stylus: how much faster strokes get thinner, like pen pressure", 0.35, SFloatValueOptions{.min = 0.0, .max = 1.0});
    c.pStreamline = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:streamline", "Stylus: how much the line is smoothed", 0.4, SFloatValueOptions{.min = 0.0, .max = 0.9});
    c.pFade     = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:fade", "Seconds of energy tail", 0.6, SFloatValueOptions{.min = 0.05, .max = 5.0});
    c.pSize     = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:size", "Orb radius, logical px", 12.0, SFloatValueOptions{.min = 2.0, .max = 60.0});
    c.pTail     = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:tail", "Tail radius, logical px", 5.0, SFloatValueOptions{.min = 0.0, .max = 40.0});
    c.pGlow     = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:glow", "Halo around the orb and tail", 1.0, SFloatValueOptions{.min = 0.0, .max = 4.0});
    c.pSwirl    = makeShared<CFloatValue>("plugin:hyprsmoke:plasma:swirl", "How fast the plasma turns", 1.0, SFloatValueOptions{.min = 0.0, .max = 5.0});

    c.bEnabled       = makeShared<CBoolValue>("plugin:hyprsmoke:border:enabled", "Draw a smoke border around every window", true);
    c.bHideBorder    = makeShared<CBoolValue>("plugin:hyprsmoke:border:hide_border", "Hide Hyprland's hard border line while the smoke border is on", true);
    c.bColor         = makeShared<CColorValue>("plugin:hyprsmoke:border:color", "Border smoke colour; 0x00000000 follows the Omarchy theme accent", 0x00000000);
    c.bWidth         = makeShared<CFloatValue>("plugin:hyprsmoke:border:width", "How far the smoke reaches out from the window, logical px", 22.0,
                                               SFloatValueOptions{.min = 2.0, .max = 120.0});
    c.bIntensity     = makeShared<CFloatValue>("plugin:hyprsmoke:border:intensity", "How thick the border smoke is", 1.0, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.bSpeed         = makeShared<CFloatValue>("plugin:hyprsmoke:border:speed", "How fast the border smoke drifts", 0.4, SFloatValueOptions{.min = 0.0, .max = 5.0});
    c.bTurbulence    = makeShared<CFloatValue>("plugin:hyprsmoke:border:turbulence", "How much the border smoke curls", 0.6, SFloatValueOptions{.min = 0.0, .max = 2.0});
    c.bScale         = makeShared<CFloatValue>("plugin:hyprsmoke:border:scale", "Size of the smoke puffs", 1.0, SFloatValueOptions{.min = 0.2, .max = 5.0});
    c.bInactiveAlpha = makeShared<CFloatValue>("plugin:hyprsmoke:border:inactive_alpha", "Border smoke strength on unfocused windows", 0.35,
                                               SFloatValueOptions{.min = 0.0, .max = 1.0});
    c.bQuality       = makeShared<CFloatValue>("plugin:hyprsmoke:border:quality", "Border smoke resolution relative to the screen", 0.5,
                                               SFloatValueOptions{.min = 0.2, .max = 1.0});
    c.bStyle         = makeShared<CStringValue>("plugin:hyprsmoke:border:style", "\"burn\" (fire eating the window edge) or \"smoke\" (coloured smoke)", "burn");
    c.bDepth         = makeShared<CFloatValue>("plugin:hyprsmoke:border:inner", "How far the burn eats into the window, logical px", 36.0,
                                               SFloatValueOptions{.min = 0.0, .max = 400.0});
    c.bCut           = makeShared<CBoolValue>("plugin:hyprsmoke:border:cut", "Smoke style: the eaten part of the window shows what's behind it", true);
    c.bChar          = makeShared<CFloatValue>("plugin:hyprsmoke:border:char", "Scorch on the window edge left standing", 1.0, SFloatValueOptions{.min = 0.0, .max = 3.0});
    c.bEmber         = makeShared<CFloatValue>("plugin:hyprsmoke:border:ember", "Glow of the burning edge", 1.0, SFloatValueOptions{.min = 0.0, .max = 3.0});
    c.bFps           = makeShared<CFloatValue>("plugin:hyprsmoke:border:fps", "How many times a second the border smoke moves", 30.0,
                                               SFloatValueOptions{.min = 5.0, .max = 240.0});

    for (auto const& v : std::initializer_list<SP<IValue>>{c.enabled, c.hideCursor, c.color, c.fade, c.curl, c.thickness, c.force, c.intensity, c.tip, c.tipSize, c.quality,
                                                           c.exposure, c.glow, c.bEnabled, c.bHideBorder, c.bColor, c.bWidth, c.bIntensity, c.bSpeed, c.bTurbulence, c.bScale,
                                                           c.bInactiveAlpha, c.bQuality, c.bFps, c.bStyle, c.bDepth, c.bChar, c.bEmber, c.bCut, c.style, c.idle,
                                                           c.idleFps, c.idleTimeout, c.eFade, c.eWidth, c.eHead, c.eGlow, c.eChaos, c.eBranches, c.eArcs, c.eFlicker, c.eSparks, c.eDrift, c.pFade,
                                                           c.pSize, c.pTail, c.pGlow, c.pSwirl, c.pWisps, c.pDrift, c.pTrail, c.pThinning, c.pStreamline})
        HyprlandAPI::addConfigValueV2(PHANDLE, v);

    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "toggle", ::luaToggle);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "enable", ::luaEnable);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "disable", ::luaDisable);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "cycle_style", ::luaCycleStyle);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "border_toggle", ::luaBorderToggle);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "border_enable", ::luaBorderEnable);
    HyprlandAPI::addLuaFunction(PHANDLE, "hyprsmoke", "border_disable", ::luaBorderDisable);

    auto& L = g_state->listeners;
    L.push_back(Event::bus()->m_events.input.mouse.move.listen([](Vector2D, Event::SCallbackInfo&) { onMouseMove(); }));
    L.push_back(Event::bus()->m_events.render.stage.listen([](const Event::SRenderStageEvent& ev) { onRenderStage(ev); }));
    L.push_back(Event::bus()->m_events.config.reloaded.listen([] {
        // A reload resets cursor:invisible to the file's value; re-apply ours.
        if (g_state)
            g_state->cursorHiddenByUs = false;
        syncCursor();
        refreshThemeColor(true);
        // Editing style in the config wins over an earlier cycle_style().
        if (g_state && g_state->styleOverride && g_state->cfg.style->value() != g_state->cfgStyleSeen)
            g_state->styleOverride.reset();
        syncStyle();
        // A reload puts general:border_size back to the file's value.
        if (g_state)
            g_state->hyprBorderHidden = false;
        repositionBorders(); // width or enabled may have changed
        syncHyprBorder();
    }));
    L.push_back(Event::bus()->m_events.window.open.listen([](PHLWINDOW w) { addBorder(w); }));
    L.push_back(Event::bus()->m_events.monitor.removed.listen([](PHLMONITOR mon) {
        if (g_state) {
            std::erase_if(g_state->sims, [&](const auto& s) { return s->m_monitor.expired() || s->m_monitor.lock() == mon; });
            std::erase_if(g_state->fxs, [&](const auto& f) { return f->m_monitor.expired() || f->m_monitor.lock() == mon; });
        }
    }));

    refreshThemeColor(true);
    HyprlandAPI::reloadConfig();
    syncCursor();

    for (auto const& w : Desktop::windowState()->windows()) {
        if (w && validMapped(w) && !w->isHidden())
            addBorder(w);
    }
    repositionBorders();
    syncHyprBorder();

    g_state->borderTimer = makeShared<CEventLoopTimer>(borderFrameInterval(), ::onBorderTick, nullptr);
    g_pEventLoopManager->addTimer(g_state->borderTimer);

    g_state->lastStyle = currentStyle();
    g_state->fxTimer   = makeShared<CEventLoopTimer>(idleFrameInterval(), ::onFxTick, nullptr);
    g_pEventLoopManager->addTimer(g_state->fxTimer);

    return {"hyprsmoke", "Smoke, lightning or plasma-orb cursor and smoke window borders", "AyushKr2003", "0.3.0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    Render::GL::g_pHyprOpenGL->makeEGLCurrent();
    if (g_state) {
        g_state->listeners.clear();
        g_pHyprRenderer->context().m_pass.removeAllOfType("CSmokePass");
        g_pHyprRenderer->context().m_pass.removeAllOfType("CFxPass");
        if (g_state->fxTimer) {
            g_state->fxTimer->cancel();
            g_pEventLoopManager->removeTimer(g_state->fxTimer);
            g_state->fxTimer.reset();
        }
        g_state->fxs.clear();
        g_pHyprRenderer->context().m_pass.removeAllOfType("CSmokeBorderPass");
        g_pHyprRenderer->context().m_pass.removeAllOfType("CSmokeBackdropPass");
        if (g_state->borderTimer) {
            g_state->borderTimer->cancel();
            g_pEventLoopManager->removeTimer(g_state->borderTimer);
            g_state->borderTimer.reset();
        }
        for (auto& d : g_state->borders) {
            if (auto D = d.lock())
                HyprlandAPI::removeWindowDecoration(PHANDLE, D.get());
        }
        g_state->borders.clear();
        for (auto& d : g_state->backdrops) {
            if (auto D = d.lock())
                HyprlandAPI::removeWindowDecoration(PHANDLE, D.get());
        }
        g_state->backdrops.clear();
        g_state->sims.clear();
    }

    // Give the hard border back.
    if (g_state && g_state->hyprBorderHidden)
        HyprlandAPI::invokeHyprctlCommand("eval", std::format("hl.config({{ general = {{ border_size = {} }} }})", g_state->savedBorderSize));

    // Give the normal pointer back even if the plugin is being unloaded.
    HyprlandAPI::invokeHyprctlCommand("eval", "hl.config({ cursor = { invisible = false } })");

    gl().destroy();
    destroyBorderGL();
    destroyFxGL();
    g_state.reset();

    for (auto const& m : State::monitorState()->monitors())
        if (m)
            g_pHyprRenderer->damageMonitor(m);
}
