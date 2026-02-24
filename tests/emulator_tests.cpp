#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <utility>

#include "gb/cpu.h"
#include "gb/mmu.h"
#include "gb/ppu.h"
#include "gb/timer.h"

namespace {

bool testTimerOverflowRequestsInterrupt() {
    gb::Mmu mmu;
    gb::Timer timer;

    mmu.connectTimer(&timer);
    mmu.reset();
    timer.reset();

    mmu.write8(gb::Mmu::kRegTma, 0xAB);
    mmu.write8(gb::Mmu::kRegTima, 0xFE);
    mmu.write8(gb::Mmu::kRegTac, 0x05); // enable timer, 16-cycle period

    timer.tick(mmu, 16);
    if (mmu.readRaw(gb::Mmu::kRegTima) != 0xFF || (mmu.interruptFlags() & (1u << gb::Mmu::kInterruptTimer)) != 0) {
        return false;
    }

    timer.tick(mmu, 16);
    if (mmu.readRaw(gb::Mmu::kRegTima) != 0x00) {
        return false;
    }

    timer.tick(mmu, 4);
    return mmu.readRaw(gb::Mmu::kRegTima) == 0xAB &&
           (mmu.interruptFlags() & (1u << gb::Mmu::kInterruptTimer)) != 0;
}

bool testTimerDivWriteFallingEdgeIncrementsTima() {
    gb::Mmu mmu;
    gb::Timer timer;

    mmu.connectTimer(&timer);
    mmu.reset();
    timer.reset();

    mmu.write8(gb::Mmu::kRegTima, 0x10);
    mmu.write8(gb::Mmu::kRegTac, 0x05); // bit 3 source

    timer.tick(mmu, 8); // div bit 3 becomes 1
    if (mmu.readRaw(gb::Mmu::kRegTima) != 0x10) {
        return false;
    }

    mmu.write8(gb::Mmu::kRegDiv, 0x00); // reset div -> falling edge -> TIMA++
    return mmu.readRaw(gb::Mmu::kRegTima) == 0x11;
}

bool testTimerTacWriteFallingEdgeIncrementsTima() {
    gb::Mmu mmu;
    gb::Timer timer;

    mmu.connectTimer(&timer);
    mmu.reset();
    timer.reset();

    mmu.write8(gb::Mmu::kRegTima, 0x22);
    mmu.write8(gb::Mmu::kRegTac, 0x05); // enable, bit 3 source
    timer.tick(mmu, 8);                  // bit 3 now high

    // Switch to bit 9 source while enabled. bit 9 is still low -> falling edge.
    mmu.write8(gb::Mmu::kRegTac, 0x04);
    return mmu.readRaw(gb::Mmu::kRegTima) == 0x23;
}

bool testTimerWriteTimaCancelsPendingReload() {
    gb::Mmu mmu;
    gb::Timer timer;

    mmu.connectTimer(&timer);
    mmu.reset();
    timer.reset();

    mmu.write8(gb::Mmu::kRegTma, 0x77);
    mmu.write8(gb::Mmu::kRegTima, 0xFF);
    mmu.write8(gb::Mmu::kRegTac, 0x05);

    timer.tick(mmu, 16); // overflow -> pending reload
    if (mmu.readRaw(gb::Mmu::kRegTima) != 0x00) {
        return false;
    }

    mmu.write8(gb::Mmu::kRegTima, 0x42); // cancel reload
    timer.tick(mmu, 4);

    return mmu.readRaw(gb::Mmu::kRegTima) == 0x42 &&
           (mmu.interruptFlags() & (1u << gb::Mmu::kInterruptTimer)) == 0;
}

bool testHaltWakeWithoutImeInterruptService() {
    gb::Mmu mmu;
    gb::Cpu cpu;

    mmu.reset();
    cpu.reset();

    mmu.write8(0x0100, 0x76); // HALT
    mmu.write8(0x0101, 0x00); // NOP

    if (cpu.step(mmu) != 4 || !cpu.isHalted()) {
        return false;
    }

    mmu.write8(gb::Mmu::kRegIe, 0x01);
    mmu.setInterruptFlags(0x01);

    return cpu.step(mmu) == 4 && !cpu.isHalted() && cpu.pc() == 0x0102;
}

bool testInterruptServiceJumpsToVector() {
    gb::Mmu mmu;
    gb::Cpu cpu;

    mmu.reset();
    cpu.reset();

    mmu.write8(0x0100, 0xFB); // EI

    if (cpu.step(mmu) != 4 || cpu.imeEnabled() || cpu.pc() != 0x0101) {
        return false;
    }

    mmu.write8(gb::Mmu::kRegIe, 0x01);
    mmu.setInterruptFlags(0x01);

    if (cpu.step(mmu) != 4 || cpu.pc() != 0x0102) {
        return false;
    }

    if (cpu.step(mmu) != 20) {
        return false;
    }

    return cpu.pc() == 0x0040 && !cpu.imeEnabled() && (mmu.interruptFlags() & 0x01) == 0;
}

bool testHaltWakeWithImeServicesInterrupt() {
    gb::Mmu mmu;
    gb::Cpu cpu;

    mmu.reset();
    cpu.reset();

    mmu.write8(0x0100, 0xFB); // EI
    mmu.write8(0x0101, 0x00); // NOP (IME becomes active after this)
    mmu.write8(0x0102, 0x76); // HALT

    if (cpu.step(mmu) != 4 || cpu.imeEnabled()) {
        return false;
    }

    if (cpu.step(mmu) != 4 || cpu.imeEnabled()) {
        return false;
    }

    if (cpu.step(mmu) != 4 || !cpu.isHalted() || !cpu.imeEnabled()) {
        return false;
    }

    mmu.write8(gb::Mmu::kRegIe, 0x01);
    mmu.setInterruptFlags(0x01);

    return cpu.step(mmu) == 20 && cpu.pc() == 0x0040 && !cpu.isHalted();
}

bool testHaltBugRepeatsOpcodeFetch() {
    gb::Mmu mmu;
    gb::Cpu cpu;

    mmu.reset();
    cpu.reset();

    mmu.write8(gb::Mmu::kRegIe, 0x01);
    mmu.setInterruptFlags(0x01);

    mmu.write8(0x0100, 0x76); // HALT
    mmu.write8(0x0101, 0x00); // NOP

    if (cpu.step(mmu) != 4) {
        return false;
    }

    // HALT bug keeps PC at 0x0101 after executing the first NOP.
    if (cpu.step(mmu) != 4 || cpu.pc() != 0x0101) {
        return false;
    }

    // Next instruction fetch proceeds normally.
    return cpu.step(mmu) == 4 && cpu.pc() == 0x0102;
}

bool testPpuReachesVBlankAndRenders() {
    gb::Mmu mmu;
    gb::Ppu ppu;

    mmu.reset();
    ppu.reset();

    // Fill tile 0 with checker pattern and map entire BG to tile 0.
    mmu.write8(gb::Mmu::kRegBgp, 0xE4);
    for (uint16_t addr = 0x8000; addr < 0x8010; addr += 2) {
        mmu.write8(addr, 0xAA);
        mmu.write8(static_cast<uint16_t>(addr + 1), 0x55);
    }
    for (uint16_t addr = 0x9800; addr < 0x9C00; ++addr) {
        mmu.write8(addr, 0x00);
    }

    ppu.tick(mmu, 456 * 144);

    const auto& fb = ppu.framebuffer();
    if (fb.size() != static_cast<size_t>(gb::Ppu::kWidth * gb::Ppu::kHeight)) {
        return false;
    }

    const bool vblankRequested = (mmu.interruptFlags() & (1u << gb::Mmu::kInterruptVBlank)) != 0;
    const bool hasVariation = fb[0] != fb[1] || fb[0] != fb[gb::Ppu::kWidth];

    return mmu.readRaw(gb::Mmu::kRegLy) == 144 && vblankRequested && hasVariation;
}

bool testOamDmaCopiesBytes() {
    gb::Mmu mmu;
    mmu.reset();

    for (uint16_t i = 0; i < 0xA0; ++i) {
        mmu.write8(static_cast<uint16_t>(0xC000 + i), static_cast<uint8_t>(i ^ 0x5A));
    }

    mmu.write8(gb::Mmu::kRegDma, 0xC0);
    if (!mmu.dmaActive()) {
        return false;
    }

    mmu.tick(648);
    if (mmu.dmaActive()) {
        return false;
    }

    for (uint16_t i = 0; i < 0xA0; ++i) {
        const uint8_t expected = static_cast<uint8_t>(i ^ 0x5A);
        if (mmu.readRaw(static_cast<uint16_t>(0xFE00 + i)) != expected) {
            return false;
        }
    }

    return true;
}

bool testDmaBlocksCpuBusOutsideHram() {
    gb::Mmu mmu;
    mmu.reset();

    mmu.write8(0xC000, 0x12);
    mmu.write8(0xFF80, 0x34);

    mmu.write8(gb::Mmu::kRegDma, 0xC0);
    if (!mmu.dmaActive()) {
        return false;
    }

    // During startup delay, bus is still accessible.
    if (mmu.read8Cpu(0xC000) != 0x12) {
        return false;
    }

    // After M2 delay (8 cycles), DMA bus lock becomes active.
    mmu.tick(8);
    if (mmu.read8Cpu(0xC000) != 0xFF) {
        return false;
    }
    mmu.write8Cpu(0xC000, 0x99);
    if (mmu.readRaw(0xC000) != 0x12) {
        return false;
    }

    // HRAM remains CPU-accessible.
    if (mmu.read8Cpu(0xFF80) != 0x34) {
        return false;
    }
    mmu.write8Cpu(0xFF80, 0x77);
    if (mmu.readRaw(0xFF80) != 0x77) {
        return false;
    }

    return true;
}

bool testOamBugCorruptsInMode2() {
    gb::Mmu mmu;
    mmu.reset();

    // Seed previous and current OAM rows with distinct values.
    for (int i = 0; i < 8; ++i) {
        mmu.write8(static_cast<uint16_t>(0xFE00 + i), static_cast<uint8_t>(0x10 + i));
        mmu.write8(static_cast<uint16_t>(0xFE08 + i), static_cast<uint8_t>(0x80 + i));
    }

    // Force LCD mode 2.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x02 | 0x80));
    mmu.maybeTriggerOamBug(0xFE08);

    for (int i = 0; i < 8; ++i) {
        if (mmu.readRaw(static_cast<uint16_t>(0xFE08 + i)) != mmu.readRaw(static_cast<uint16_t>(0xFE00 + i))) {
            return false;
        }
    }

    return true;
}

bool testOamBugNoCorruptionOutsideMode2() {
    gb::Mmu mmu;
    mmu.reset();

    for (int i = 0; i < 8; ++i) {
        mmu.write8(static_cast<uint16_t>(0xFE08 + i), static_cast<uint8_t>(0xA0 + i));
    }

    // Mode 3 should not trigger this bug model.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x03 | 0x80));
    mmu.maybeTriggerOamBug(0xFE08);

    for (int i = 0; i < 8; ++i) {
        if (mmu.readRaw(static_cast<uint16_t>(0xFE08 + i)) != static_cast<uint8_t>(0xA0 + i)) {
            return false;
        }
    }

    return true;
}

bool testVramBlockedInMode3() {
    gb::Mmu mmu;
    mmu.reset();

    mmu.write8(0x8000, 0x12);

    // Force PPU mode 3 while LCD is enabled.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x03 | 0x80));
    if (mmu.read8Cpu(0x8000) != 0xFF) {
        return false;
    }
    mmu.write8Cpu(0x8000, 0x34);
    if (mmu.readRaw(0x8000) != 0x12) {
        return false;
    }

    // Mode 0 should allow access.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x00 | 0x80));
    if (mmu.read8Cpu(0x8000) != 0x12) {
        return false;
    }
    mmu.write8Cpu(0x8000, 0x34);
    return mmu.readRaw(0x8000) == 0x34;
}

bool testOamBlockedInMode2And3() {
    gb::Mmu mmu;
    mmu.reset();

    mmu.write8(0xFE00, 0x56);

    // Mode 2: blocked.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x02 | 0x80));
    if (mmu.read8Cpu(0xFE00) != 0xFF) {
        return false;
    }
    mmu.write8Cpu(0xFE00, 0x78);
    if (mmu.readRaw(0xFE00) != 0x56) {
        return false;
    }

    // Mode 3: blocked.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x03 | 0x80));
    if (mmu.read8Cpu(0xFE00) != 0xFF) {
        return false;
    }
    mmu.write8Cpu(0xFE00, 0x79);
    if (mmu.readRaw(0xFE00) != 0x56) {
        return false;
    }

    // Mode 1: accessible.
    mmu.writeRaw(gb::Mmu::kRegStat, static_cast<uint8_t>((mmu.readRaw(gb::Mmu::kRegStat) & 0xFC) | 0x01 | 0x80));
    if (mmu.read8Cpu(0xFE00) != 0x56) {
        return false;
    }
    mmu.write8Cpu(0xFE00, 0x7A);
    return mmu.readRaw(0xFE00) == 0x7A;
}

bool testStatModeInterruptIsEdgeTriggered() {
    gb::Mmu mmu;
    gb::Ppu ppu;

    mmu.reset();
    ppu.reset();

    // Enable mode 0 STAT interrupt.
    mmu.write8(gb::Mmu::kRegStat, static_cast<uint8_t>(mmu.readRaw(gb::Mmu::kRegStat) | 0x08));
    mmu.setInterruptFlags(static_cast<uint8_t>(mmu.interruptFlags() & ~(1u << gb::Mmu::kInterruptLcdStat)));

    // Reach mode 3.
    ppu.tick(mmu, 80);
    mmu.setInterruptFlags(static_cast<uint8_t>(mmu.interruptFlags() & ~(1u << gb::Mmu::kInterruptLcdStat)));

    // Enter mode 0 (mode 3 -> mode 0 transition).
    ppu.tick(mmu, 172);
    if ((mmu.interruptFlags() & (1u << gb::Mmu::kInterruptLcdStat)) == 0) {
        return false;
    }

    // Staying in mode 0 must not repeatedly retrigger.
    mmu.setInterruptFlags(static_cast<uint8_t>(mmu.interruptFlags() & ~(1u << gb::Mmu::kInterruptLcdStat)));
    ppu.tick(mmu, 50);
    if ((mmu.interruptFlags() & (1u << gb::Mmu::kInterruptLcdStat)) != 0) {
        return false;
    }

    // Next line returns to mode 2 then back to mode 0, so edge should trigger again.
    ppu.tick(mmu, 204 + 252);
    return (mmu.interruptFlags() & (1u << gb::Mmu::kInterruptLcdStat)) != 0;
}

bool testMode3LengthExtendsWithSprites() {
    gb::Mmu mmu;
    gb::Ppu ppu;
    mmu.reset();
    ppu.reset();

    // Baseline line with no sprites: mode 3 should end after 172 dots.
    ppu.tick(mmu, 80);
    if ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 3) {
        return false;
    }
    ppu.tick(mmu, 172);
    if ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 0) {
        return false;
    }

    // Advance to next visible line start (mode 2).
    ppu.tick(mmu, 204);
    if (mmu.readRaw(gb::Mmu::kRegLy) != 1 || (mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 2) {
        return false;
    }

    // Put 10 sprites on LY=1 with separated X so fetch windows don't collapse.
    mmu.write8(gb::Mmu::kRegLcdc, static_cast<uint8_t>(mmu.readRaw(gb::Mmu::kRegLcdc) | 0x02));
    for (int i = 0; i < 10; ++i) {
        const uint16_t base = static_cast<uint16_t>(0xFE00 + i * 4);
        mmu.write8(base, 17);                              // y=1 -> OAM y=17
        mmu.write8(static_cast<uint16_t>(base + 1), static_cast<uint8_t>(8 + i * 16));
        mmu.write8(static_cast<uint16_t>(base + 2), 0);   // tile
        mmu.write8(static_cast<uint16_t>(base + 3), 0);   // attr
    }

    // Enter mode 3 for LY=1.
    ppu.tick(mmu, 80);
    if ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 3) {
        return false;
    }

    // With 10 sprites, mode 3 should still be active after 172 dots.
    ppu.tick(mmu, 172);
    if ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 3) {
        return false;
    }

    int extra = 0;
    while ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) == 3 && extra < 200) {
        ppu.tick(mmu, 1);
        ++extra;
    }

    return (mmu.readRaw(gb::Mmu::kRegStat) & 0x03) == 0 && extra > 0;
}

