#include "gb/emulator.h"

#include <iostream>
#include <stdexcept>

namespace gb {

bool Emulator::loadRom(const std::string& path) {
    if (!cartridge_.loadFromFile(path)) {
        return false;
    }

    mmu_.connectCartridge(&cartridge_);
    mmu_.connectTimer(&timer_);
    mmu_.connectApu(&apu_);
    reset();
    return true;
}

void Emulator::reset() {
    mmu_.connectTimer(&timer_);
    mmu_.connectApu(&apu_);
    mmu_.reset();
    cpu_.reset();
    timer_.reset();
    // DMG-ABC post-boot internal divider counter value.
    // This ensures DIV reads 0xAB and the timer phase matches real hardware.
    timer_.setDivCounterRaw(0xABCC);
    ppu_.reset();
    apu_.reset();
}

void Emulator::run(uint64_t maxInstructions, bool trace) {
    // Set up per-M-cycle tick callback for cycle-accurate timing.
    cpu_.setTickCallback([this]() {
        mmu_.tick(4);
        timer_.tick(mmu_, 4);
        ppu_.tick(mmu_, 4);
        apu_.tick(4, timer_.divCounter());
    });

    for (uint64_t i = 0; i < maxInstructions && !cpu_.isStopped(); ++i) {
        if (trace) {
            std::cout << cpu_.dumpState() << '\n';
        }

        try {
            cpu_.step(mmu_);
        } catch (const std::exception& ex) {
            std::cerr << "Emulation aborted at instruction " << i << ": " << ex.what() << '\n';
            throw;
        }
    }
}

void Emulator::stepFrame() {
    cpu_.setTickCallback([this]() {
        mmu_.tick(4);
        timer_.tick(mmu_, 4);
        ppu_.tick(mmu_, 4);
        apu_.tick(4, timer_.divCounter());
    });

    const uint64_t startFrame = ppu_.frameCount();
    while (ppu_.frameCount() == startFrame && !cpu_.isStopped()) {
        cpu_.step(mmu_);
    }
}

void Emulator::setJoypadState(uint8_t directions, uint8_t buttons) {
    mmu_.setJoypadState(directions, buttons);
}

const Cartridge& Emulator::cartridge() const {
    return cartridge_;
}

const Mmu& Emulator::mmu() const {
    return mmu_;
}

const Cpu& Emulator::cpu() const {
    return cpu_;
}

const Ppu& Emulator::ppu() const {
    return ppu_;
}

bool Emulator::writeFramebufferPgm(const std::string& path) const {
    return ppu_.writeFramebufferPgm(path);
}

} // namespace gb
