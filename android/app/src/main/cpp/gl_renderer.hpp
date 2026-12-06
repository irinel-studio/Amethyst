#pragma once
#include <GLES3/gl3.h>
#include <cstdint>
#include <vector>

#include "pixel_scaler.hpp"

class GlRenderer {
public:
    void init();
    void resize(int width, int height);
    // filterMode: ver pixel_scaler.hpp (0 Pixelado, 1 Suave, 2 Nítido, 3 Scale2x, 4 xBR 2x, 5 xBR 4x).
    // fxMask: bit 0 = scanlines, bit 1 = grade de pixels.
    void render(const uint32_t* fb, int fbW, int fbH, int filterMode, int fxMask, float ghost, float bright, float contrast, float sat);
    void destroy();

private:
    struct Prog {
        GLuint id = 0;
        GLint uK = -1, uR = -1, uGhost = -1, uAdj = -1, uTs = -1, uSc = -1;
        int fx_ = -1;
        float ghost = -1.0f, bright = -1.0f, contrast = -1.0f, sat = -1.0f;
        float rW = -1.0f, rH = -1.0f, tsW = -1.0f, tsH = -1.0f, scX = -1.0f, scY = -1.0f;
        void build(bool fx, bool sharp);
        void release();
    };

    void allocTextures(int w, int h);

    // [rápido, rápido nítido, efeitos, efeitos nítido]
    Prog progs_[4];
    GLuint activeProg_ = 0;
    GLuint tex_[2]{0, 0};
    int curTex_ = 0;
    int texW_ = 160;
    int texH_ = 144;
    int srcW_ = 160;
    int srcH_ = 144;
    int viewW_ = 1;
    int viewH_ = 1;
    GLuint vao_ = 0;
    bool linear_ = false;
    int mode_ = -1;
    bool haveRaw_ = false;
    std::vector<uint32_t> raw_;
    pxs::Scaler scaler_;
};