bool testMode3SpriteXAlignmentPenalty() {
    auto measureMode3Dots = [](int spriteScreenX) {
        gb::Mmu mmu;
        gb::Ppu ppu;
        mmu.reset();
        ppu.reset();

        mmu.write8(gb::Mmu::kRegLcdc, static_cast<uint8_t>(mmu.readRaw(gb::Mmu::kRegLcdc) | 0x02));
        mmu.write8(gb::Mmu::kRegScx, 0x00);

        // One visible sprite on LY=0.
        mmu.write8(0xFE00, 16); // y=0
        mmu.write8(0xFE01, static_cast<uint8_t>(spriteScreenX + 8));
        mmu.write8(0xFE02, 0x00);
        mmu.write8(0xFE03, 0x00);

        ppu.tick(mmu, 80); // enter mode 3
        int dots = 0;
        while ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) == 3 && dots < 500) {
            ppu.tick(mmu, 1);
            ++dots;
        }
        return dots;
    };

    const int aligned = measureMode3Dots(0);   // fine alignment
    const int misaligned = measureMode3Dots(1); // worst-case alignment penalty in this model

    return misaligned > aligned && aligned >= 6;
}

bool testMode3SpriteFetchOverlapReducesPenalty() {
    auto measureMode3Dots = [](int x0, int x1) {
        gb::Mmu mmu;
        gb::Ppu ppu;
        mmu.reset();
        ppu.reset();

        mmu.write8(gb::Mmu::kRegLcdc, static_cast<uint8_t>(mmu.readRaw(gb::Mmu::kRegLcdc) | 0x02));
        mmu.write8(gb::Mmu::kRegScx, 0x00);

        // Two visible sprites on LY=0.
        mmu.write8(0xFE00, 16);
        mmu.write8(0xFE01, static_cast<uint8_t>(x0 + 8));
        mmu.write8(0xFE02, 0x00);
        mmu.write8(0xFE03, 0x00);

        mmu.write8(0xFE04, 16);
        mmu.write8(0xFE05, static_cast<uint8_t>(x1 + 8));
        mmu.write8(0xFE06, 0x00);
        mmu.write8(0xFE07, 0x00);

        ppu.tick(mmu, 80);
        int dots = 0;
        while ((mmu.readRaw(gb::Mmu::kRegStat) & 0x03) == 3 && dots < 600) {
            ppu.tick(mmu, 1);
            ++dots;
        }
        return dots;
    };

    const int overlapping = measureMode3Dots(16, 16);
    const int separated = measureMode3Dots(16, 80);
    return overlapping < separated;
}

