#include "gl_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
// Os shaders são montados a partir de um corpo comum com #define:
//   FX    = efeitos (Ghosting, Brilho/Contraste/Saturação, Scanlines/Grade)
//   SHARP = amostragem "Nítida" (bilinear só na borda entre pixels), usada pelo filtro Nítido e pelos
//           filtros HQ (Scale2x/xBR), que já chegam ampliados pela CPU.
// Sem FX e sem SHARP fica o caminho rápido (Mali Fast-Path): um único texture fetch em lowp.
// A correção de cor LCD não fica aqui: os núcleos aplicam nas paletas (poucas cores, uma vez).
constexpr const char* kVertBody = R"(
#ifdef FX
uniform mediump vec2 r;
out mediump vec2 w;
#endif
out VP vec2 v;
void main() {
    highp vec2 q = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v = vec2(q.x, 1.0 - q.y);
#ifdef FX
    w = v * r;
#endif
    gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* kFragBody = R"(
precision mediump float;
uniform lowp sampler2D t;
in VP vec2 v;
out lowp vec4 o;
#ifdef SHARP
uniform highp vec2 ts;
uniform highp vec2 sc;
#endif
#ifdef FX
uniform lowp sampler2D tp;
uniform mediump vec2 k;
uniform mediump float g;
uniform mediump vec3 adj;
in mediump vec2 w;
#endif
void main() {
#ifdef SHARP
    highp vec2 tx = v * ts;
    highp vec2 fl = floor(tx);
    highp vec2 cd = (tx - fl) - 0.5;
    highp vec2 rr = 0.5 - 0.5 / sc;
    highp vec2 uv = (fl + (cd - clamp(cd, -rr, rr)) * sc + 0.5) / ts;
#else
    VP vec2 uv = v;
#endif
    lowp vec3 c = texture(t, uv).rgb;
#ifdef FX
    if (g > 0.01) {
        c = mix(c, texture(tp, uv).rgb, g);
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
#endif
    o = vec4(c, 1.0);
})";

GLuint compileShader(GLenum type, const char* prefix, const char* body) {
    GLuint s = glCreateShader(type);
    const char* srcs[2] = {prefix, body};
    glShaderSource(s, 2, srcs, nullptr);
    glCompileShader(s);
    return s;
}

GLuint buildProgram(bool fx, bool sharp) {
    static const char* kPrefixes[4] = {
        "#version 300 es\n#define VP mediump\n",
        "#version 300 es\n#define VP highp\n#define SHARP 1\n",
        "#version 300 es\n#define VP mediump\n#define FX 1\n",
        "#version 300 es\n#define VP highp\n#define SHARP 1\n#define FX 1\n",
    };
    const char* prefix = kPrefixes[(fx ? 2 : 0) | (sharp ? 1 : 0)];
    GLuint vs = compileShader(GL_VERTEX_SHADER, prefix, kVertBody);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, prefix, kFragBody);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}
} // namespace

void GlRenderer::Prog::build(bool fx, bool sharp) {
    id = buildProgram(fx, sharp);
    glUseProgram(id);
    glUniform1i(glGetUniformLocation(id, "t"), 0);
    uK = glGetUniformLocation(id, "k");
    uR = glGetUniformLocation(id, "r");
    uGhost = glGetUniformLocation(id, "g");
    uAdj = glGetUniformLocation(id, "adj");
    uTs = glGetUniformLocation(id, "ts");
    uSc = glGetUniformLocation(id, "sc");
    const GLint tp = glGetUniformLocation(id, "tp");
    if (tp >= 0) glUniform1i(tp, 1);
    fx_ = -1;
    ghost = bright = contrast = sat = -1.0f;
    rW = rH = tsW = tsH = scX = scY = -1.0f;
}

void GlRenderer::Prog::release() {
    if (id) glDeleteProgram(id);
    id = 0;
}

void GlRenderer::allocTextures(int w, int h) {
    if (tex_[0] || tex_[1]) glDeleteTextures(2, tex_);
    glGenTextures(2, tex_);
    texW_ = w;
    texH_ = h;
    const GLint f = linear_ ? GL_LINEAR : GL_NEAREST;
    for (int i = 0; i < 2; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex_[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
    }
    glActiveTexture(GL_TEXTURE0);
    curTex_ = 0;
}

void GlRenderer::init() {
    destroy();
    for (int i = 0; i < 4; ++i) progs_[i].build((i & 2) != 0, (i & 1) != 0);
    glUseProgram(progs_[0].id);
    activeProg_ = progs_[0].id;

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    linear_ = false;
    allocTextures(160, 144);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);

    srcW_ = 160;
    srcH_ = 144;
    mode_ = -1;
    haveRaw_ = false;
}

