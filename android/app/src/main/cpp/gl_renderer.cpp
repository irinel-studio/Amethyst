#include "gl_renderer.hpp"

namespace {
constexpr const char* kVertSrc = R"(#version 300 es
uniform highp vec2 r;
out mediump vec2 v;
out highp vec2 w;
void main() {
    vec2 q = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v = vec2(q.x, 1.0 - q.y);
    w = v * r;
    gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* kFragSrc = R"(#version 300 es
precision mediump float;
uniform lowp sampler2D t;
uniform mediump vec2 k;
in mediump vec2 v;
in highp vec2 w;
out lowp vec4 o;
void main() {
    lowp vec3 c = texture(t, v).rgb;
    if (k.x > 0.0 || k.y > 0.0) {
        highp vec2 f = abs(fract(w) - 0.5) * 2.0;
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
} // namespace

void GlRenderer::init() {
    destroy();
    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragSrc);
    prog_ = glCreateProgram();
    glAttachShader(prog_, vs);
    glAttachShader(prog_, fs);
    glLinkProgram(prog_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "t"), 0);
    uK_ = glGetUniformLocation(prog_, "k");
    uR_ = glGetUniformLocation(prog_, "r");

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 160, 144);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glUniform2f(uR_, 160.0f, 144.0f);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);

    linear_ = true; // force parameter set on first render
    fx_ = -1;
}

void GlRenderer::resize(int width, int height) {
    glViewport(0, 0, width, height);
}

void GlRenderer::render(const uint32_t* fb, bool linearFilter, int fxMask) {
    if (!prog_ || !tex_) return;
    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    if (linear_ != linearFilter) {
        linear_ = linearFilter;
        GLint f = linearFilter ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
    }
    if (fx_ != fxMask) {
        fx_ = fxMask;
        glUniform2f(uK_, (fxMask & 2) ? 0.45f : 0.0f, (fxMask & 1) ? 0.55f : 0.0f);
    }
    if (fb) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 160, 144, GL_RGBA, GL_UNSIGNED_BYTE, fb);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GlRenderer::destroy() {
    if (tex_) { glDeleteTextures(1, &tex_); tex_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (prog_) { glDeleteProgram(prog_); prog_ = 0; }
}
