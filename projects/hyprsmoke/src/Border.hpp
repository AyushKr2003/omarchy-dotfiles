#pragma once

// Smoke border: every window wears a band of drifting smoke around its edge.
//
// Each window gets a Hyprland decoration drawn on the OVER layer, right after
// the window itself: the burn can eat into the window's edge, the smoke pours
// outward, and stacking stays correct (a window further back can't smoke over
// one in front, because that one is drawn later).
// The smoke itself is procedural (domain-warped fbm noise), rendered into a
// small per-window framebuffer and composited by Hyprland, which handles
// monitor transforms, damage and colour management for us.

#include "Smoke.hpp"

#include <hyprland/src/render/WindowRenderPresentation.hpp>
#include <hyprland/src/render/decorations/IHyprWindowDecoration.hpp>

namespace Smoke {

    struct SBorderParams {
        float rgb[3]        = {0.48F, 0.64F, 0.97F};
        float width         = 22.F;  // logical px of smoke outside the border
        float intensity     = 1.F;
        float speed         = 0.4F;
        float turbulence    = 0.6F;
        float scale         = 1.F;   // size of the smoke features
        float inactiveAlpha = 0.35F; // unfocused windows
        float quality       = 0.5F;  // framebuffer resolution vs. the box
        float depth         = 36.F;  // logical px the burn eats into the window
        float charAmt       = 1.F;   // scorch on the remaining window edge
        float ember         = 1.F;   // glowing burn front
        bool  burn          = true;  // fire palette instead of coloured smoke
        bool  cut           = true;  // the eaten edge shows what's behind the window
    };

    // Scorch reaches this far past the burn front (matches the shader).
    inline float burnReach(const SBorderParams& p) {
        return p.depth + (6.F + 0.25F * p.depth) * 5.F + 2.F;
    }

    // Implemented in main.cpp.
    bool          borderOn();
    SBorderParams currentBorderParams();
    float         borderTime(); // seconds, wraps

    class CSmokeBorder : public IHyprWindowDecoration {
      public:
        explicit CSmokeBorder(PHLWINDOW window);
        virtual ~CSmokeBorder() = default;

        virtual SDecorationPositioningInfo getPositioningInfo() override;
        virtual void                       onPositioningReply(const SDecorationPositioningReply& reply) override;
        virtual void                       draw(Render::CRenderContext& ctx, PHLMONITOR, float const& a, const Render::SWindowRenderPresentation& presentation) override;
        virtual eDecorationType            getDecorationType() override;
        virtual void                       updateWindow(PHLWINDOW) override;
        virtual void                       damageEntire() override;
        virtual eDecorationLayer           getDecorationLayer() override;
        virtual uint64_t                   getDecorationFlags() override;
        virtual std::string                getDisplayName() override;

        // Called from the pass element, with the compositor's target bound.
        void renderPass(Render::CRenderContext& ctx, float a, const Render::SWindowRenderPresentation& presentation);

        // Called from the backdrop pass, right before the window is drawn:
        // copies what's behind the window's edge, so the eaten part of the
        // window can show it instead of the window.
        void captureBackdrop(Render::CRenderContext& ctx, const Render::SWindowRenderPresentation& presentation);

        // Damage only the smoke band (not the window inside), for animation.
        void damageBand();

        // Re-ask the positioner for our extents (width or on/off changed).
        void reposition();

        bool wantsSmoke() const;
        WP<IHyprWindowDecoration> weakSelf() const {
            return self();
        }
        PHLWINDOW window() const {
            return m_window.lock();
        }

      private:
        PHLWINDOWREF             m_window;
        SBoxExtents              m_extents;
        SP<Render::IFramebuffer> m_fb;
        Vector2D                 m_fbSize;
        SP<Render::IFramebuffer> m_bg; // what's behind the window, full resolution
        bool                     m_bgValid = false;
        float                    m_focusMix = 1.F;
        Clock::time_point        m_lastDraw{};

        float                    extentPx() const;
        CBox                     innerBoxGlobal() const; // window + its border, no workspace offsets
        bool                     pixelBoxes(PHLMONITOR mon, const Render::SWindowRenderPresentation& presentation, CBox& inner, CBox& full, CBox& pixelBox) const;
    };

    // Drawn under the window (before it): snapshots the backdrop for the
    // smoke border above, which owns the framebuffer.
    class CSmokeBackdrop : public IHyprWindowDecoration {
      public:
        CSmokeBackdrop(PHLWINDOW window, WP<IHyprWindowDecoration> border);
        virtual ~CSmokeBackdrop() = default;

        virtual SDecorationPositioningInfo getPositioningInfo() override;
        virtual void                       onPositioningReply(const SDecorationPositioningReply& reply) override;
        virtual void                       draw(Render::CRenderContext& ctx, PHLMONITOR, float const& a, const Render::SWindowRenderPresentation& presentation) override;
        virtual eDecorationType            getDecorationType() override;
        virtual void                       updateWindow(PHLWINDOW) override;
        virtual void                       damageEntire() override;
        virtual eDecorationLayer           getDecorationLayer() override;
        virtual uint64_t                   getDecorationFlags() override;
        virtual std::string                getDisplayName() override;

        WP<IHyprWindowDecoration>          border() const {
            return m_border;
        }

      private:
        WP<IHyprWindowDecoration> m_border;
    };

    class CBackdropPass : public IPassElement {
      public:
        CBackdropPass(WP<IHyprWindowDecoration> border, const Render::SWindowRenderPresentation& presentation);
        virtual ~CBackdropPass() = default;

        virtual std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
        virtual bool                          needsLiveBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual bool needsPrecomputeBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
        // Hyprland skips drawing what an opaque window hides; the copy needs it drawn.
        virtual bool disableSimplification(Render::CRenderContext&) override {
            return true;
        }
        virtual const char*         passName() override {
            return "CSmokeBackdropPass";
        }
        virtual ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        WP<IHyprWindowDecoration>         m_border;
        Render::SWindowRenderPresentation m_presentation;
    };

    class CBorderPass : public IPassElement {
      public:
        CBorderPass(WP<IHyprWindowDecoration> deco, float a, const Render::SWindowRenderPresentation& presentation);
        virtual ~CBorderPass() = default;

        virtual std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
        virtual bool                          needsLiveBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual bool needsPrecomputeBlur(Render::CRenderContext&) override {
            return false;
        }
        virtual std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
        virtual const char*         passName() override {
            return "CSmokeBorderPass";
        }
        virtual ePassElementType type() override {
            return EK_CUSTOM;
        }

      private:
        WP<IHyprWindowDecoration>         m_deco;
        float                             m_a = 1.F;
        Render::SWindowRenderPresentation m_presentation;
    };

    void destroyBorderGL();
}
