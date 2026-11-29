#pragma once
#include <GLES3/gl3.h>
#include <cstdint>

class GlRenderer {
public:
    void init();
    void resize(int width, int height);
    void render(const uint32_t* fb, bool linearFilter, int fxMask);
    void destroy();

private:
    GLuint prog_ = 0;
    GLuint tex_ = 0;
    GLuint vao_ = 0;
    GLint uK_ = -1;
    GLint uR_ = -1;
    bool linear_ = false;
    int fx_ = -1;
};
