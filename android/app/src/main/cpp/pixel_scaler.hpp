#pragma once
// Filtros de imagem compartilhados pela tela (gl_renderer) e pelo gravador de vídeo (record_frame),
// para o vídeo sair com o mesmo filtro que o jogador vê.
//
// Modos (AppSettings.lin):
//   0 = Pixelado (vizinho mais próximo)
//   1 = Suave    (bilinear)
//   2 = Nítido   (bilinear só na borda entre pixels: sem borrar, sem pixels tortos)
//   3 = Scale2x  (EPX: arredonda diagonais, sem misturar cores)
//   4 = xBR 2x   (família HQ: detecta bordas e suaviza com mistura de cores)
//   5 = xBR 4x
// Os modos 3..5 ampliam a imagem na CPU (na resolução original do console, que é pequena)
// e depois a ampliação final até a tela usa o modo Nítido.
//
// Pixels em RGBA8 na memória (uint32 little-endian: 0xAABBGGRR).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <vector>

namespace pxs {

enum Mode : int { kNearest = 0, kLinear = 1, kSharp = 2, kScale2x = 3, kXbr2x = 4, kXbr4x = 5 };

inline int clampMode(int m) { return (m < 0 || m > kXbr4x) ? kNearest : m; }

// Fator de ampliação feito na CPU (1 = nenhum).
inline int prescaleFactor(int mode) {
    switch (clampMode(mode)) {
        case kScale2x: case kXbr2x: return 2;
        case kXbr4x: return 4;
        default: return 1;
    }
}

// Como a imagem (já pré-ampliada) é levada até o tamanho final: 0 = vizinho, 1 = bilinear, 2 = nítido.
inline int sampleKind(int mode) {
    switch (clampMode(mode)) {
        case kNearest: return 0;
        case kLinear: return 1;
        default: return 2;
    }
}

class Scaler {
public:
    // Amplia src (w x h) pelo fator do modo. Retorna o ponteiro da imagem ampliada (ou src se o fator é 1).
    const uint32_t* run(const uint32_t* src, int w, int h, int mode, int& outW, int& outH) {
        const int f = prescaleFactor(mode);
        outW = w * f;
        outH = h * f;
        if (f == 1 || w <= 0 || h <= 0) return src;
        out_.resize(static_cast<size_t>(outW) * outH);
        pad(src, w, h);
        if (mode == kScale2x) scale2x(w, h);
        else { prepareTables(); yuv(w, h); xbr(w, h, f); }
        return out_.data();
    }

private:
    static constexpr int P = 2;  // borda replicada em volta da imagem
    std::vector<uint32_t> pad_;
    std::vector<int32_t> yuv_;
    std::vector<uint32_t> out_;
    int pw_ = 0;

    void pad(const uint32_t* src, int w, int h) {
        pw_ = w + 2 * P;
        const int ph = h + 2 * P;
        pad_.resize(static_cast<size_t>(pw_) * ph);
        for (int y = 0; y < ph; ++y) {
            const int sy = std::min(std::max(y - P, 0), h - 1);
            const uint32_t* s = src + static_cast<size_t>(sy) * w;
            uint32_t* d = pad_.data() + static_cast<size_t>(y) * pw_;
            for (int x = 0; x < pw_; ++x) d[x] = s[std::min(std::max(x - P, 0), w - 1)] | 0xFF000000u;
        }
    }

    // ---------- Scale2x (EPX) ----------
    // Algoritmo Scale2x de Andrea Mazzoleni (derivado do EPX). Implementação própria.
    void scale2x(int w, int h) {
        const int ow = w * 2;
        for (int y = 0; y < h; ++y) {
            const uint32_t* r = pad_.data() + static_cast<size_t>(y + P) * pw_ + P;
            uint32_t* d0 = out_.data() + static_cast<size_t>(y * 2) * ow;
            uint32_t* d1 = d0 + ow;
            for (int x = 0; x < w; ++x) {
                const uint32_t E = r[x], B = r[x - pw_], D = r[x - 1], F = r[x + 1], H = r[x + pw_];
                if (B != H && D != F) {
                    d0[x * 2]     = (D == B) ? D : E;
                    d0[x * 2 + 1] = (B == F) ? F : E;
                    d1[x * 2]     = (D == H) ? D : E;
                    d1[x * 2 + 1] = (H == F) ? F : E;
                } else {
                    d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                }
            }
        }
    }

