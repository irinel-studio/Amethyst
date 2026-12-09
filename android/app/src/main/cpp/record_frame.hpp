#pragma once
// Gravador de vídeo interno: guarda o último quadro do jogo e monta o quadro final do vídeo
// em YUV (o formato que o codificador H.264 do Android aceita).
//
// O vídeo é uma tela larga (16:9) preta, com o jogo ampliado no centro (sem borrar) e, se o jogador
// quiser, o controle desenhado nas laterais pretas: direcional à esquerda, A/B à direita, Select/Start
// embaixo (e L/R em cima no GBA). Cada botão acende quando é apertado, como em lives e speedruns.
// Só a imagem do jogo entra no vídeo: os controles de verdade na tela do celular nunca aparecem.
// O jogo sai com o mesmo visual da tela: filtro (Pixelado, Suave, Nítido, Scale2x, xBR), efeito LCD
// (scanlines/grade), ghosting e brilho/contraste/saturação, com as mesmas contas de pixel_scaler.hpp.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "pixel_scaler.hpp"

class RecordFrame {
public:
    static constexpr int kMaxW = 256;   // SNES: 256x224
    static constexpr int kMaxH = 224;

    // Bits de entrada (1 = apertado): 0..3 direita, esquerda, cima, baixo;
    // 4..9 A, B, Select, Start, R, L.
    std::atomic<uint32_t> inputMask{0};
    std::atomic<bool> on{false};

    void store(const uint32_t* src, int w, int h) {
        std::lock_guard<std::mutex> lk(mtx_);
        if (w == w_ && h == h_) prev_ = frame_;
        else std::memcpy(prev_.data(), src, static_cast<size_t>(w) * h * sizeof(uint32_t));
        std::memcpy(frame_.data(), src, static_cast<size_t>(w) * h * sizeof(uint32_t));
        w_ = w;
        h_ = h;
    }

    // Visual escolhido nas configurações de vídeo (atualizado a cada quadro da tela).
    void setLook(int filterMode, int fxMask, float ghost, float bright, float contrast, float sat) {
        std::lock_guard<std::mutex> lk(lookMtx_);
        look_ = Look{pxs::clampMode(filterMode), fxMask & 3, ghost, bright, contrast, sat};
    }

    // overlay: 0 = só o jogo, diferente de 0 = controle nas laterais pretas.
    // Planos Y/U/V no layout que o MediaCodec entregou (rowStride / pixelStride).
    bool fillYuv(uint8_t* yP, int yStride, size_t yCap,
                 uint8_t* uP, uint8_t* vP, int uvStride, int uvPixStride, size_t uCap, size_t vCap,
                 int outW, int outH, int overlay, bool gba) {
        int sw, sh;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            sw = w_;
            sh = h_;
            src_.assign(frame_.begin(), frame_.begin() + sw * sh);
            prevSrc_.assign(prev_.begin(), prev_.begin() + sw * sh);
        }
        Look lk;
        {
            std::lock_guard<std::mutex> g(lookMtx_);
            lk = look_;
        }
        if (sw <= 0 || sh <= 0 || outW < 64 || outH < 64 || (outW & 1) || (outH & 1)) return false;
        // Confere se os planos comportam o quadro inteiro antes de escrever.
        const size_t needY = static_cast<size_t>(yStride) * (outH - 1) + outW;
        const size_t needUV = static_cast<size_t>(uvStride) * (outH / 2 - 1) + static_cast<size_t>(uvPixStride) * (outW / 2 - 1) + 1;
        if (needY > yCap || needUV > uCap || needUV > vCap) return false;

        // Tamanho do jogo: ampliação inteira (pixels nítidos). Com controle, sobra espaço nas laterais.
        const bool ctrl = overlay != 0;
        const int maxW = ctrl ? static_cast<int>(outW * 0.58f) : outW;
        const int maxH = ctrl ? static_cast<int>(outH * 0.92f) : outH;
        const int scale = std::max(1, std::min(maxW / sw, maxH / sh));
        const int dw = sw * scale, dh = sh * scale;
        const int ox = ((outW - dw) / 2) & ~1, oy = ((outH - dh) / 2) & ~1;

