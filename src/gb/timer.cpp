#include "gb/timer.h"

#include "gb/mmu.h"

namespace gb {

void Timer::reset() {
    divCounter_ = 0;
    reloadPending_ = false;
    reloadDelayCycles_ = 0;
}

void Timer::setDivCounterRaw(uint16_t value) {
    divCounter_ = value;
}

void Timer::tick(Mmu& mmu, int cycles) {
    for (int i = 0; i < cycles; ++i) {
        tickOne(mmu);
    }
}

void Timer::onWriteDiv(Mmu& mmu) {
    setDivCounter(mmu, 0);
}

void Timer::onWriteTima(Mmu& mmu, uint8_t value) {
    mmu.writeRaw(Mmu::kRegTima, value);

    // Writing TIMA during pending reload cancels that reload.
    if (reloadPending_) {
        reloadPending_ = false;
        reloadDelayCycles_ = 0;
    }
}

void Timer::onWriteTma(Mmu& mmu, uint8_t value) {
    mmu.writeRaw(Mmu::kRegTma, value);
}

void Timer::onWriteTac(Mmu& mmu, uint8_t value) {
    const uint8_t sanitized = static_cast<uint8_t>(value & 0x07);
    const bool oldInput = timerInput(divCounter_, mmu.readRaw(Mmu::kRegTac));
    mmu.writeRaw(Mmu::kRegTac, sanitized);
    const bool newInput = timerInput(divCounter_, mmu.readRaw(Mmu::kRegTac));

    // TIMA increments on falling edge of the timer input signal.
    if (oldInput && !newInput) {
        incrementTima(mmu);
    }
}

uint8_t Timer::timerBitForTac(uint8_t tac) {
    switch (tac & 0x03) {
    case 0x00:
        return 9;
    case 0x01:
        return 3;
    case 0x02:
        return 5;
    case 0x03:
        return 7;
    default:
        return 9;
    }
}

bool Timer::timerInput(uint16_t divCounter, uint8_t tac) {
    if ((tac & 0x04) == 0) {
        return false;
    }

    const uint8_t bit = timerBitForTac(tac);
    return ((divCounter >> bit) & 0x01u) != 0;
}

void Timer::setDivCounter(Mmu& mmu, uint16_t value) {
    const bool oldInput = timerInput(divCounter_, mmu.readRaw(Mmu::kRegTac));

    divCounter_ = value;
    mmu.writeRaw(Mmu::kRegDiv, static_cast<uint8_t>(divCounter_ >> 8));

    const bool newInput = timerInput(divCounter_, mmu.readRaw(Mmu::kRegTac));
    if (oldInput && !newInput) {
        incrementTima(mmu);
    }
}

void Timer::incrementTima(Mmu& mmu) {
    const uint8_t tima = mmu.readRaw(Mmu::kRegTima);
    if (tima == 0xFF) {
        mmu.writeRaw(Mmu::kRegTima, 0x00);
        reloadPending_ = true;
        reloadDelayCycles_ = 4;
        return;
    }

    mmu.writeRaw(Mmu::kRegTima, static_cast<uint8_t>(tima + 1));
}

void Timer::tickOne(Mmu& mmu) {
    const uint8_t tac = mmu.readRaw(Mmu::kRegTac);
    const bool oldInput = timerInput(divCounter_, tac);

    divCounter_ = static_cast<uint16_t>(divCounter_ + 1);
    mmu.writeRaw(Mmu::kRegDiv, static_cast<uint8_t>(divCounter_ >> 8));

    const bool newInput = timerInput(divCounter_, tac);
    if (oldInput && !newInput) {
        incrementTima(mmu);
    }

    if (reloadPending_) {
        --reloadDelayCycles_;
        if (reloadDelayCycles_ <= 0) {
            reloadPending_ = false;
            mmu.writeRaw(Mmu::kRegTima, mmu.readRaw(Mmu::kRegTma));
            mmu.requestInterrupt(Mmu::kInterruptTimer);
        }
    }
}

} // namespace gb