    // ---------- xBR (detecção de bordas por diferença YUV) ----------
    // Algoritmo xBR de Hyllian; limiares de cor YUV (48/7/6) do hqx de Maxim Stepin. Implementação própria.
    // Y, U e V empacotados num int32 (Y em 8 bits altos, U e V em 9 bits com sinal deslocado).
    void yuv(int w, int h) {
        const size_t n = static_cast<size_t>(pw_) * (h + 2 * P);
        yuv_.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const uint32_t c = pad_[i];
            const int r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
            const int Y = (77 * r + 150 * g + 29 * b) >> 8;
            const int U = ((-43 * r - 85 * g + 128 * b) >> 8) + 128;
            const int V = ((128 * r - 107 * g - 21 * b) >> 8) + 128;
            yuv_[i] = (Y << 18) | (U << 9) | V;
        }
        (void)w;
    }

    static inline int dist(int32_t a, int32_t b) {
        const int dy = std::abs((a >> 18) - (b >> 18));
        const int du = std::abs(((a >> 9) & 0x1FF) - ((b >> 9) & 0x1FF));
        const int dv = std::abs((a & 0x1FF) - (b & 0x1FF));
        return 48 * dy + 7 * du + 6 * dv;
    }
    static inline bool similar(int32_t a, int32_t b) {
        return std::abs((a >> 18) - (b >> 18)) <= 48 &&
               std::abs(((a >> 9) & 0x1FF) - ((b >> 9) & 0x1FF)) <= 7 &&
               std::abs((a & 0x1FF) - (b & 0x1FF)) <= 6;
    }

    // Mistura: dst recebe (a/4) do novo pixel.
    static inline uint32_t mix(uint32_t dst, uint32_t px, int quarters) {
        if (quarters >= 4) return px;
        const uint32_t ia = 4u - quarters, a = static_cast<uint32_t>(quarters);
        const uint32_t rb = ((dst & 0x00FF00FFu) * ia + (px & 0x00FF00FFu) * a) >> 2;
        const uint32_t g = ((dst & 0x0000FF00u) * ia + (px & 0x0000FF00u) * a) >> 2;
        return (rb & 0x00FF00FFu) | (g & 0x0000FF00u) | 0xFF000000u;
    }

    // Um canto do pixel E. (rx,ry) gira o padrão: o canto tratado é o de baixo-direita girado.
    // Vizinhança (no referencial do canto de baixo-direita):
    //        A1 B1 C1
    //     A0 PA PB PC C4
    //     D0 PD PE PF F4
    //     G0 PG PH PI I4
    //        G5 H5 I5
    // Vizinhos usados, na ordem da tabela de deslocamentos girados.
    enum Nb { nE, nH, nF, nI, nG, nC, nD, nB, nH5, nF4, nI4, nI5, kNb };
    ptrdiff_t offs_[4][kNb];
    int cellIdx_[2][4][16];  // [F==4][giro][subcélula do canto baixo-direita] -> subcélula real

    void prepareTables() {
        static const int kD[kNb][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {-1, 1}, {1, -1}, {-1, 0}, {0, -1},
                                       {0, 2}, {2, 0}, {2, 1}, {1, 2}};
        for (int rot = 0; rot < 4; ++rot) {
            for (int n = 0; n < kNb; ++n) {
                int x = kD[n][0], y = kD[n][1];
                for (int i = 0; i < rot; ++i) { const int t = x; x = -y; y = t; }
                offs_[rot][n] = static_cast<ptrdiff_t>(y) * pw_ + x;
            }
            for (int fi = 0; fi < 2; ++fi) {
                const int F = fi ? 4 : 2;
                for (int sy = 0; sy < F; ++sy)
                    for (int sx = 0; sx < F; ++sx) {
                        int x = 2 * sx - (F - 1), y = 2 * sy - (F - 1);
                        for (int k = 0; k < rot; ++k) { const int t = x; x = -y; y = t; }
                        cellIdx_[fi][rot][sy * F + sx] = ((y + (F - 1)) / 2) * F + (x + (F - 1)) / 2;
                    }
            }
        }
    }