bool testWindowOverridesBackgroundWhenEnabled() {
    gb::Mmu mmu;
    gb::Ppu ppu;

    mmu.reset();
    ppu.reset();

    // Distinct palette mapping so color indices are directly visible in framebuffer.
    mmu.write8(gb::Mmu::kRegBgp, 0xE4);

    // BG tile 0 -> color index 1 everywhere.
    for (uint16_t addr = 0x8000; addr < 0x8010; addr += 2) {
        mmu.write8(addr, 0xFF);
        mmu.write8(static_cast<uint16_t>(addr + 1), 0x00);
    }

    // Window tile 1 -> color index 2 everywhere.
    for (uint16_t addr = 0x8010; addr < 0x8020; addr += 2) {
        mmu.write8(addr, 0x00);
        mmu.write8(static_cast<uint16_t>(addr + 1), 0xFF);
    }

    // BG map uses tile 0, window map uses tile 1.
    for (uint16_t addr = 0x9800; addr < 0x9C00; ++addr) {
        mmu.write8(addr, 0x00);
    }
    for (uint16_t addr = 0x9C00; addr < 0xA000; ++addr) {
        mmu.write8(addr, 0x01);
    }

    mmu.write8(gb::Mmu::kRegLcdc, 0xF1); // LCD on, window on, window map 9C00, BG on
    mmu.write8(0xFF4A, 0x00);            // WY
    mmu.write8(0xFF4B, 0x07);            // WX so window starts at x=0

    ppu.tick(mmu, 456); // render first scanline
    const auto& fb = ppu.framebuffer();

    // Pixel on line 0 should come from window tile (color index 2) not BG tile (1).
    return fb[0] == 2;
}

