#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace gb {

class Apu;
class Cartridge;
class Timer;

class Mmu {
public:
    static constexpr uint16_t kRegIf = 0xFF0F;
    static constexpr uint16_t kRegDiv = 0xFF04;
    static constexpr uint16_t kRegTima = 0xFF05;
    static constexpr uint16_t kRegTma = 0xFF06;
    static constexpr uint16_t kRegTac = 0xFF07;
    static constexpr uint16_t kRegDma = 0xFF46;
    static constexpr uint16_t kRegLcdc = 0xFF40;
    static constexpr uint16_t kRegStat = 0xFF41;
    static constexpr uint16_t kRegScy = 0xFF42;
    static constexpr uint16_t kRegScx = 0xFF43;
    static constexpr uint16_t kRegLy = 0xFF44;
    static constexpr uint16_t kRegLyc = 0xFF45;
    static constexpr uint16_t kRegBgp = 0xFF47;
    static constexpr uint16_t kRegIe = 0xFFFF;

    static constexpr uint8_t kInterruptVBlank = 0;
    static constexpr uint8_t kInterruptLcdStat = 1;
    static constexpr uint8_t kInterruptTimer = 2;
    static constexpr uint8_t kInterruptSerial = 3;
    static constexpr uint8_t kInterruptJoypad = 4;

    void connectCartridge(Cartridge* cart);
    void connectTimer(Timer* timer);
    void connectApu(Apu* apu);
    void reset();

    [[nodiscard]] uint8_t read8(uint16_t addr) const;
    [[nodiscard]] uint16_t read16(uint16_t addr) const;

    void write8(uint16_t addr, uint8_t value);
    void write16(uint16_t addr, uint16_t value);

    [[nodiscard]] uint8_t read8Cpu(uint16_t addr) const;
    [[nodiscard]] uint8_t read8CpuAtOffset(uint16_t addr, int cyclesAhead) const;
    [[nodiscard]] uint16_t read16Cpu(uint16_t addr) const;
    void write8Cpu(uint16_t addr, uint8_t value);
    bool write8CpuAtOffset(uint16_t addr, uint8_t value, int cyclesAhead);
    void write16Cpu(uint16_t addr, uint16_t value);
    void writeDmaFromCpu(uint8_t value, int writeCycleOffset);
    void maybeTriggerOamBug(uint16_t addr);

    void tick(int cycles);
    [[nodiscard]] bool dmaActive() const;

    [[nodiscard]] uint8_t readRaw(uint16_t addr) const;
    void writeRaw(uint16_t addr, uint8_t value);

    void requestInterrupt(uint8_t interruptBit);
    [[nodiscard]] uint8_t interruptEnable() const;
    [[nodiscard]] uint8_t interruptFlags() const;
    void setInterruptFlags(uint8_t flags);
    [[nodiscard]] uint8_t pendingInterrupts() const;

    [[nodiscard]] const std::string& serialOutput() const;
    void clearSerialOutput();

    /// Set joypad button state. Each parameter is a bitmask of pressed buttons
    /// (active-high: 1 = pressed). Bits: 0=Right/A, 1=Left/B, 2=Up/Select, 3=Down/Start.
    void setJoypadState(uint8_t directions, uint8_t buttons);

private:
    [[nodiscard]] uint8_t& at(uint16_t addr);
    [[nodiscard]] const uint8_t& at(uint16_t addr) const;

    Apu* apu_ = nullptr;
    Cartridge* cartridge_ = nullptr;
    Timer* timer_ = nullptr;
    std::array<uint8_t, 0x10000> mem_{};
    std::string serialOutput_;
    uint8_t joypadDirections_ = 0; // active-high: bit0=Right,1=Left,2=Up,3=Down
    uint8_t joypadButtons_ = 0;    // active-high: bit0=A,1=B,2=Select,3=Start

    bool dmaActive_ = false;
    uint16_t dmaSourceBase_ = 0;
    uint8_t dmaIndex_ = 0;
    int dmaCycleAccumulator_ = 0;
    bool dmaWriteScheduled_ = false;
    uint8_t dmaScheduledValue_ = 0;
    int dmaWriteDelayCycles_ = 0;
    bool dmaPending_ = false;
    uint16_t dmaPendingSourceBase_ = 0;
    int dmaStartDelayCycles_ = 0;
};

} // namespace gb