void GlRenderer::resize(int width, int height) {
    glViewport(0, 0, width, height);
    viewW_ = width;
    viewH_ = height;
}

void GlRenderer::render(const uint32_t* fb, int fbW, int fbH, int filterMode, int fxMask, float ghost, float bright, float contrast, float sat) {
    if (!progs_[0].id || !tex_[0]) return;
    fxMask &= 3;
    filterMode = pxs::clampMode(filterMode);
    const bool useFx = (fxMask != 0) || (ghost > 0.01f) || (bright != 1.0f) || (contrast != 1.0f) || (sat != 1.0f);
    const int kind = pxs::sampleKind(filterMode);
    const bool prescale = pxs::prescaleFactor(filterMode) > 1;

    // Guarda o último quadro cru: trocar de filtro com o jogo pausado refaz a imagem na hora.
    if (fb) {
        const size_t n = static_cast<size_t>(fbW) * fbH;
        raw_.resize(n);
        std::memcpy(raw_.data(), fb, n * sizeof(uint32_t));
        srcW_ = fbW;
        srcH_ = fbH;
        haveRaw_ = true;
    }
    const bool modeChanged = (filterMode != mode_);
    mode_ = filterMode;

    const bool wantLinear = (kind != 0);
    if (linear_ != wantLinear) {
        linear_ = wantLinear;
        const GLint f = wantLinear ? GL_LINEAR : GL_NEAREST;
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, tex_[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_[curTex_]);
    }

    if (haveRaw_ && (fb || (modeChanged && prescale) || (modeChanged && (texW_ != srcW_ || texH_ != srcH_)))) {
        const uint32_t* up = fb ? fb : raw_.data();
        int upW = srcW_, upH = srcH_;
        if (prescale) up = scaler_.run(raw_.data(), srcW_, srcH_, filterMode, upW, upH);
        if (upW != texW_ || upH != texH_) {
            allocTextures(upW, upH);
            // As duas texturas recebem o quadro, para o Ghosting não misturar lixo no primeiro quadro.
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, tex_[1]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, upW, upH, GL_RGBA, GL_UNSIGNED_BYTE, up);
        }
        curTex_ ^= 1;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex_[curTex_]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, upW, upH, GL_RGBA, GL_UNSIGNED_BYTE, up);
    }

    Prog& p = progs_[(useFx ? 2 : 0) | (kind == 2 ? 1 : 0)];
    if (activeProg_ != p.id) {
        glUseProgram(p.id);
        activeProg_ = p.id;
    }

    if (kind == 2) {
        const float tw = static_cast<float>(texW_), th = static_cast<float>(texH_);
        const float sx = std::max(1.0f, std::floor(static_cast<float>(viewW_) / tw));
        const float sy = std::max(1.0f, std::floor(static_cast<float>(viewH_) / th));
        if (p.tsW != tw || p.tsH != th) { p.tsW = tw; p.tsH = th; glUniform2f(p.uTs, tw, th); }
        if (p.scX != sx || p.scY != sy) { p.scX = sx; p.scY = sy; glUniform2f(p.uSc, sx, sy); }
    }

    if (useFx) {
        if (ghost > 0.01f) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, tex_[curTex_ ^ 1]);
            glActiveTexture(GL_TEXTURE0);
        }
        // Scanlines/Grade sempre medidas em pixels do console, mesmo com a imagem pré-ampliada.
        const float rw = static_cast<float>(srcW_), rh = static_cast<float>(srcH_);
        if (p.rW != rw || p.rH != rh) { p.rW = rw; p.rH = rh; glUniform2f(p.uR, rw, rh); }
        if (p.fx_ != fxMask) {
            p.fx_ = fxMask;
            glUniform2f(p.uK, (fxMask & 2) ? 0.45f : 0.0f, (fxMask & 1) ? 0.55f : 0.0f);
        }
        if (p.ghost != ghost) {
            p.ghost = ghost;
            glUniform1f(p.uGhost, ghost);
        }
        if (p.bright != bright || p.contrast != contrast || p.sat != sat) {
            p.bright = bright;
            p.contrast = contrast;
            p.sat = sat;
            glUniform3f(p.uAdj, bright, contrast, sat);
        }
    }

    // Tile discard hint para GPU Mali TBDR: evita readback da DRAM antes do fullscreen triangle.
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GlRenderer::destroy() {
    if (tex_[0] || tex_[1]) { glDeleteTextures(2, tex_); tex_[0] = 0; tex_[1] = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    for (auto& p : progs_) p.release();
    activeProg_ = 0;
}
