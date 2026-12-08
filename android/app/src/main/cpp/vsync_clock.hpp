#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

// Relógio da tela: a thread do OpenGL chama tick() a cada atualização da tela (vsync), e a EmuThread
// espera por ele para rodar exatamente um quadro do jogo a cada 60 Hz da tela.
//
// Antes o ritmo vinha do consumo do som (AAudio). O som é consumido em blocos (ex.: 10–40 ms de uma
// vez), então os quadros saíam em rajadas e "fora de fase" com a tela: dois quadros caíam no mesmo
// vsync (um some) e no seguinte nenhum (o anterior repete). Isso dava os trancos a cada ~1 s.
// Agora o vídeo segue a tela e o som é que se ajusta (±1% no reamostrador, inaudível).
class VsyncClock {
public:
    using clock = std::chrono::steady_clock;

    // Thread do OpenGL: uma chamada por quadro desenhado na tela.
    void tick() {
        const int64_t now = nowNs();
        const int64_t last = lastTickNs_.load(std::memory_order_relaxed);
        if (last > 0) {
            const int64_t dt = now - last;
            if (dt >= 4'000'000 && dt <= 40'000'000) {
                double ema = periodNs_.load(std::memory_order_relaxed);
                ema = (ema <= 0.0) ? static_cast<double>(dt) : ema + (static_cast<double>(dt) - ema) * 0.05;
                periodNs_.store(ema, std::memory_order_relaxed);
                if (stable_.load(std::memory_order_relaxed) < 1000) stable_.fetch_add(1, std::memory_order_relaxed);
            } else {
                // Pausa longa ou soluço enorme: recomeça a medir.
                stable_.store(0, std::memory_order_relaxed);
            }
        }
        lastTickNs_.store(now, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(m_);
            ++count_;
        }
        cv_.notify_one();
    }

    // Quantos vsyncs por quadro do jogo: 1 (tela a 60 Hz), 2 (tela a 120 Hz) ou 0 (não dá para
    // travar na tela, ex.: 90 Hz, ou a tela parou de desenhar). Com 0 a EmuThread usa o relógio comum.
    int divisor() const {
        if (stable_.load(std::memory_order_relaxed) < 30) return 0;
        const int64_t last = lastTickNs_.load(std::memory_order_relaxed);
        if (nowNs() - last > 100'000'000) return 0;
        const double p = periodNs_.load(std::memory_order_relaxed);
        if (p <= 0.0) return 0;
        constexpr double kTarget = 1e9 / 60.0;
        for (int div = 1; div <= 2; ++div) {
            const double err = (p * div - kTarget) / kTarget;
            if (err > -0.02 && err < 0.02) return div; // ~58,8 a 61,2 Hz por quadro do jogo
        }
        return 0;
    }

    double periodNs() const { return periodNs_.load(std::memory_order_relaxed); }

    uint64_t count() {
        std::lock_guard<std::mutex> lk(m_);
        return count_;
    }

    // Espera até a contagem chegar a target. Devolve false se o tempo acabar (a tela travou).
    bool waitUntil(uint64_t target, clock::duration timeout) {
        std::unique_lock<std::mutex> lk(m_);
        return cv_.wait_for(lk, timeout, [&] { return count_ >= target; });
    }

    // Solta uma espera em andamento (pausa/saída).
    void wake() { cv_.notify_all(); }

    void reset() {
        stable_.store(0, std::memory_order_relaxed);
        lastTickNs_.store(0, std::memory_order_relaxed);
        periodNs_.store(0.0, std::memory_order_relaxed);
    }

private:
    static int64_t nowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now().time_since_epoch()).count();
    }

    std::mutex m_;
    std::condition_variable cv_;
    uint64_t count_ = 0;
    std::atomic<int64_t> lastTickNs_{0};
    std::atomic<double> periodNs_{0.0};
    std::atomic<int> stable_{0};
};
