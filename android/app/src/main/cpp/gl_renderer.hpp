#pragma once
#include <GLES3/gl3.h>
#include <cstdint>

class GlRenderer {
public:
    void init();
    void resize(int width, int height);
    // fxMask: bit 0 = scanlines, bit 1 = grade de pixels.
    void render(const uint32_t* fb, int fbW, int fbH, bool linearFilter, int fxMask, float ghost, float bright, float contrast, float sat);
    void destroy();

private:
    GLuint progFast_ = 0;
    GLuint progFx_ = 0;
    GLuint activeProg_ = 0;
    GLuint tex_[2]{0, 0};
    int curTex_ = 0;
    int fbW_ = 160;
    int fbH_ = 144;
    GLuint vao_ = 0;
    GLint uK_ = -1;
    GLint uR_ = -1;
    GLint uTexPrev_ = -1;
    GLint uGhost_ = -1;
    GLint uAdj_ = -1;
    bool linear_ = false;
    int fx_ = -1;
    float lastGhost_ = -1.0f;
    float lastBright_ = -1.0f;
    float lastContrast_ = -1.0f;
    float lastSat_ = -1.0f;
};
