#pragma once
// Gravador de vídeo interno: guarda o último quadro do jogo e o converte para YUV
// (o formato que o codificador H.264 do Android aceita), já ampliado e, se o jogador
// quiser, com os botões apertados desenhados num canto, como nas lives e speedruns.
// Só a imagem do jogo entra no vídeo: os controles da tela nunca aparecem.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

class RecordFrame {
public:
    static constexpr int kMaxW = 240;
    static constexpr int kMaxH = 160;

    // Bits de entrada (1 = apertado): 0..3 direita, esquerda, cima, baixo;
    // 4..9 A, B, Select, Start, R, L.
    std::atomic<uint32_t> inputMask{0};
    std::atomic<bool> on{false};

    void store(const uint32_t* src, int w, int h) {
        std::lock_guard<std::mutex> lk(mtx_);
        std::memcpy(frame_.data(), src, static_cast<size_t>(w) * h * sizeof(uint32_t));
        w_ = w;
        h_ = h;
    }

    void clear(int w, int h) {
        std::lock_guard<std::mutex> lk(mtx_);
        frame_.fill(0xFF000000u);
        w_ = w;
        h_ = h;
    }

    // overlay: 0 = sem botões, 1 = canto inferior esquerdo, 2 = canto inferior direito.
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
        }
        if (sw <= 0 || sh <= 0 || outW <= 0 || outH <= 0) return false;
        // Confere se os planos comportam o quadro inteiro antes de escrever.
        const size_t needY = static_cast<size_t>(yStride) * (outH - 1) + outW;
        const size_t needUV = static_cast<size_t>(uvStride) * (outH / 2 - 1) + static_cast<size_t>(uvPixStride) * (outW / 2 - 1) + 1;
        if (needY > yCap || needUV > uCap || needUV > vCap) return false;

        // Amplia sem borrar (vizinho mais próximo) e centraliza, com barras pretas se sobrar espaço.
        const int scale = std::max(1, std::min(outW / sw, outH / sh));
        const int dw = sw * scale, dh = sh * scale;
        const int ox = (outW - dw) / 2, oy = (outH - dh) / 2;
        rgb_.assign(static_cast<size_t>(outW) * outH, 0xFF000000u);
        for (int y = 0; y < dh; ++y) {
            const uint32_t* srow = src_.data() + (y / scale) * sw;
            uint32_t* drow = rgb_.data() + static_cast<size_t>(oy + y) * outW + ox;
            for (int x = 0; x < dw; ++x) drow[x] = srow[x / scale];
        }

        if (overlay != 0) drawInput(outW, outH, overlay, gba, inputMask.load(std::memory_order_relaxed));

        // RGBA (bytes R,G,B,A na memória) -> YUV 4:2:0, BT.601 faixa limitada.
        for (int y = 0; y < outH; ++y) {
            const uint32_t* row = rgb_.data() + static_cast<size_t>(y) * outW;
            uint8_t* yr = yP + static_cast<size_t>(y) * yStride;
            for (int x = 0; x < outW; ++x) {
                const uint32_t p = row[x];
                const int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
                yr[x] = static_cast<uint8_t>(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            }
        }
        for (int y = 0; y < outH / 2; ++y) {
            const uint32_t* r0 = rgb_.data() + static_cast<size_t>(y * 2) * outW;
            const uint32_t* r1 = r0 + outW;
            uint8_t* ur = uP + static_cast<size_t>(y) * uvStride;
            uint8_t* vr = vP + static_cast<size_t>(y) * uvStride;
            for (int x = 0; x < outW / 2; ++x) {
                const uint32_t a = r0[x * 2], b2 = r0[x * 2 + 1], c = r1[x * 2], d = r1[x * 2 + 1];
                const int r = ((a & 0xFF) + (b2 & 0xFF) + (c & 0xFF) + (d & 0xFF)) >> 2;
                const int g = (((a >> 8) & 0xFF) + ((b2 >> 8) & 0xFF) + ((c >> 8) & 0xFF) + ((d >> 8) & 0xFF)) >> 2;
                const int bl = (((a >> 16) & 0xFF) + ((b2 >> 16) & 0xFF) + ((c >> 16) & 0xFF) + ((d >> 16) & 0xFF)) >> 2;
                ur[x * uvPixStride] = static_cast<uint8_t>(((-38 * r - 74 * g + 112 * bl + 128) >> 8) + 128);
                vr[x * uvPixStride] = static_cast<uint8_t>(((112 * r - 94 * g - 18 * bl + 128) >> 8) + 128);
            }
        }
        return true;
    }