bool testSpritePriorityAgainstBackground() {
    gb::Mmu mmu;
    gb::Ppu ppu;

    mmu.reset();
    ppu.reset();

    mmu.write8(gb::Mmu::kRegBgp, 0xE4);
    mmu.write8(0xFF48, 0xE4);
    mmu.write8(0xFF49, 0xE4);

    // BG tile 0 -> color index 1 everywhere.
    for (uint16_t addr = 0x8000; addr < 0x8010; addr += 2) {
        mmu.write8(addr, 0xFF);
        mmu.write8(static_cast<uint16_t>(addr + 1), 0x00);
    }
    // Sprite tile 2 -> color index 3 everywhere.
    for (uint16_t addr = 0x8020; addr < 0x8030; addr += 2) {
        mmu.write8(addr, 0xFF);
        mmu.write8(static_cast<uint16_t>(addr + 1), 0xFF);
    }
    for (uint16_t addr = 0x9800; addr < 0x9C00; ++addr) {
        mmu.write8(addr, 0x00);
    }

    mmu.write8(gb::Mmu::kRegLcdc, 0x93); // LCD on, BG+OBJ enabled

    // Sprite at top-left using tile 2, behind BG.
    mmu.write8(0xFE00, 16); // y = 0 on screen
    mmu.write8(0xFE01, 8);  // x = 0 on screen
    mmu.write8(0xFE02, 0x02);
    mmu.write8(0xFE03, 0x80); // priority behind BG

    ppu.tick(mmu, 456);
    const auto& fb = ppu.framebuffer();
    if (fb[0] != 1) { // BG should win when non-zero
        return false;
    }

    // Make BG color zero at x=0 so behind-BG sprite can show through.
    mmu.write8(0x8000, 0x7F);
    ppu.tick(mmu, 456 * 153 + 258); // includes +6 mode3 extension from sprite fetch on line 0

    return ppu.framebuffer()[0] == 3;
}

