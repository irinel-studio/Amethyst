#pragma once
#include <array>
#include <cstdint>
#include <vector>

// Histórico do "voltar no tempo" guardado no lado nativo.
// Os estados ficam num anel de tamanho fixo e cada posição reaproveita a própria memória:
// depois dos primeiros segundos de jogo, capturar um estado não aloca nada e não passa pelo
// coletor de lixo do Java (antes eram ~0,5 MB por captura no GBA, criados na thread de vídeo).
class RewindBuffer {
public:
    static constexpr int kSlots = 24;

    // Posição livre para gravar o próximo estado (sobrescreve o mais antigo quando cheio).
    std::vector<uint8_t>& beginPush() { return slots_[head_]; }
    void commitPush() {
        head_ = (head_ + 1) % kSlots;
        if (count_ < kSlots) ++count_;
    }

    // Estado mais recente, retirado do histórico; nullptr se vazio.
    const std::vector<uint8_t>* pop() {
        if (count_ == 0) return nullptr;
        head_ = (head_ + kSlots - 1) % kSlots;
        --count_;
        return &slots_[head_];
    }

    void clear() { head_ = 0; count_ = 0; }
    int size() const { return count_; }

private:
    std::array<std::vector<uint8_t>, kSlots> slots_{};
    int head_ = 0;
    int count_ = 0;
};