        // Fundo (barras pretas + controle) só é refeito quando muda um botão ou o tamanho.
        const uint32_t mask = ctrl ? inputMask.load(std::memory_order_relaxed) : 0u;
        const uint64_t key = (static_cast<uint64_t>(outW) << 40) ^ (static_cast<uint64_t>(outH) << 24) ^
                             (static_cast<uint64_t>(ox) << 8) ^ (ctrl ? 1u : 0u) ^ (gba ? 2u : 0u) ^
                             (static_cast<uint64_t>(dw) << 50);
        if (!bgValid_ || key != bgKey_ || mask != bgMask_) {
            buildBackground(outW, outH, ox, dw, ctrl, gba, mask);
            bgKey_ = key;
            bgMask_ = mask;
            bgValid_ = true;
        }

        // Copia o fundo pronto para os planos do codificador.
        const int uvW = outW / 2, uvH = outH / 2;
        for (int y = 0; y < outH; ++y)
            std::memcpy(yP + static_cast<size_t>(y) * yStride, bgY_.data() + static_cast<size_t>(y) * outW, outW);
        for (int y = 0; y < uvH; ++y) {
            uint8_t* ur = uP + static_cast<size_t>(y) * uvStride;
            uint8_t* vr = vP + static_cast<size_t>(y) * uvStride;
            const uint8_t* bu = bgU_.data() + static_cast<size_t>(y) * uvW;
            const uint8_t* bv = bgV_.data() + static_cast<size_t>(y) * uvW;
            if (uvPixStride == 1) {
                std::memcpy(ur, bu, uvW);
                std::memcpy(vr, bv, uvW);
            } else {
                for (int x = 0; x < uvW; ++x) { ur[x * uvPixStride] = bu[x]; vr[x * uvPixStride] = bv[x]; }
            }
        }

        // Jogo ampliado no centro, com o filtro e os efeitos da tela.
        game_.resize(static_cast<size_t>(dw) * dh);
        pxs::adjustColors(src_.data(), prevSrc_.data(), sw * sh, lk.ghost, lk.bright, lk.contrast, lk.sat);
        int iw = sw, ih = sh;
        const uint32_t* img = scaler_.run(src_.data(), sw, sh, lk.mode, iw, ih);
        resampler_.run(img, iw, ih, dw, dh, pxs::sampleKind(lk.mode), sw, sh,
                       (lk.fx & 2) ? 0.45f : 0.0f, (lk.fx & 1) ? 0.55f : 0.0f, game_.data());
        yuvFromRgb(game_.data(), dw, dw, dh,
                   yP + static_cast<size_t>(oy) * yStride + ox, yStride,
                   uP + static_cast<size_t>(oy / 2) * uvStride + static_cast<size_t>(ox / 2) * uvPixStride,
                   vP + static_cast<size_t>(oy / 2) * uvStride + static_cast<size_t>(ox / 2) * uvPixStride,
                   uvStride, uvPixStride);
        return true;
    }

