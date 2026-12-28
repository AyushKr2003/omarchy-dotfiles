#pragma once

// Raw GL helpers shared by the cursor smoke and the window-border smoke.

#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Texture.hpp>

#include <GLES3/gl32.h>

namespace Smoke::GLUtil {

    // GL state bracket: everything we touch outside Hyprland's own wrappers is
    // read back and restored, so Hyprland's cached GL state stays truthful.
    struct SRawGlState {
        GLint     program = 0, vao = 0, activeTex = GL_TEXTURE0;
        GLint     tex[3]  = {};
        GLboolean stencil = GL_FALSE;
        bool      blend   = false;

        void      save() {
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
            glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
            for (int i = 0; i < 3; ++i) {
                glActiveTexture(GL_TEXTURE0 + i);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
            }
            stencil = glIsEnabled(GL_STENCIL_TEST);
            blend   = Render::GL::g_pHyprOpenGL->blendEnabled();
        }

        void restore() {
            for (int i = 0; i < 3; ++i) {
                glActiveTexture(GL_TEXTURE0 + i);
                glBindTexture(GL_TEXTURE_2D, tex[i]);
            }
            glActiveTexture(activeTex);
            glBindVertexArray(vao);
            glUseProgram(program);
            if (stencil)
                glEnable(GL_STENCIL_TEST);
            Render::GL::g_pHyprOpenGL->blend(blend);
        }
    };

    inline void bindTex(int unit, const SP<Render::IFramebuffer>& fb) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, fb->getTexture()->m_texID);
    }

    inline void drawTo(const SP<Render::IFramebuffer>& fb) {
        fb->bind(); // goes through Hyprland's cache and sets the viewport
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}