    // Um canto do pixel E. rot gira o padrão: 0 = baixo-direita, 1 = baixo-esquerda,
    // 2 = cima-esquerda, 3 = cima-direita (giro de 90°).
    // Vizinhança (no referencial do canto de baixo-direita):
    //        A1 B1 C1
    //     A0 PA PB PC C4
    //     D0 PD PE PF F4
    //     G0 PG PH PI I4
    //        G5 H5 I5
    template <int F>
    void corner(size_t idx, int rot, uint32_t* cell) const {
        const ptrdiff_t* o = offs_[rot];
        const uint32_t* cp = pad_.data() + idx;
        const int32_t* yp = yuv_.data() + idx;
        auto C = [&](Nb n) { return cp[o[n]]; };
        auto Yv = [&](Nb n) { return yp[o[n]]; };
        const int* ci = cellIdx_[F == 4 ? 1 : 0][rot];
        auto at = [&](int sx, int sy) -> uint32_t& { return cell[ci[sy * F + sx]]; };

        const uint32_t PE = C(nE), PH = C(nH), PF = C(nF);
        if (PE == PH || PE == PF) return;

        const int32_t e = Yv(nE), i = Yv(nI), h = Yv(nH), f = Yv(nF);
        const int32_t g = Yv(nG), c = Yv(nC), d = Yv(nD), b = Yv(nB);
        const int32_t h5 = Yv(nH5), f4 = Yv(nF4), i4 = Yv(nI4), i5 = Yv(nI5);

        const int we = dist(e, c) + dist(e, g) + dist(i, h5) + dist(i, f4) + 4 * dist(h, f);
        const int wi = dist(h, d) + dist(h, i5) + dist(f, i4) + dist(f, b) + 4 * dist(e, i);

        const bool pickF = dist(e, f) <= dist(e, h);
        const uint32_t px = pickF ? PF : PH;

        const bool edge = (we < wi) &&
                          ((!similar(f, b) && !similar(h, d)) ||
                           (similar(e, i) && !similar(f, i4) && !similar(h, i5)) ||
                           similar(e, g) || similar(e, c));
        if (!edge) {
            if (we <= wi) {
                uint32_t& s = at(F - 1, F - 1);
                s = mix(s, px, 2);
            }
            return;
        }

        const int ke = dist(f, g), ki = dist(h, c);
        const uint32_t PC = C(nC), PG = C(nG);
        const bool ex2 = (PE != PC) && (C(nB) != PC);
        const bool ex3 = (PE != PG) && (C(nD) != PG);
        const bool left = ((ke << 1) <= ki) && ex3;  // borda rasa: se estende para a esquerda
        const bool up = (ke >= (ki << 1)) && ex2;    // borda íngreme: se estende para cima

        if (F == 2) {
            uint32_t& n3 = at(1, 1);
            uint32_t& n2 = at(0, 1);
            uint32_t& n1 = at(1, 0);
            if (left && up) { n3 = mix(n3, px, 3); n2 = mix(n2, px, 1); n1 = n2; }
            else if (left) { n3 = mix(n3, px, 3); n2 = mix(n2, px, 1); }
            else if (up) { n3 = mix(n3, px, 3); n1 = mix(n1, px, 1); }
            else { n3 = mix(n3, px, 2); }
        } else {
            uint32_t& n15 = at(3, 3);
            uint32_t& n14 = at(2, 3);
            uint32_t& n13 = at(1, 3);
            uint32_t& n12 = at(0, 3);
            uint32_t& n11 = at(3, 2);
            uint32_t& n10 = at(2, 2);
            uint32_t& n7 = at(3, 1);
            uint32_t& n3 = at(3, 0);
            if (left && up) {
                n13 = mix(n13, px, 3);
                n12 = mix(n12, px, 1);
                n15 = n14 = n11 = px;
                n10 = n3 = n12;
                n7 = n13;
            } else if (left) {
                n11 = mix(n11, px, 3);
                n13 = mix(n13, px, 3);
                n10 = mix(n10, px, 1);
                n12 = mix(n12, px, 1);
                n14 = n15 = px;
            } else if (up) {
                n14 = mix(n14, px, 3);
                n7 = mix(n7, px, 3);
                n10 = mix(n10, px, 1);
                n3 = mix(n3, px, 1);
                n11 = n15 = px;
            } else {
                n11 = mix(n11, px, 2);
                n14 = mix(n14, px, 2);
                n15 = px;
            }
        }
    }

