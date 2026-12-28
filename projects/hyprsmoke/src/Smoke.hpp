#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>

#include <GLES3/gl32.h>

#include <array>
#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

namespace Render {
    class CRenderContext;
}

namespace Smoke {
    using Clock = std::chrono::steady_clock;

    // Tunables read from the config every frame.
    struct SParams {
        float                rgb[3]    = {0.48F, 0.64F, 0.97F}; // linear-ish tint, 0..1
        float                fade      = 2.2F;                  // seconds until the trail is mostly gone
        float                curl      = 14.F;                  // vorticity confinement (swirls)
        float                thickness = 2.F;                   // dye splat radius, logical px
        float                force     = 0.35F;                  // how hard the mouse pushes the air
        float                intensity = 1.3F;                  // dye per frame at full speed
        float                tip       = 1.F;                   // brightness of the head while moving
        float                tipSize   = 4.F;                   // head radius, logical px
        float                quality   = 0.5F;                  // dye resolution / monitor resolution
        float                exposure  = 1.8F;
        float                glow      = 1.8F;                  // halo around the trail
        int                  iterations = 16;                   // pressure solver iterations
        bool                 idle      = false;                 // the head stays lit while the mouse is still
        float                idleMs    = 0.F;                   // ... for this long, then eases out (0 = for good)
    };

    struct SSegment {
        Vector2D a, b; // monitor-local logical px
    };

    // One compiled GL program plus a uniform-location cache.
    struct SProgram {
        GLuint                                 id = 0;
        std::unordered_map<std::string, GLint> uniforms;
        GLint                                  loc(const char* name);
    };

    // Programs and the empty VAO, shared by all monitors. Created lazily
    // inside a render pass, where the compositor's EGL context is current.
    struct SGLResources {
        bool     ready  = false;
        bool     failed = false;
        GLuint   vao    = 0;
        SProgram splat, advect, curl, vorticity, divergence, scale, pressure, gradient, display;

        bool     ensure();
        void     destroy();
    };

    SGLResources& gl();

    // Compiles Shaders::VERT + frag into out; logs and returns false on error.
    bool linkProgram(SProgram& out, const char* frag, const char* label);

    class CSim {
      public:
        explicit CSim(PHLMONITOR monitor);
        ~CSim();

        PHLMONITORREF m_monitor;

        // Called from input: adds a piece of the mouse path.
        void queueSegment(const Vector2D& a, const Vector2D& b);
        // Pointer currently on this monitor (monitor-local logical px), or nullopt.
        void setTip(std::optional<Vector2D> pos);

        bool active(Clock::time_point now, const SParams& P) const;
        // The smoke itself is still moving (vs. only a resting head to show).
        bool simulating(Clock::time_point now) const;
        // The head is visible and fading right now: redraw it.
        bool headChanging(Clock::time_point now, const SParams& P) const;
        // Global logical box around the head, for damage.
        std::optional<CBox> headBox(const SParams& P) const;
        void markActive(Clock::time_point now, float fadeSeconds);

        // Runs one simulation step and renders the result to the current target.
        void render(Render::CRenderContext& ctx, const SParams& params);

        // Drop GPU state (theme change, config change, disable).
        void reset();

      private:
        std::vector<SSegment>    m_segments;
        std::optional<Vector2D>  m_tip;
        Clock::time_point        m_lastMove{};
        Clock::time_point        m_activeUntil{};
        Clock::time_point        m_lastStep{};
        bool                     m_needsClear = true;
        bool                     m_headOnly   = false; // smoke gone, only the resting head is drawn

        Vector2D                 m_velSize, m_dyeSize;
        std::array<SP<Render::IFramebuffer>, 2> m_vel, m_dye, m_pressure;
        SP<Render::IFramebuffer>         m_curl, m_div, m_out;
        int                      m_vi = 0, m_di = 0, m_pi = 0;

        bool                     ensureTargets(const Vector2D& velSize, const Vector2D& dyeSize);
        void                     clearAll();
        void                     step(const SParams& params, float dt);
        void                     display(const SParams& params);
    };

    class CSmokePass : public IPassElement {
      public:
        CSmokePass(CSim* sim, const SParams& params) : m_sim(sim), m_params(params) {}
        virtual ~CSmokePass() = default;

        virtual std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
        virtual bool                          needsLiveBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual bool needsPrecomputeBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual bool disableSimplification(Render::CRenderContext&) override {
            return true;
        }
        virtual std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
        virtual const char*         passName() override {
            return "CSmokePass";
        }
        virtual ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        CSim*   m_sim = nullptr;
        SParams m_params;
    };
}
