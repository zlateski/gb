#pragma once

#include <cstdint>

namespace gb {

class Mmu;

class Timer {
public:
    void reset();
    void tick(Mmu& mmu, int cycles);
    void setDivCounterRaw(uint16_t value);
    void onWriteDiv(Mmu& mmu);
    void onWriteTima(Mmu& mmu, uint8_t value);
    void onWriteTma(Mmu& mmu, uint8_t value);
    void onWriteTac(Mmu& mmu, uint8_t value);
    [[nodiscard]] uint16_t divCounter() const { return divCounter_; }

private:
    [[nodiscard]] static uint8_t timerBitForTac(uint8_t tac);
    [[nodiscard]] static bool timerInput(uint16_t divCounter, uint8_t tac);
    void setDivCounter(Mmu& mmu, uint16_t value);
    void incrementTima(Mmu& mmu);
    void tickOne(Mmu& mmu);

    uint16_t divCounter_ = 0;
    bool reloadPending_ = false;
    int reloadDelayCycles_ = 0;
};

} // namespace gb
