#include "gb/mmu.h"

#include <cstring>

#include "gb/apu.h"
#include "gb/cartridge.h"
#include "gb/timer.h"

namespace gb {
namespace {

bool lcdEnabled(const Mmu& mmu) {
    return (mmu.readRaw(Mmu::kRegLcdc) & 0x80) != 0;
}

uint8_t ppuMode(const Mmu& mmu) {
    return static_cast<uint8_t>(mmu.readRaw(Mmu::kRegStat) & 0x03);
}

bool cpuCanAccessVram(const Mmu& mmu) {
    if (!lcdEnabled(mmu)) {
        return true;
    }
    return ppuMode(mmu) != 3;
}

bool cpuCanAccessOam(const Mmu& mmu) {
    if (!lcdEnabled(mmu)) {
        return true;
    }
    const uint8_t mode = ppuMode(mmu);
    return mode != 2 && mode != 3;
}

bool isMode2(const Mmu& mmu) {
    return ppuMode(mmu) == 2;
}

// Determine which bus region an address belongs to for DMA conflict detection.
// On DMG, during OAM DMA the CPU can only access memory on a non-conflicting bus.
// Bus regions:  0 = external (ROM $0000-$7FFF, SRAM $A000-$BFFF)
//               1 = VRAM ($8000-$9FFF)
//               2 = WRAM ($C000-$FDFF, including echo)
//               3 = other (IO, HRAM, OAM — handled specially)
int dmaBusRegion(uint16_t addr) {
    if (addr <= 0x7FFF) return 0;      // ROM (external bus)
    if (addr <= 0x9FFF) return 1;      // VRAM
    if (addr <= 0xBFFF) return 0;      // SRAM (external bus)
    if (addr <= 0xFDFF) return 2;      // WRAM + echo
    return 3;                           // OAM, unusable, IO, HRAM
}

// During OAM DMA, check whether a CPU read/write to addr is blocked.
// OAM ($FE00-$FE9F) is always blocked (DMA writes there).
// Other addresses are blocked only if they share a bus with the DMA source.
// HRAM ($FF80-$FFFE) and IO ($FF00-$FF7F) are never blocked.
bool isDmaBusConflict(uint16_t dmaSourceBase, uint16_t addr) {
    if (addr >= 0xFF00) return false;                   // IO + HRAM always accessible
    if (addr >= 0xFE00 && addr <= 0xFE9F) return true;  // OAM always blocked
    if (addr >= 0xFEA0 && addr <= 0xFEFF) return true;  // unusable area blocked
    return dmaBusRegion(dmaSourceBase) == dmaBusRegion(addr);
}

bool isUsedIoRegister(uint16_t addr) {
    if (addr == 0xFF00) return true; // P1
    if (addr == 0xFF01 || addr == 0xFF02) return true; // Serial
    if (addr >= 0xFF04 && addr <= 0xFF07) return true; // Timer
    if (addr == 0xFF0F) return true; // IF
    if (addr >= 0xFF10 && addr <= 0xFF26) return true; // Sound
    if (addr >= 0xFF30 && addr <= 0xFF3F) return true; // Wave
    if (addr >= 0xFF40 && addr <= 0xFF4B) return true; // LCD
    if (addr == 0xFF50) return true; // BOOT
    return false;
}

} // namespace

void Mmu::connectCartridge(Cartridge* cart) {
    cartridge_ = cart;
}

void Mmu::connectTimer(Timer* timer) {
    timer_ = timer;
}

void Mmu::connectApu(Apu* apu) {
    apu_ = apu;
}

void Mmu::reset() {
    std::memset(mem_.data(), 0, mem_.size());
    serialOutput_.clear();
    dmaActive_ = false;
    dmaSourceBase_ = 0;
    dmaIndex_ = 0;
    dmaCycleAccumulator_ = 0;
    dmaWriteScheduled_ = false;
    dmaScheduledValue_ = 0;
    dmaWriteDelayCycles_ = 0;
    dmaPending_ = false;
    dmaPendingSourceBase_ = 0;
    dmaStartDelayCycles_ = 0;

    // Fill IO register range with 0xFF so unused registers read correctly.
    // On DMG, unused IO registers return 0xFF on read.
    std::memset(mem_.data() + 0xFF00, 0xFF, 0x80);

    // DMG post-BIOS defaults for key IO registers.
    mem_[0xFF00] = 0xCF; // P1 (joypad): no buttons pressed
    mem_[0xFF01] = 0x00; // SB (serial data)
    mem_[0xFF02] = 0x7E; // SC (serial control)
    mem_[0xFF04] = 0xAB; // DIV
    mem_[0xFF05] = 0x00; // TIMA
    mem_[0xFF06] = 0x00; // TMA
    mem_[0xFF07] = 0xF8; // TAC (upper bits unused read as 1)
    mem_[kRegIf] = 0xE1; // IF
    mem_[0xFF10] = 0x80;
    mem_[0xFF11] = 0xBF;
    mem_[0xFF12] = 0xF3;
    mem_[0xFF13] = 0xFF;
    mem_[0xFF14] = 0xBF;
    mem_[0xFF15] = 0xFF;
    mem_[0xFF16] = 0x3F;
    mem_[0xFF17] = 0x00;
    mem_[0xFF18] = 0xFF;
    mem_[0xFF19] = 0xBF;
    mem_[0xFF1A] = 0x7F;
    mem_[0xFF1B] = 0xFF;
    mem_[0xFF1C] = 0x9F;
    mem_[0xFF1D] = 0xFF;
    mem_[0xFF1E] = 0xBF;
    mem_[0xFF1F] = 0xFF;
    mem_[0xFF20] = 0xFF;
    mem_[0xFF21] = 0x00;
    mem_[0xFF22] = 0x00;
    mem_[0xFF23] = 0xBF;
    mem_[0xFF24] = 0x77;
    mem_[0xFF25] = 0xF3;
    mem_[0xFF26] = 0xF1;
    // 0xFF27-0xFF2F: unused, keep 0xFF
    // 0xFF30-0xFF3F: wave pattern RAM
    for (int i = 0xFF30; i <= 0xFF3F; ++i) {
        mem_[i] = 0x00;
    }
    mem_[0xFF40] = 0x91; // LCDC
    mem_[0xFF41] = 0x85; // STAT
    mem_[0xFF42] = 0x00; // SCY
    mem_[0xFF43] = 0x00; // SCX
    mem_[0xFF44] = 0x00; // LY
    mem_[0xFF45] = 0x00; // LYC
    mem_[0xFF46] = 0xFF; // DMA
    mem_[0xFF47] = 0xFC; // BGP
    mem_[0xFF48] = 0xFF; // OBP0
    mem_[0xFF49] = 0xFF; // OBP1
    mem_[0xFF4A] = 0x00; // WY
    mem_[0xFF4B] = 0x00; // WX
    // 0xFF4C-0xFF7F: unused on DMG, keep 0xFF
    mem_[kRegIe] = 0x00; // IE
}

uint8_t Mmu::read8(uint16_t addr) const {
    if (addr <= 0x7FFF) {
        return cartridge_ ? cartridge_->readRom(addr) : at(addr);
    }

    if (addr >= 0xA000 && addr <= 0xBFFF) {
        return cartridge_ ? cartridge_->readRam(addr) : 0xFF;
    }

    if (addr >= 0xE000 && addr <= 0xFDFF) {
        return at(static_cast<uint16_t>(addr - 0x2000));
    }

    if (addr >= 0xFEA0 && addr <= 0xFEFF) {
        return 0xFF;
    }

    // Joypad: return select bits with active button states.
    if (addr == 0xFF00) {
        const uint8_t select = at(addr) & 0x30;
        uint8_t result = select | 0xC0; // upper bits set
        // Active-low: 0 = pressed
        if ((select & 0x10) == 0) {
            // D-pad selected
            result |= static_cast<uint8_t>((~joypadDirections_) & 0x0F);
        } else if ((select & 0x20) == 0) {
            // Buttons selected
            result |= static_cast<uint8_t>((~joypadButtons_) & 0x0F);
        } else {
            result |= 0x0F; // nothing selected, all unpressed
        }
        return result;
    }

    // Sound registers → APU
    if (apu_ && ((addr >= 0xFF10 && addr <= 0xFF26) || (addr >= 0xFF30 && addr <= 0xFF3F))) {
        return apu_->readRegister(addr);
    }

    // Unused IO registers always return 0xFF on DMG.
    if (addr >= 0xFF00 && addr <= 0xFF7F && !isUsedIoRegister(addr)) {
        return 0xFF;
    }

    return at(addr);
}

uint16_t Mmu::read16(uint16_t addr) const {
    const uint8_t lo = read8(addr);
    const uint8_t hi = read8(static_cast<uint16_t>(addr + 1));
    return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

void Mmu::write8(uint16_t addr, uint8_t value) {
    if (addr <= 0x7FFF) {
        if (cartridge_) {
            cartridge_->writeRom(addr, value);
        } else {
            at(addr) = value;
        }
        return;
    }

    if (addr >= 0xA000 && addr <= 0xBFFF) {
        if (cartridge_) {
            cartridge_->writeRam(addr, value);
        }
        return;
    }

    if (addr >= 0xE000 && addr <= 0xFDFF) {
        at(static_cast<uint16_t>(addr - 0x2000)) = value;
        return;
    }

    if (addr >= 0xFEA0 && addr <= 0xFEFF) {
        return;
    }

    // Joypad: only bits 4-5 are writable (select lines).
    if (addr == 0xFF00) {
        at(addr) = static_cast<uint8_t>((value & 0x30) | (at(addr) & 0xCF));
        return;
    }

    if (addr == kRegDiv) {
        if (timer_) {
            timer_->onWriteDiv(*this);
        } else {
            at(addr) = 0;
        }
        return;
    }

    if (addr == kRegTima) {
        if (timer_) {
            timer_->onWriteTima(*this, value);
        } else {
            at(addr) = value;
        }
        return;
    }

    if (addr == kRegTma) {
        if (timer_) {
            timer_->onWriteTma(*this, value);
        } else {
            at(addr) = value;
        }
        return;
    }

    if (addr == kRegTac) {
        if (timer_) {
            timer_->onWriteTac(*this, value);
        } else {
            at(addr) = static_cast<uint8_t>(value & 0x07);
        }
        return;
    }

    if (addr == kRegDma) {
        at(addr) = value;
        dmaPending_ = true;
        dmaPendingSourceBase_ = static_cast<uint16_t>(value) << 8;
        dmaStartDelayCycles_ = 8;
        return;
    }

    if (addr == kRegLy) {
        at(addr) = 0;
        return;
    }

    if (addr == kRegIf) {
        at(addr) = static_cast<uint8_t>(0xE0 | (value & 0x1F));
        return;
    }

    if (addr == kRegStat) {
        const uint8_t keepStatus = static_cast<uint8_t>(at(addr) & 0x07);
        at(addr) = static_cast<uint8_t>(0x80 | (value & 0x78) | keepStatus);
        return;
    }

    // Sound registers → APU
    if (apu_ && ((addr >= 0xFF10 && addr <= 0xFF26) || (addr >= 0xFF30 && addr <= 0xFF3F))) {
        apu_->writeRegister(addr, value);
        return;
    }

    at(addr) = value;

    if (addr == 0xFF02 && value == 0x81) {
        serialOutput_.push_back(static_cast<char>(at(0xFF01)));
        at(0xFF02) = 0x01;
    }

    if (addr >= 0xC000 && addr <= 0xDDFF) {
        at(static_cast<uint16_t>(addr + 0x2000)) = value;
    }
}

void Mmu::write16(uint16_t addr, uint16_t value) {
    write8(addr, static_cast<uint8_t>(value & 0x00FF));
    write8(static_cast<uint16_t>(addr + 1), static_cast<uint8_t>(value >> 8));
}

uint8_t Mmu::read8Cpu(uint16_t addr) const {
    return read8CpuAtOffset(addr, 0);
}

uint8_t Mmu::read8CpuAtOffset(uint16_t addr, int cyclesAhead) const {
    bool dmaBlocked = dmaActive_;
    if (cyclesAhead > 0) {
        bool active = dmaActive_;
        bool pending = dmaPending_;
        bool writeScheduled = dmaWriteScheduled_;
        uint8_t scheduledValue = dmaScheduledValue_;
        int writeDelay = dmaWriteDelayCycles_;
        int delay = dmaStartDelayCycles_;
        int accumulator = dmaCycleAccumulator_;
        uint8_t index = dmaIndex_;

        for (int i = 0; i < cyclesAhead; ++i) {
            bool wroteDmaThisCycle = false;

            if (pending && delay > 0) {
                --delay;
                if (delay == 0) {
                    pending = false;
                    active = true;
                    index = 0;
                    accumulator = 0;
                }
            }

            if (writeScheduled) {
                if (writeDelay > 0) {
                    --writeDelay;
                }
                if (writeDelay == 0) {
                    writeScheduled = false;
                    pending = true;
                    (void)scheduledValue;
                    delay = 8;
                    wroteDmaThisCycle = true;
                }
            }

            if (wroteDmaThisCycle) {
                // New DMA request's startup delay begins from the next cycle.
            }

            if (!active) {
                continue;
            }

            ++accumulator;
            if (accumulator >= 4) {
                accumulator = 0;
                ++index;
                if (index == 0xA0) {
                    active = false;
                }
            }
        }

        dmaBlocked = active;
    }

    if (dmaBlocked && isDmaBusConflict(dmaSourceBase_, addr)) {
        return 0xFF;
    }

    if (addr >= 0x8000 && addr <= 0x9FFF && !cpuCanAccessVram(*this)) {
        return 0xFF;
    }

    if (addr >= 0xFE00 && addr <= 0xFE9F && !cpuCanAccessOam(*this)) {
        return 0xFF;
    }

    return read8(addr);
}

uint16_t Mmu::read16Cpu(uint16_t addr) const {
    const uint8_t lo = read8Cpu(addr);
    const uint8_t hi = read8Cpu(static_cast<uint16_t>(addr + 1));
    return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

void Mmu::write8Cpu(uint16_t addr, uint8_t value) {
    (void)write8CpuAtOffset(addr, value, 0);
}

bool Mmu::write8CpuAtOffset(uint16_t addr, uint8_t value, int cyclesAhead) {
    bool dmaBlocked = dmaActive_;
    if (cyclesAhead > 0) {
        bool active = dmaActive_;
        bool pending = dmaPending_;
        bool writeScheduled = dmaWriteScheduled_;
        uint8_t scheduledValue = dmaScheduledValue_;
        int writeDelay = dmaWriteDelayCycles_;
        int delay = dmaStartDelayCycles_;
        int accumulator = dmaCycleAccumulator_;
        uint8_t index = dmaIndex_;

        for (int i = 0; i < cyclesAhead; ++i) {
            bool wroteDmaThisCycle = false;

            if (pending && delay > 0) {
                --delay;
                if (delay == 0) {
                    pending = false;
                    active = true;
                    index = 0;
                    accumulator = 0;
                }
            }

            if (writeScheduled) {
                if (writeDelay > 0) {
                    --writeDelay;
                }
                if (writeDelay == 0) {
                    writeScheduled = false;
                    pending = true;
                    (void)scheduledValue;
                    delay = 8;
                    wroteDmaThisCycle = true;
                }
            }

            if (wroteDmaThisCycle) {
                // New DMA request's startup delay begins from the next cycle.
            }

            if (!active) {
                continue;
            }

            ++accumulator;
            if (accumulator >= 4) {
                accumulator = 0;
                ++index;
                if (index == 0xA0) {
                    active = false;
                }
            }
        }

        dmaBlocked = active;
    }

    if (dmaBlocked && addr != kRegDma && isDmaBusConflict(dmaSourceBase_, addr)) {
        return false;
    }

    if (dmaActive_ && addr != kRegDma && isDmaBusConflict(dmaSourceBase_, addr)) {
        return false;
    }

    if (addr >= 0x8000 && addr <= 0x9FFF && !cpuCanAccessVram(*this)) {
        return false;
    }

    if (addr >= 0xFE00 && addr <= 0xFE9F && !cpuCanAccessOam(*this)) {
        return false;
    }

    write8(addr, value);
    return true;
}

void Mmu::write16Cpu(uint16_t addr, uint16_t value) {
    write8Cpu(addr, static_cast<uint8_t>(value & 0x00FF));
    write8Cpu(static_cast<uint16_t>(addr + 1), static_cast<uint8_t>(value >> 8));
}

void Mmu::writeDmaFromCpu(uint8_t value, int writeCycleOffset) {
    if (dmaPending_ && !dmaActive_ && writeCycleOffset > 0) {
        dmaStartDelayCycles_ -= writeCycleOffset;
        if (dmaStartDelayCycles_ <= 0) {
            dmaPending_ = false;
            dmaActive_ = true;
            dmaSourceBase_ = dmaPendingSourceBase_;
            dmaIndex_ = 0;
            dmaCycleAccumulator_ = 0;
        }
    }

    writeRaw(kRegDma, value);
    dmaPending_ = true;
    dmaPendingSourceBase_ = static_cast<uint16_t>(value) << 8;
    dmaStartDelayCycles_ = 8;
}

void Mmu::maybeTriggerOamBug(uint16_t addr) {
    if (!lcdEnabled(*this) || !isMode2(*this)) {
        return;
    }

    if (addr < 0xFE00 || addr > 0xFEFF) {
        return;
    }

    const uint16_t row = static_cast<uint16_t>(addr & 0xFFF8);
    if (row < 0xFE08 || row > 0xFE98) {
        return; // First row (objects 0-1) is not affected; out-of-range ignored.
    }

    // Copy the previous 8-byte row into the current row.
    const uint16_t prev = static_cast<uint16_t>(row - 8);
    for (uint16_t i = 0; i < 8; ++i) {
        writeRaw(static_cast<uint16_t>(row + i),
                 readRaw(static_cast<uint16_t>(prev + i)));
    }
}

void Mmu::tick(int cycles) {
    if (!dmaActive_ && !dmaPending_ && !dmaWriteScheduled_) {
        return;
    }

    auto copyByte = [this]() {
        const uint16_t src = static_cast<uint16_t>(dmaSourceBase_ + dmaIndex_);
        const uint16_t dst = static_cast<uint16_t>(0xFE00 + dmaIndex_);
        writeRaw(dst, read8(src));

        ++dmaIndex_;
        if (dmaIndex_ == 0xA0) {
            dmaActive_ = false;
        }
    };

    while (cycles-- > 0) {
        if (dmaPending_ && dmaStartDelayCycles_ > 0) {
            --dmaStartDelayCycles_;
            if (dmaStartDelayCycles_ == 0) {
                dmaPending_ = false;
                dmaActive_ = true;
                dmaSourceBase_ = dmaPendingSourceBase_;
                dmaIndex_ = 0;
                dmaCycleAccumulator_ = 0;
            }
        }

        if (dmaWriteScheduled_) {
            if (dmaWriteDelayCycles_ > 0) {
                --dmaWriteDelayCycles_;
            }
            if (dmaWriteDelayCycles_ == 0) {
                dmaWriteScheduled_ = false;
                writeRaw(kRegDma, dmaScheduledValue_);
                dmaPending_ = true;
                dmaPendingSourceBase_ = static_cast<uint16_t>(dmaScheduledValue_) << 8;
                dmaStartDelayCycles_ = 8;
            }
        }

        if (!dmaActive_) {
            continue;
        }

        ++dmaCycleAccumulator_;
        if (dmaCycleAccumulator_ >= 4) {
            dmaCycleAccumulator_ = 0;
            copyByte();
        }
    }
}

bool Mmu::dmaActive() const {
    return dmaActive_ || dmaPending_;
}

uint8_t Mmu::readRaw(uint16_t addr) const {
    return at(addr);
}

void Mmu::writeRaw(uint16_t addr, uint8_t value) {
    at(addr) = value;
}

void Mmu::requestInterrupt(uint8_t interruptBit) {
    const uint8_t mask = static_cast<uint8_t>(1u << (interruptBit & 0x07));
    setInterruptFlags(static_cast<uint8_t>(interruptFlags() | mask));
}

uint8_t Mmu::interruptEnable() const {
    return static_cast<uint8_t>(at(kRegIe) & 0x1F);
}

uint8_t Mmu::interruptFlags() const {
    return static_cast<uint8_t>(at(kRegIf) & 0x1F);
}

void Mmu::setInterruptFlags(uint8_t flags) {
    at(kRegIf) = static_cast<uint8_t>(0xE0 | (flags & 0x1F));
}

uint8_t Mmu::pendingInterrupts() const {
    return static_cast<uint8_t>(interruptEnable() & interruptFlags());
}

const std::string& Mmu::serialOutput() const {
    return serialOutput_;
}

void Mmu::clearSerialOutput() {
    serialOutput_.clear();
}

void Mmu::setJoypadState(uint8_t directions, uint8_t buttons) {
    joypadDirections_ = directions;
    joypadButtons_ = buttons;
}

uint8_t& Mmu::at(uint16_t addr) {
    return mem_[addr];
}

const uint8_t& Mmu::at(uint16_t addr) const {
    return mem_[addr];
}

} // namespace gb
