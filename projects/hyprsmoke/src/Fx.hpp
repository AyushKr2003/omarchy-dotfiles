#pragma once

// The "electric" and "plasma" pointer styles: instead of the fluid smoke, a
// lightning bolt (or a plasma orb with an energy tail) drawn procedurally
// from a small simulation of the recent mouse path (FxSim.hpp). Only a box
// around the pointer and its trail is rendered and damaged, and the head can
// stay lit while the mouse is still, so it works as the pointer itself.

#include "Smoke.hpp"
#include "FxSim.hpp"

namespace Smoke {

    using Fx::eStyle;
    using Fx::SFxParams;
    using Fx::STYLE_ELECTRIC;
    using Fx::STYLE_PLASMA;
    using Fx::STYLE_SMOKE;

    class CFx {
      public:
        explicit CFx(PHLMONITOR monitor);

        PHLMONITORREF m_monitor;

        // The pointer moved to `local` (monitor-local logical px) on this monitor.
        void addPoint(const Vector2D& local);
        // The pointer left this monitor.
        void leave();

        // Something to draw this frame.
        bool active(Clock::time_point now, const SFxParams& P) const;
        // In motion (draw every frame), not just a resting head.
        bool animating(Clock::time_point now, const SFxParams& P) const;
        bool hasPointer() const {
            return m_sim.hasPointer();
        }

        // Damage what was drawn last and what will be drawn next.
        void damage(const SFxParams& P);

        void render(Render::CRenderContext& ctx, const SFxParams& P);

        // Monitor-local logical box of what render() draws.
        std::optional<CBox> box(const SFxParams& P) const;

      private:
        Fx::CFxSim               m_sim;
        Clock::time_point        m_epoch = Clock::now();
        std::optional<CBox>      m_drawn; // global logical box drawn last frame

        SP<Render::IFramebuffer> m_fb;
        Vector2D                 m_fbSize;

        double                   secs(Clock::time_point t) const {
            return std::chrono::duration<double>(t - m_epoch).count();
        }
    };

    class CFxPass : public IPassElement {
      public:
        CFxPass(CFx* fx, const SFxParams& params) : m_fx(fx), m_params(params) {}
        virtual ~CFxPass() = default;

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
            return "CFxPass";
        }
        virtual ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        CFx*      m_fx = nullptr;
        SFxParams m_params;
    };

    void destroyFxGL();
}