private:
    std::mutex mtx_;
    std::array<uint32_t, kMaxW * kMaxH> frame_{};
    int w_ = 160;
    int h_ = 144;
    std::vector<uint32_t> src_;
    std::vector<uint32_t> rgb_;
    int outW_ = 0, outH_ = 0;

    static uint32_t rgba(int r, int g, int b) {
        return 0xFF000000u | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
    }

    void blend(int x, int y, uint32_t c, int alpha) {
        if (x < 0 || y < 0 || x >= outW_ || y >= outH_) return;
        uint32_t& d = rgb_[static_cast<size_t>(y) * outW_ + x];
        const int ia = 255 - alpha;
        const int r = ((c & 0xFF) * alpha + (d & 0xFF) * ia) / 255;
        const int g = (((c >> 8) & 0xFF) * alpha + ((d >> 8) & 0xFF) * ia) / 255;
        const int b = (((c >> 16) & 0xFF) * alpha + ((d >> 16) & 0xFF) * ia) / 255;
        d = rgba(r, g, b);
    }

    // Retângulo de cantos arredondados (raio rad) com transparência.
    void roundRect(int x0, int y0, int w, int h, int rad, uint32_t c, int alpha) {
        rad = std::min(rad, std::min(w, h) / 2);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int dx = 0, dy = 0;
                if (x < rad) dx = rad - x; else if (x >= w - rad) dx = x - (w - rad - 1);
                if (y < rad) dy = rad - y; else if (y >= h - rad) dy = y - (h - rad - 1);
                if (dx > 0 && dy > 0 && dx * dx + dy * dy > rad * rad) continue;
                blend(x0 + x, y0 + y, c, alpha);
            }
        }
    }

    void circle(int cx, int cy, int r, uint32_t c, int alpha) {
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x)
                if (x * x + y * y <= r * r) blend(cx + x, cy + y, c, alpha);
    }

    void drawInput(int outW, int outH, int corner, bool gba, uint32_t m) {
        outW_ = outW;
        outH_ = outH;
        const int u = std::max(4, outH / 60);
        const int top = gba ? u * 4 : u;          // espaço para L/R no GBA
        const int pw = u * 27;
        const int ph = top + u * 13;
        const int margin = u;
        const int px = (corner == 2) ? outW - pw - margin : margin;
        const int py = outH - ph - margin;

        const uint32_t off = rgba(70, 60, 95);
        const uint32_t onDir = rgba(255, 210, 63);   // amarelo, como o turbo ativo
        const uint32_t onBtn = rgba(186, 140, 255);  // ametista clara
        auto pressed = [m](int bit) { return ((m >> bit) & 1u) != 0; };

        roundRect(px, py, pw, ph, u * 2, rgba(10, 7, 20), 140);

        if (gba) {
            roundRect(px + u, py + u, u * 7, u * 2, u, pressed(9) ? onBtn : off, 230);  // L
            roundRect(px + pw - u * 8, py + u, u * 7, u * 2, u, pressed(8) ? onBtn : off, 230); // R
        }

        // D-pad em cruz
        const int cx = px + u * 6, cy = py + top + u * 5;
        const int a = u * 3;
        roundRect(cx - a / 2, cy - a / 2, a, a, 0, off, 230);
        roundRect(cx - a / 2, cy - a / 2 - a, a, a, u / 2, pressed(2) ? onDir : off, 230); // cima
        roundRect(cx - a / 2, cy + a / 2, a, a, u / 2, pressed(3) ? onDir : off, 230);     // baixo
        roundRect(cx - a / 2 - a, cy - a / 2, a, a, u / 2, pressed(1) ? onDir : off, 230); // esquerda
        roundRect(cx + a / 2, cy - a / 2, a, a, u / 2, pressed(0) ? onDir : off, 230);     // direita

        // B (mais baixo) e A (mais alto), como no aparelho
        circle(px + u * 18, py + top + u * 7, u * 2 + u / 3, pressed(5) ? onBtn : off, 235);
        circle(px + u * 23, py + top + u * 4 + u / 2, u * 2 + u / 3, pressed(4) ? onBtn : off, 235);

        // Select e Start
        roundRect(px + u * 9, py + top + u * 11, u * 4, u + u / 2, u, pressed(6) ? onBtn : off, 230);
        roundRect(px + u * 14 + u / 2, py + top + u * 11, u * 4, u + u / 2, u, pressed(7) ? onBtn : off, 230);
    }
};