private:
    std::mutex mtx_;
    std::array<uint32_t, kMaxW * kMaxH> frame_{};
    int w_ = 160;
    int h_ = 144;
    std::array<uint32_t, kMaxW * kMaxH> prev_{};
    std::vector<uint32_t> src_;
    std::vector<uint32_t> prevSrc_;
    std::vector<uint32_t> game_;
    pxs::Scaler scaler_;
    pxs::Resampler resampler_;

    struct Look {
        int mode = 0;
        int fx = 0;
        float ghost = 0.f, bright = 1.f, contrast = 1.f, sat = 1.f;
    };
    std::mutex lookMtx_;
    Look look_;

    // Fundo em cache.
    std::vector<uint32_t> bg_;
    std::vector<uint8_t> bgY_, bgU_, bgV_;
    bool bgValid_ = false;
    uint64_t bgKey_ = 0;
    uint32_t bgMask_ = 0;
    int outW_ = 0, outH_ = 0;

    // ---------- Conversão RGBA -> YUV 4:2:0 (BT.601, faixa limitada) ----------
    // As posições de destino já apontam para o canto do retângulo (x e y pares).
    static void yuvFromRgb(const uint32_t* rgb, int rgbStride, int w, int h,
                           uint8_t* yDst, int yStride, uint8_t* uDst, uint8_t* vDst, int uvStride, int uvPix) {
        for (int y = 0; y < h; ++y) {
            const uint32_t* row = rgb + static_cast<size_t>(y) * rgbStride;
            uint8_t* yr = yDst + static_cast<size_t>(y) * yStride;
            for (int x = 0; x < w; ++x) {
                const uint32_t p = row[x];
                const int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
                yr[x] = static_cast<uint8_t>(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            }
        }
        for (int y = 0; y < h / 2; ++y) {
            const uint32_t* r0 = rgb + static_cast<size_t>(y * 2) * rgbStride;
            const uint32_t* r1 = r0 + rgbStride;
            uint8_t* ur = uDst + static_cast<size_t>(y) * uvStride;
            uint8_t* vr = vDst + static_cast<size_t>(y) * uvStride;
            for (int x = 0; x < w / 2; ++x) {
                const uint32_t a = r0[x * 2], b2 = r0[x * 2 + 1], c = r1[x * 2], d = r1[x * 2 + 1];
                const int r = ((a & 0xFF) + (b2 & 0xFF) + (c & 0xFF) + (d & 0xFF)) >> 2;
                const int g = (((a >> 8) & 0xFF) + ((b2 >> 8) & 0xFF) + ((c >> 8) & 0xFF) + ((d >> 8) & 0xFF)) >> 2;
                const int bl = (((a >> 16) & 0xFF) + ((b2 >> 16) & 0xFF) + ((c >> 16) & 0xFF) + ((d >> 16) & 0xFF)) >> 2;
                ur[x * uvPix] = static_cast<uint8_t>(((-38 * r - 74 * g + 112 * bl + 128) >> 8) + 128);
                vr[x * uvPix] = static_cast<uint8_t>(((112 * r - 94 * g - 18 * bl + 128) >> 8) + 128);
            }
        }
    }

    // ---------- Desenho do fundo e do controle ----------
    static uint32_t rgba(int r, int g, int b) {
        return 0xFF000000u | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
    }
    static uint32_t hex(uint32_t rgb) { return rgba((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
    static uint32_t lerpCol(uint32_t a, uint32_t b, float t) {
        auto ch = [&](int s) {
            const float va = static_cast<float>((a >> s) & 0xFF), vb = static_cast<float>((b >> s) & 0xFF);
            return static_cast<int>(va + (vb - va) * t);
        };
        return rgba(ch(0), ch(8), ch(16));
    }
    static float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

    void blendf(int x, int y, uint32_t c, float alpha) {
        if (alpha <= 0.f || x < 0 || y < 0 || x >= outW_ || y >= outH_) return;
        alpha = clamp01(alpha);
        uint32_t& d = bg_[static_cast<size_t>(y) * outW_ + x];
        const float ia = 1.f - alpha;
        const int r = static_cast<int>((c & 0xFF) * alpha + (d & 0xFF) * ia);
        const int g = static_cast<int>(((c >> 8) & 0xFF) * alpha + ((d >> 8) & 0xFF) * ia);
        const int b = static_cast<int>(((c >> 16) & 0xFF) * alpha + ((d >> 16) & 0xFF) * ia);
        d = rgba(r, g, b);
    }

    // Pinta uma forma dada pela distância com sinal (negativa por dentro) com borda lisa (anti-serrilhado),
    // degradê vertical, contorno e brilho suave por fora.
    template <class F>
    void paint(int x0, int y0, int x1, int y1, F sdf, uint32_t top, uint32_t bot, int gy0, int gy1,
               uint32_t border, float borderW, uint32_t glow, float glowW, float glowA) {
        x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(outW_, x1); y1 = std::min(outH_, y1);
        const float gh = static_cast<float>(std::max(1, gy1 - gy0));
        for (int y = y0; y < y1; ++y) {
            const float t = clamp01((static_cast<float>(y - gy0)) / gh);
            const uint32_t base = lerpCol(top, bot, t);
            for (int x = x0; x < x1; ++x) {
                const float d = sdf(x + 0.5f, y + 0.5f);
                if (d > 0.5f) {
                    if (glowW > 0.f && d < glowW) {
                        const float k = 1.f - d / glowW;
                        blendf(x, y, glow, glowA * k * k);
                    }
                    continue;
                }
                uint32_t c = base;
                if (borderW > 0.f && d > -borderW) c = lerpCol(base, border, clamp01((d + borderW) * 1.5f));
                blendf(x, y, c, clamp01(0.5f - d));
            }
        }
    }

    static float sdRound(float px, float py, float cx, float cy, float hw, float hh, float r) {
        const float qx = std::fabs(px - cx) - (hw - r), qy = std::fabs(py - cy) - (hh - r);
        const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
        return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
    }
    static float sdCircle(float px, float py, float cx, float cy, float r) {
        const float dx = px - cx, dy = py - cy;
        return std::sqrt(dx * dx + dy * dy) - r;
    }
    // Triângulo apontando para (dirx, diry) (vetor unitário), com centro em (cx, cy) e "raio" s.
    static float sdTri(float px, float py, float cx, float cy, float dirx, float diry, float s) {
        const float tx = -diry, ty = dirx; // perpendicular
        const float ax = cx + dirx * s, ay = cy + diry * s;                                        // ponta
        const float bx = cx - dirx * s * 0.6f + tx * s * 0.9f, by = cy - diry * s * 0.6f + ty * s * 0.9f;
        const float qx = cx - dirx * s * 0.6f - tx * s * 0.9f, qy = cy - diry * s * 0.6f - ty * s * 0.9f;
        const float area = (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
        const float sgn = area > 0.f ? 1.f : -1.f;
        auto edge = [&](float x0, float y0, float x1, float y1) {
            const float ex = x1 - x0, ey = y1 - y0;
            const float len = std::sqrt(ex * ex + ey * ey);
            return sgn * ((px - x0) * ey - (py - y0) * ex) / len; // positivo por fora
        };
        return std::max(edge(ax, ay, bx, by), std::max(edge(bx, by, qx, qy), edge(qx, qy, ax, ay)));
    }

    // Letras 5x7 (só as que o controle usa).
    static const uint8_t* glyph(char c) {
        static const uint8_t A[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        static const uint8_t B[7] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        static const uint8_t L[7] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        static const uint8_t R[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        static const uint8_t S[7] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        static const uint8_t T[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        static const uint8_t E[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        static const uint8_t C[7] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        switch (c) {
            case 'A': return A; case 'B': return B; case 'L': return L; case 'R': return R;
            case 'S': return S; case 'T': return T; case 'E': return E; case 'C': return C;
            default: return nullptr;
        }
    }
    void text(const char* s, int cx, int cy, int p, uint32_t col) {
        const int n = static_cast<int>(std::strlen(s));
        const int tw = n * 5 * p + (n - 1) * p, th = 7 * p;
        int x = cx - tw / 2;
        const int y0 = cy - th / 2;
        for (int i = 0; i < n; ++i, x += 6 * p) {
            const uint8_t* g = glyph(s[i]);
            if (!g) continue;
            for (int gy = 0; gy < 7; ++gy)
                for (int gx = 0; gx < 5; ++gx)
                    if ((g[gy] >> (4 - gx)) & 1)
                        for (int yy = 0; yy < p; ++yy)
                            for (int xx = 0; xx < p; ++xx) blendf(x + gx * p + xx, y0 + gy * p + yy, col, 1.f);
        }
    }

    void buildBackground(int outW, int outH, int ox, int dw, bool ctrl, bool gba, uint32_t m) {
        outW_ = outW;
        outH_ = outH;
        bg_.assign(static_cast<size_t>(outW) * outH, 0xFF000000u);
        if (ctrl) drawControls(outW, outH, ox, ox + dw, gba, m);
        bgY_.assign(static_cast<size_t>(outW) * outH, 16);
        bgU_.assign(static_cast<size_t>(outW / 2) * (outH / 2), 128);
        bgV_.assign(static_cast<size_t>(outW / 2) * (outH / 2), 128);
        yuvFromRgb(bg_.data(), outW, outW, outH, bgY_.data(), outW, bgU_.data(), bgV_.data(), outW / 2, 1);
    }

    void drawControls(int outW, int outH, int gx0, int gx1, bool gba, uint32_t m) {
        const int barL = gx0, barR = outW - gx1;
        const int bw = std::min(barL, barR);
        if (bw < outH / 6) return; // sem espaço nas laterais
        auto pressed = [m](int bit) { return ((m >> bit) & 1u) != 0; };

        const uint32_t offTop = hex(0x2D2644), offBot = hex(0x1A1529), offLine = hex(0x4A4068), offTxt = hex(0x8479B0);
        const uint32_t onDirTop = hex(0xFFE27A), onDirBot = hex(0xFFB81F), onDirLine = hex(0xFFF3C4);
        const uint32_t onBtnTop = hex(0xD9BBFF), onBtnBot = hex(0x9B6CFF), onBtnLine = hex(0xF1E6FF);
        const uint32_t onTxt = hex(0x1B1030), onDirTxt = hex(0x4A3000);
        const int borderPx = std::max(2, outH / 300);
        const float glowW = outH / 36.f;

        const float lcx = barL / 2.f, rcx = gx1 + barR / 2.f;
        const float cy = outH * 0.47f;

        // ----- Direcional (esquerda) -----
        {
            const float a = std::min(bw * 0.24f, outH * 0.13f);
            const float r = a * 0.2f;
            auto cross = [=](float x, float y) {
                return std::min(sdRound(x, y, lcx, cy, 1.5f * a, 0.5f * a, r), sdRound(x, y, lcx, cy, 0.5f * a, 1.5f * a, r));
            };
            const int x0 = static_cast<int>(lcx - 1.5f * a - 4), x1 = static_cast<int>(lcx + 1.5f * a + 4);
            const int y0 = static_cast<int>(cy - 1.5f * a - 4), y1 = static_cast<int>(cy + 1.5f * a + 4);
            paint(x0, y0, x1, y1, cross, offTop, offBot, y0, y1, offLine, static_cast<float>(borderPx), 0, 0.f, 0.f);
            // Centro afundado
            paint(static_cast<int>(lcx - a * 0.4f), static_cast<int>(cy - a * 0.4f), static_cast<int>(lcx + a * 0.4f) + 1,
                  static_cast<int>(cy + a * 0.4f) + 1,
                  [=](float x, float y) { return sdCircle(x, y, lcx, cy, a * 0.3f); },
                  offBot, offTop, static_cast<int>(cy - a * 0.3f), static_cast<int>(cy + a * 0.3f), 0, 0.f, 0, 0.f, 0.f);
            struct Arm { int bit; float dx, dy; };
            const Arm arms[4] = {{0, 1, 0}, {1, -1, 0}, {2, 0, -1}, {3, 0, 1}};
            for (const Arm& arm : arms) {
                const float ax = lcx + arm.dx * a, ay = cy + arm.dy * a;
                const bool on = pressed(arm.bit);
                if (on) {
                    const int ax0 = static_cast<int>(ax - a * 0.5f - glowW - 2), ax1 = static_cast<int>(ax + a * 0.5f + glowW + 2);
                    const int ay0 = static_cast<int>(ay - a * 0.5f - glowW - 2), ay1 = static_cast<int>(ay + a * 0.5f + glowW + 2);
                    paint(ax0, ay0, ax1, ay1, [=](float x, float y) { return sdRound(x, y, ax, ay, 0.5f * a, 0.5f * a, r); },
                          onDirTop, onDirBot, static_cast<int>(ay - a * 0.5f), static_cast<int>(ay + a * 0.5f),
                          onDirLine, static_cast<float>(borderPx), hex(0xFFC21F), glowW, 0.6f);
                }
                const float s = a * 0.26f;
                const float tcx = ax, tcy = ay;
                const float dxn = arm.dx, dyn = arm.dy;
                paint(static_cast<int>(tcx - s * 1.5f), static_cast<int>(tcy - s * 1.5f), static_cast<int>(tcx + s * 1.5f) + 1,
                      static_cast<int>(tcy + s * 1.5f) + 1,
                      [=](float x, float y) { return sdTri(x, y, tcx, tcy, dxn, dyn, s); },
                      on ? onDirTxt : offTxt, on ? onDirTxt : offTxt, 0, 1, 0, 0.f, 0, 0.f, 0.f);
            }
        }

        // ----- Botões A e B (direita) -----
        {
            const float r = std::min(bw * 0.19f, outH * 0.095f);
            struct Btn { int bit; float x, y; const char* label; };
            const Btn btns[2] = {{5, rcx - r * 1.2f, cy + r * 0.95f, "B"}, {4, rcx + r * 1.2f, cy - r * 0.95f, "A"}};
            const int tp = std::max(3, outH / 120);
            for (const Btn& b : btns) {
                const bool on = pressed(b.bit);
                const float bx = b.x, by = b.y;
                const int x0 = static_cast<int>(bx - r - glowW - 2), x1 = static_cast<int>(bx + r + glowW + 2);
                const int y0 = static_cast<int>(by - r - glowW - 2), y1 = static_cast<int>(by + r + glowW + 2);
                paint(x0, y0, x1, y1, [=](float x, float y) { return sdCircle(x, y, bx, by, r); },
                      on ? onBtnTop : offTop, on ? onBtnBot : offBot, static_cast<int>(by - r), static_cast<int>(by + r),
                      on ? onBtnLine : offLine, static_cast<float>(borderPx), hex(0xB98CFF), on ? glowW : 0.f, 0.6f);
                text(b.label, static_cast<int>(bx), static_cast<int>(by), tp, on ? onTxt : offTxt);
            }
        }

        // ----- Select (esquerda) e Start (direita), embaixo -----
        {
            const float pw = std::min(bw * 0.56f, outH * 0.30f), ph = outH * 0.06f;
            const float py = outH * 0.86f;
            const int tp = std::max(2, outH / 220);
            struct Pill { int bit; float x; const char* label; };
            const Pill pills[2] = {{6, lcx, "SELECT"}, {7, rcx, "START"}};
            for (const Pill& p : pills) {
                const bool on = pressed(p.bit);
                const float px = p.x;
                const int x0 = static_cast<int>(px - pw / 2 - glowW - 2), x1 = static_cast<int>(px + pw / 2 + glowW + 2);
                const int y0 = static_cast<int>(py - ph / 2 - glowW - 2), y1 = static_cast<int>(py + ph / 2 + glowW + 2);
                paint(x0, y0, x1, y1, [=](float x, float y) { return sdRound(x, y, px, py, pw / 2, ph / 2, ph / 2); },
                      on ? onBtnTop : offTop, on ? onBtnBot : offBot, static_cast<int>(py - ph / 2), static_cast<int>(py + ph / 2),
                      on ? onBtnLine : offLine, static_cast<float>(borderPx), hex(0xB98CFF), on ? glowW : 0.f, 0.6f);
                text(p.label, static_cast<int>(px), static_cast<int>(py), tp, on ? onTxt : offTxt);
            }
        }

        // ----- L e R (só GBA), em cima -----
        if (gba) {
            const float pw = bw * 0.62f, ph = outH * 0.075f, py = outH * 0.13f;
            const int tp = std::max(3, outH / 150);
            struct Pill { int bit; float x; const char* label; };
            const Pill pills[2] = {{9, lcx, "L"}, {8, rcx, "R"}};
            for (const Pill& p : pills) {
                const bool on = pressed(p.bit);
                const float px = p.x;
                const int x0 = static_cast<int>(px - pw / 2 - glowW - 2), x1 = static_cast<int>(px + pw / 2 + glowW + 2);
                const int y0 = static_cast<int>(py - ph / 2 - glowW - 2), y1 = static_cast<int>(py + ph / 2 + glowW + 2);
                paint(x0, y0, x1, y1, [=](float x, float y) { return sdRound(x, y, px, py, pw / 2, ph / 2, ph * 0.45f); },
                      on ? onBtnTop : offTop, on ? onBtnBot : offBot, static_cast<int>(py - ph / 2), static_cast<int>(py + ph / 2),
                      on ? onBtnLine : offLine, static_cast<float>(borderPx), hex(0xB98CFF), on ? glowW : 0.f, 0.6f);
                text(p.label, static_cast<int>(px), static_cast<int>(py), tp, on ? onTxt : offTxt);
            }
        }
    }
};
