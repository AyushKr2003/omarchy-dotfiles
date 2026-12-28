// Renders the electric / plasma pointer offscreen (EGL, no compositor) and
// writes frames as PPM, over a dark and a light background, so the look can
// be checked without loading the plugin.
//
//   c++ -std=c++23 -O2 -I../src fxpreview.cpp -lEGL -lGLESv2 -o fxpreview
//   ./fxpreview electric|plasma outdir [frames]   (60 fps; frames -> ffmpeg)

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../src/Shaders.hpp"
#include "../src/FxShaders.hpp"
#include "../src/FxSim.hpp"

using namespace Smoke;
using Fx::V2;

static GLuint sh(GLenum t, const char* s) {
    GLuint x = glCreateShader(t);
    glShaderSource(x, 1, &s, nullptr);
    glCompileShader(x);
    GLint ok;
    glGetShaderiv(x, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(x, sizeof log, nullptr, log);
        fprintf(stderr, "shader: %s\n", log);
        exit(1);
    }
    return x;
}

int main(int argc, char** argv) {
    const std::string style = argc > 1 ? argv[1] : "electric";
    const std::string out   = argc > 2 ? argv[2] : ".";
    const int frames        = argc > 3 ? atoi(argv[3]) : 150;
    const int W = 360, H = 240;

    auto getDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay dpy = getDisplay ? getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(dpy, nullptr, nullptr)) { fprintf(stderr, "egl init\n"); return 1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg; EGLint n;
    eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n);
    EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, n ? cfg : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctxAttr);
    if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) { fprintf(stderr, "egl ctx\n"); return 1; }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, sh(GL_VERTEX_SHADER, Shaders::VERT));
    glAttachShader(prog, sh(GL_FRAGMENT_SHADER, Shaders::FX));
    glLinkProgram(prog);
    GLint ok; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { fprintf(stderr, "link failed\n"); return 1; }

    GLuint tex, fbo, vao;
    glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glViewport(0, 0, W, H);
    glUseProgram(prog);

    const float accent[3] = {0.49F, 0.81F, 1.0F}; // a cyan-ish accent
    const bool  plasma    = style == "plasma";
    const float scale     = 1.F;

    Fx::SFxParams P;
    P.style = plasma ? Fx::STYLE_PLASMA : Fx::STYLE_ELECTRIC;
    std::copy(accent, accent + 3, P.rgb);
    if (plasma) { P.fade = 0.6F; P.head = 12.F; P.width = 5.F; P.stylus = !getenv("ENERGY"); if (P.stylus) P.width = P.head; }
    else        { P.fade = 0.35F; P.head = 9.F; P.width = 3.F; P.flicker = 14.F; }

    // The mouse, at 1 kHz: a fast swoop, a slow drift, a rest, then a flick.
    auto mouse = [&](double t, bool& moving) -> V2 {
        moving = true;
        if (t < 0.5) { float u = float(t / 0.5); return {40.F + 270.F * u, 120.F - 70.F * std::sin(u * 6.F)}; }
        if (t < 1.2) { float u = float((t - 0.5) / 0.7); return {310.F - 60.F * u, 120.F + 50.F * std::sin(u * 3.F) * u}; }
        if (t < 1.9) { moving = false; return {250.F, 120.F + 50.F * std::sin(3.F)}; }
        float u = std::min(1.F, float((t - 1.9) / 0.25)); if (t > 2.15) moving = false;
        return {250.F - 180.F * u, 127.F + 60.F * u};
    };

    Fx::CFxSim sim;
    double     mt = 0.0;
    for (int f = 0; f < frames; ++f) {
        const double now = f / 60.0;
        for (; mt <= now; mt += 0.001) {
            bool moving; V2 m = mouse(mt, moving);
            if (moving) sim.addPoint(m, mt);
        }
        sim.step(now, P);
        auto F = sim.build(now, P, scale, {0.F, 0.F});
        const auto& segs = F.segs;
        std::vector<float> s(std::max<size_t>(1, segs.size()) * 4), d(std::max<size_t>(1, segs.size()) * 4);
        for (size_t i = 0; i < segs.size(); ++i) {
            s[i * 4 + 0] = segs[i].a.x; s[i * 4 + 1] = segs[i].a.y; s[i * 4 + 2] = segs[i].b.x; s[i * 4 + 3] = segs[i].b.y;
            d[i * 4 + 0] = segs[i].ia; d[i * 4 + 1] = segs[i].ib; d[i * 4 + 2] = segs[i].sa; d[i * 4 + 3] = segs[i].sb;
        }
        int nPart = int(F.parts.size() / 4);
        std::vector<float> parts = F.parts; parts.resize(std::max(4, nPart * 4));
        auto U = [&](const char* n) { return glGetUniformLocation(prog, n); };
        glUniform2f(U("uBox"), W, H);
        glUniform1f(U("uTime"), float(now));
        glUniform3fv(U("uColor"), 1, accent);
        glUniform1i(U("uStyle"), plasma ? 2 : 1);
        glUniform1i(U("uCount"), (int)segs.size());
        glUniform4fv(U("uSeg"), std::max<int>(1, segs.size()), s.data());
        glUniform4fv(U("uSegD"), std::max<int>(1, segs.size()), d.data());
        glUniform1i(U("uPartCount"), nPart);
        glUniform4fv(U("uPart"), std::max(1, nPart), parts.data());
        glUniform2f(U("uHead"), F.head.x, F.head.y);
        glUniform1f(U("uHeadR"), P.head * scale);
        glUniform1f(U("uHeadI"), F.headI);
        glUniform1f(U("uWidth"), P.width * scale);
        glUniform1f(U("uGlow"), P.glow);
        glUniform1f(U("uScale"), scale);
        glUniform2f(U("uVel"), F.vel.x, F.vel.y);
        glUniform2f(U("uSlosh"), F.slosh.x, F.slosh.y);
        glUniform1f(U("uEnergy"), F.energy);
        glUniform1f(U("uFlash"), F.flash);
        glUniform1f(U("uPhase"), F.phase);
        glUniform1i(U("uStylus"), F.stylus ? 1 : 0);
        glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        std::vector<unsigned char> px(W * H * 4);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        char name[64]; snprintf(name, sizeof name, "/%s_%03d.ppm", style.c_str(), f);
        std::string path = out + name;
        FILE* fp = fopen(path.c_str(), "wb");
        fprintf(fp, "P6\n%d %d\n255\n", W * 2, H);
        for (int y = 0; y < H; ++y)
            for (int half = 0; half < 2; ++half)
                for (int x = 0; x < W; ++x) {
                    const unsigned char* c = &px[(y * W + x) * 4];
                    const float bg = half == 0 ? 0.09F : 0.93F;
                    const float a  = c[3] / 255.F;
                    for (int k = 0; k < 3; ++k) fputc((int)(std::min(c[k] / 255.F + bg * (1.F - a), 1.F) * 255.F), fp);
                }
        fclose(fp);
    }
    printf("ok %s\n", style.c_str());
}