    void xbr(int w, int h, int f) {
        const int ow = w * f;
        uint32_t cell[16];
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t idx = static_cast<size_t>(y + P) * pw_ + (x + P);
                const uint32_t E = pad_[idx];
                for (int k = 0; k < f * f; ++k) cell[k] = E;
                if (f == 2) {
                    for (int r = 0; r < 4; ++r) corner<2>(idx, r, cell);
                } else {
                    for (int r = 0; r < 4; ++r) corner<4>(idx, r, cell);
                }
                uint32_t* d = out_.data() + static_cast<size_t>(y * f) * ow + x * f;
                for (int sy = 0; sy < f; ++sy)
                    for (int sx = 0; sx < f; ++sx) d[static_cast<size_t>(sy) * ow + sx] = cell[sy * f + sx];
            }
        }
    }
};

// Leva uma imagem (iw x ih) ao tamanho (dw x dh) com o tipo de amostragem do modo,
// e multiplica pelas linhas do efeito LCD (scanlines/grade) medidas em pixels do console (sw x sh).
// fxK: intensidade da grade (x) e das scanlines (y), igual ao shader da tela.
class Resampler {
public:
    void run(const uint32_t* img, int iw, int ih, int dw, int dh, int kind,
             int sw, int sh, float kx, float ky, uint32_t* dst) {
        axis(iw, dw, kind, sw, kx, x0_, x1_, wx_, mx_);
        axis(ih, dh, kind, sh, ky, y0_, y1_, wy_, my_);
        const bool fx = kx > 0.f || ky > 0.f;
        for (int y = 0; y < dh; ++y) {
            const uint32_t* r0 = img + static_cast<size_t>(y0_[y]) * iw;
            const uint32_t* r1 = img + static_cast<size_t>(y1_[y]) * iw;
            const uint32_t wy = wy_[y], iwy = 256 - wy;
            uint32_t* d = dst + static_cast<size_t>(y) * dw;
            for (int x = 0; x < dw; ++x) {
                const int a = x0_[x], b = x1_[x];
                const uint32_t wx = wx_[x], iwx = 256 - wx;
                uint32_t c;
                if (wx == 0 && wy == 0) {
                    c = r0[a];
                } else {
                    const uint32_t p00 = r0[a], p01 = r0[b], p10 = r1[a], p11 = r1[b];
                    const uint32_t rbT = (((p00 & 0x00FF00FFu) * iwx + (p01 & 0x00FF00FFu) * wx) >> 8) & 0x00FF00FFu;
                    const uint32_t gT = (((p00 & 0x0000FF00u) * iwx + (p01 & 0x0000FF00u) * wx) >> 8) & 0x0000FF00u;
                    const uint32_t rbB = (((p10 & 0x00FF00FFu) * iwx + (p11 & 0x00FF00FFu) * wx) >> 8) & 0x00FF00FFu;
                    const uint32_t gB = (((p10 & 0x0000FF00u) * iwx + (p11 & 0x0000FF00u) * wx) >> 8) & 0x0000FF00u;
                    const uint32_t rb = ((rbT * iwy + rbB * wy) >> 8) & 0x00FF00FFu;
                    const uint32_t g = ((gT * iwy + gB * wy) >> 8) & 0x0000FF00u;
                    c = rb | g;
                }
                if (fx) {
                    const uint32_t m = (static_cast<uint32_t>(mx_[x]) * my_[y]) >> 8;  // 0..256
                    const uint32_t rb = (((c & 0x00FF00FFu) * m) >> 8) & 0x00FF00FFu;
                    const uint32_t g = (((c & 0x0000FF00u) * m) >> 8) & 0x0000FF00u;
                    c = rb | g;
                }
                d[x] = c | 0xFF000000u;
            }
        }
    }

private:
    std::vector<int> x0_, x1_, y0_, y1_;
    std::vector<uint16_t> wx_, wy_, mx_, my_;