bool testPpuStaysInVBlankModeDuringVBlankLines() {
    gb::Mmu mmu;
    gb::Ppu ppu;
    mmu.reset();
    ppu.reset();

    ppu.tick(mmu, 456 * 144);
    if (mmu.readRaw(gb::Mmu::kRegLy) != 144) {
        return false;
    }

    for (int i = 0; i < 456 * 10; ++i) {
        ppu.tick(mmu, 1);
        if (mmu.readRaw(gb::Mmu::kRegLy) >= 144 && (mmu.readRaw(gb::Mmu::kRegStat) & 0x03) != 1) {
            return false;
        }
    }

    return true;
}

} // namespace

int main() {
    const std::array<std::pair<const char*, bool (*)()>, 22> tests = {
        std::make_pair("timer_overflow_interrupt", &testTimerOverflowRequestsInterrupt),
        std::make_pair("timer_div_write_glitch", &testTimerDivWriteFallingEdgeIncrementsTima),
        std::make_pair("timer_tac_write_glitch", &testTimerTacWriteFallingEdgeIncrementsTima),
        std::make_pair("timer_tima_write_cancels_reload", &testTimerWriteTimaCancelsPendingReload),
        std::make_pair("halt_wakeup_no_ime", &testHaltWakeWithoutImeInterruptService),
        std::make_pair("interrupt_vector_service", &testInterruptServiceJumpsToVector),
        std::make_pair("halt_wakeup_ime_service", &testHaltWakeWithImeServicesInterrupt),
        std::make_pair("halt_bug_opcode_repeat", &testHaltBugRepeatsOpcodeFetch),
        std::make_pair("ppu_vblank_framebuffer", &testPpuReachesVBlankAndRenders),
        std::make_pair("dma_copies_oam", &testOamDmaCopiesBytes),
        std::make_pair("dma_blocks_cpu_bus", &testDmaBlocksCpuBusOutsideHram),
        std::make_pair("oam_bug_mode2_corrupt", &testOamBugCorruptsInMode2),
        std::make_pair("oam_bug_non_mode2_noop", &testOamBugNoCorruptionOutsideMode2),
        std::make_pair("vram_blocked_mode3", &testVramBlockedInMode3),
        std::make_pair("oam_blocked_mode2_mode3", &testOamBlockedInMode2And3),
        std::make_pair("stat_mode_irq_edge", &testStatModeInterruptIsEdgeTriggered),
        std::make_pair("mode3_extends_with_sprites", &testMode3LengthExtendsWithSprites),
        std::make_pair("mode3_sprite_x_align_penalty", &testMode3SpriteXAlignmentPenalty),
        std::make_pair("mode3_sprite_fetch_overlap", &testMode3SpriteFetchOverlapReducesPenalty),
        std::make_pair("window_overrides_bg", &testWindowOverridesBackgroundWhenEnabled),
        std::make_pair("sprite_bg_priority", &testSpritePriorityAgainstBackground),
        std::make_pair("vblank_mode_stable", &testPpuStaysInVBlankModeDuringVBlankLines),
    };

    for (const auto& test : tests) {
        try {
            if (!test.second()) {
                std::cerr << "FAILED: " << test.first << '\n';
                return 1;
            }
        } catch (const std::exception& ex) {
            std::cerr << "FAILED: " << test.first << " (exception: " << ex.what() << ")\n";
            return 1;
        }
    }

    std::cout << "All emulator unit tests passed\n";
    return 0;
}
