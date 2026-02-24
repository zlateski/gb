#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace gb {

class Mmu;

class Ppu {
public:
    static constexpr int kWidth = 160;
    static constexpr int kHeight = 144;

    void reset();
    void tick(Mmu& mmu, int cycles);

    [[nodiscard]] const std::array<uint8_t, kWidth * kHeight>& framebuffer() const;
    bool writeFramebufferPgm(const std::string& path) const;
    [[nodiscard]] uint64_t frameCount() const { return frameCount_; }

private:
    void setMode(Mmu& mmu, uint8_t mode);
    void refreshStatLine(Mmu& mmu);
    void renderScanline(Mmu& mmu, uint8_t ly);
    [[nodiscard]] int computeMode3DotsForLine(const Mmu& mmu, uint8_t ly) const;
    [[nodiscard]] int computeSpritePenaltyDotsForLine(const Mmu& mmu, uint8_t ly) const;

    static uint8_t mapPaletteColor(uint8_t palette, uint8_t colorIndex);

    std::array<uint8_t, kWidth * kHeight> framebuffer_{};
    int lineCycles_ = 0;
    bool statIrqLine_ = false;
    bool lcdEnabledLastTick_ = false;
    uint8_t windowLineCounter_ = 0;
    int mode3DotsThisLine_ = 172;
    uint64_t frameCount_ = 0;
};

} // namespace gb