    static void axis(int in, int out, int kind, int src, float k, std::vector<int>& i0, std::vector<int>& i1,
                     std::vector<uint16_t>& w, std::vector<uint16_t>& m) {
        i0.resize(out); i1.resize(out); w.resize(out); m.resize(out);
        const double ratio = static_cast<double>(in) / out;
        const double sc = std::max(1.0, std::floor(static_cast<double>(out) / in));
        const double rr = 0.5 - 0.5 / sc;
        for (int o = 0; o < out; ++o) {
            const double t = (o + 0.5) * ratio;  // posição em texels (centro do pixel de saída)
            double u;
            if (kind == 0) {
                const int n = std::min(in - 1, static_cast<int>(t));
                i0[o] = i1[o] = n; w[o] = 0;
            } else {
                if (kind == 1) {
                    u = t - 0.5;
                } else {
                    const double fl = std::floor(t);
                    const double cd = (t - fl) - 0.5;
                    const double f = (cd - std::min(std::max(cd, -rr), rr)) * sc + 0.5;
                    u = fl + f - 0.5;
                }
                const double fu = std::floor(u);
                const int a = static_cast<int>(fu);
                int wt = static_cast<int>(std::lround((u - fu) * 256.0));
                int a0 = std::min(std::max(a, 0), in - 1);
                int a1 = std::min(std::max(a + 1, 0), in - 1);
                if (wt >= 256) { a0 = a1; wt = 0; }
                i0[o] = a0; i1[o] = a1; w[o] = static_cast<uint16_t>(wt);
            }
            // Efeito LCD: mesma conta do shader (1 - k * f^3), em pixels do console.
            const double p = (o + 0.5) * src / out;
            const double fr = std::fabs((p - std::floor(p)) - 0.5) * 2.0;
            const double mv = 1.0 - k * fr * fr * fr;
            m[o] = static_cast<uint16_t>(std::lround(std::min(1.0, std::max(0.0, mv)) * 256.0));
        }
    }
};

// Ghosting + brilho/contraste/saturação, iguais ao shader da tela, direto na imagem do console.
inline void adjustColors(uint32_t* px, const uint32_t* prev, int n, float ghost,
                         float bright, float contrast, float sat) {
    const bool g = ghost > 0.01f && prev;
    const bool adj = bright != 1.0f || contrast != 1.0f || sat != 1.0f;
    if (!g && !adj) return;
    for (int i = 0; i < n; ++i) {
        float r = (px[i] & 0xFF) / 255.f, gg = ((px[i] >> 8) & 0xFF) / 255.f, b = ((px[i] >> 16) & 0xFF) / 255.f;
        if (g) {
            const uint32_t q = prev[i];
            r += ((q & 0xFF) / 255.f - r) * ghost;
            gg += (((q >> 8) & 0xFF) / 255.f - gg) * ghost;
            b += (((q >> 16) & 0xFF) / 255.f - b) * ghost;
        }
        if (adj) {
            r = ((r - 0.5f) * contrast + 0.5f) * bright;
            gg = ((gg - 0.5f) * contrast + 0.5f) * bright;
            b = ((b - 0.5f) * contrast + 0.5f) * bright;
            const float l = 0.299f * r + 0.587f * gg + 0.114f * b;
            r = l + (r - l) * sat;
            gg = l + (gg - l) * sat;
            b = l + (b - l) * sat;
        }
        auto q8 = [](float v) { return static_cast<uint32_t>(std::lround(std::min(1.f, std::max(0.f, v)) * 255.f)); };
        px[i] = 0xFF000000u | (q8(b) << 16) | (q8(gg) << 8) | q8(r);
    }
}

}  // namespace pxs
