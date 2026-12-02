#include "gl_renderer.hpp"

namespace {
// Shader rapido (Mali Fast-Path): zero desvios, zero uniforms por fragmento, apenas lowp texture fetch.
constexpr const char* kFastVertSrc = R"(#version 300 es
out mediump vec2 v;
void main() {
    mediump vec2 q = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v = vec2(q.x, 1.0 - q.y);
    gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* kFastFragSrc = R"(#version 300 es
precision lowp float;
uniform lowp sampler2D t;
in mediump vec2 v;
out lowp vec4 o;
void main() {
    o = vec4(texture(t, v).rgb, 1.0);
})";

// Shader completo para efeitos (Ghosting, LCD Color sem pow() caro na Mali, Brilho/Contraste/Saturacao, Scanlines/Grade).
constexpr const char* kFxVertSrc = R"(#version 300 es
uniform mediump vec2 r;
out mediump vec2 v;
out mediump vec2 w;
void main() {
    mediump vec2 q = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v = vec2(q.x, 1.0 - q.y);
    w = v * r;
    gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* kFxFragSrc = R"(#version 300 es
precision mediump float;
uniform lowp sampler2D t;
uniform lowp sampler2D tp;
uniform mediump vec2 k;
uniform mediump float g;
uniform mediump vec3 adj;
uniform lowp float lcd;
in mediump vec2 v;
in mediump vec2 w;
out lowp vec4 o;
void main() {
    lowp vec3 c = texture(t, v).rgb;
    if (g > 0.01) {
        c = mix(c, texture(tp, v).rgb, g);
    }
    if (lcd > 0.5) {
        c = max(c, vec3(0.0));
        // Aproximacao de gamma ~1.16 em 1 MAD (evita pow() transcendental pesado na GPU Mali)
        c = c * (vec3(0.84) + 0.16 * c);
        c = vec3(
            0.86 * c.r + 0.10 * c.g + 0.04 * c.b,
            0.05 * c.r + 0.85 * c.g + 0.10 * c.b,
            0.02 * c.r + 0.12 * c.g + 0.86 * c.b
        );
    }
    if (adj.x != 1.0 || adj.y != 1.0 || adj.z != 1.0) {
        c = (c - 0.5) * adj.y + 0.5;
        c *= adj.x;
        lowp float luma = dot(c, vec3(0.299, 0.587, 0.114));
        c = mix(vec3(luma), c, adj.z);
        c = clamp(c, 0.0, 1.0);
    }
    if (k.x > 0.0 || k.y > 0.0) {
        mediump vec2 f = abs(fract(w) - 0.5) * 2.0;
        mediump vec2 m = 1.0 - k * f * f * f;
        c *= m.x * m.y;
    }
    o = vec4(c, 1.0);
})";

GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

GLuint buildProgram(const char* vSrc, const char* fSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fSrc);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}
} // namespace

void GlRenderer::init() {
    destroy();
    progFast_ = buildProgram(kFastVertSrc, kFastFragSrc);
    progFx_ = buildProgram(kFxVertSrc, kFxFragSrc);

    glUseProgram(progFast_);
    glUniform1i(glGetUniformLocation(progFast_, "t"), 0);

    glUseProgram(progFx_);
    glUniform1i(glGetUniformLocation(progFx_, "t"), 0);
    uTexPrev_ = glGetUniformLocation(progFx_, "tp");
    glUniform1i(uTexPrev_, 1);
    uK_ = glGetUniformLocation(progFx_, "k");
    uR_ = glGetUniformLocation(progFx_, "r");
    uGhost_ = glGetUniformLocation(progFx_, "g");
    uAdj_ = glGetUniformLocation(progFx_, "adj");
    uLcd_ = glGetUniformLocation(progFx_, "lcd");
    glUniform2f(uR_, 160.0f, 144.0f);
    glUniform1f(uGhost_, 0.0f);
    glUniform3f(uAdj_, 1.0f, 1.0f, 1.0f);

    glUseProgram(progFast_);
    activeProg_ = progFast_;

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    glGenTextures(2, tex_);
    for (int i = 0; i < 2; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex_[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 160, 144);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glActiveTexture(GL_TEXTURE0);
    curTex_ = 0;

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);

    linear_ = false;
    fbW_ = 160;
    fbH_ = 144;
    fx_ = -1;
    lastGhost_ = -1.0f;
    lastBright_ = -1.0f;
    lastContrast_ = -1.0f;
    lastSat_ = -1.0f;
}

void GlRenderer::resize(int width, int height) {
    glViewport(0, 0, width, height);
}

void GlRenderer::render(const uint32_t* fb, int fbW, int fbH, bool linearFilter, int fxMask, float ghost, float bright, float contrast, float sat) {
    if (!progFast_ || !progFx_ || !tex_[0]) return;
    const bool useFx = (fxMask != 0) || (ghost > 0.01f) || (bright != 1.0f) || (contrast != 1.0f) || (sat != 1.0f);

    if (fb && (fbW != fbW_ || fbH != fbH_)) {
        fbW_ = fbW;
        fbH_ = fbH;
        glDeleteTextures(2, tex_);
        glGenTextures(2, tex_);
        GLint f = linearFilter ? GL_LINEAR : GL_NEAREST;
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, tex_[i]);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, fbW_, fbH_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        }
        glActiveTexture(GL_TEXTURE0);
        if (activeProg_ != progFx_) {
            glUseProgram(progFx_);
            activeProg_ = progFx_;
        }
        glUniform2f(uR_, static_cast<float>(fbW_), static_cast<float>(fbH_));
    }
    if (fb) {
        curTex_ ^= 1;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_[curTex_]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fbW_, fbH_, GL_RGBA, GL_UNSIGNED_BYTE, fb);
    }
    if (linear_ != linearFilter) {
        linear_ = linearFilter;
        GLint f = linearFilter ? GL_LINEAR : GL_NEAREST;
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, tex_[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_[curTex_]);
    }

    const GLuint targetProg = useFx ? progFx_ : progFast_;
    if (activeProg_ != targetProg) {
        glUseProgram(targetProg);
        activeProg_ = targetProg;
    }

    if (useFx) {
        if (ghost > 0.01f) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, tex_[curTex_ ^ 1]);
            glActiveTexture(GL_TEXTURE0);
        }
        if (fx_ != fxMask) {
            fx_ = fxMask;
            glUniform2f(uK_, (fxMask & 2) ? 0.45f : 0.0f, (fxMask & 1) ? 0.55f : 0.0f);
            glUniform1f(uLcd_, (fxMask & 4) ? 1.0f : 0.0f);
        }
        if (lastGhost_ != ghost) {
            lastGhost_ = ghost;
            glUniform1f(uGhost_, ghost);
        }
        if (lastBright_ != bright || lastContrast_ != contrast || lastSat_ != sat) {
            lastBright_ = bright;
            lastContrast_ = contrast;
            lastSat_ = sat;
            glUniform3f(uAdj_, bright, contrast, sat);
        }
    }

    // Tile discard hint para GPU Mali TBDR: evita readback da DRAM antes do fullscreen triangle.
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GlRenderer::destroy() {
    if (tex_[0] || tex_[1]) { glDeleteTextures(2, tex_); tex_[0] = 0; tex_[1] = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (progFast_) { glDeleteProgram(progFast_); progFast_ = 0; }
    if (progFx_) { glDeleteProgram(progFx_); progFx_ = 0; }
    activeProg_ = 0;
}
