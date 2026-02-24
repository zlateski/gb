#pragma once

#include <cstdint>
#include <string>

#include "gb/apu.h"
#include "gb/cartridge.h"
#include "gb/cpu.h"
#include "gb/mmu.h"
#include "gb/ppu.h"
#include "gb/timer.h"

namespace gb {

class Emulator {
public:
    bool loadRom(const std::string& path);
    void reset();
    void run(uint64_t maxInstructions, bool trace);

    /// Run until the next VBlank (one frame). Call once per ~16.7ms for real-time.
    void stepFrame();

    /// Set joypad input (active-high bitmasks).
    void setJoypadState(uint8_t directions, uint8_t buttons);

    Mmu& mmu() { return mmu_; }

    [[nodiscard]] const Cartridge& cartridge() const;
    [[nodiscard]] const Mmu& mmu() const;
    [[nodiscard]] const Cpu& cpu() const;
    [[nodiscard]] const Ppu& ppu() const;
    [[nodiscard]] Apu& apu() { return apu_; }
    [[nodiscard]] const Apu& apu() const { return apu_; }

    bool writeFramebufferPgm(const std::string& path) const;

private:
    Apu apu_;
    Cartridge cartridge_;
    Mmu mmu_;
    Cpu cpu_;
    Timer timer_;
    Ppu ppu_;
};

} // namespace gb
