#include "gb/ppu.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <vector>

#include "gb/mmu.h"

namespace gb {

void Ppu::reset() {
    framebuffer_.fill(0);
    lineCycles_ = 0;
    statIrqLine_ = false;
    lcdEnabledLastTick_ = false;
    windowLineCounter_ = 0;
    mode3DotsThisLine_ = 172;
}

void Ppu::tick(Mmu& mmu, int cycles) {
    const bool lcdEnabled = (mmu.readRaw(Mmu::kRegLcdc) & 0x80) != 0;
    if (!lcdEnabled) {
        lineCycles_ = 0;
        mmu.writeRaw(Mmu::kRegLy, 0);
        setMode(mmu, 0);
        refreshStatLine(mmu);
        lcdEnabledLastTick_ = false;
        windowLineCounter_ = 0;
        return;
    }

    if (!lcdEnabledLastTick_) {
        lineCycles_ = 0;
        mmu.writeRaw(Mmu::kRegLy, 0);
        mode3DotsThisLine_ = computeMode3DotsForLine(mmu, 0);
        setMode(mmu, 2);
        refreshStatLine(mmu);
        windowLineCounter_ = 0;
    }
    lcdEnabledLastTick_ = true;

    while (cycles-- > 0) {
        ++lineCycles_;

        const uint8_t ly = mmu.readRaw(Mmu::kRegLy);
        if (ly < 144) {
            const int mode2End = 80;
            const int mode3End = mode2End + mode3DotsThisLine_;

            if (lineCycles_ == mode2End) {
                mode3DotsThisLine_ = computeMode3DotsForLine(mmu, ly);
                setMode(mmu, 3);
            } else if (lineCycles_ == mode3End) {
                setMode(mmu, 0);
                renderScanline(mmu, ly);
            }
        }

        if (lineCycles_ >= 456) {
            lineCycles_ = 0;

            uint8_t ly = mmu.readRaw(Mmu::kRegLy);
            ly = static_cast<uint8_t>((ly + 1) % 154);
            mmu.writeRaw(Mmu::kRegLy, ly);

            if (ly == 144) {
                setMode(mmu, 1);
                mmu.requestInterrupt(Mmu::kInterruptVBlank);
                ++frameCount_;
            } else if (ly < 144) {
                mode3DotsThisLine_ = computeMode3DotsForLine(mmu, ly);
                setMode(mmu, 2);
                if (ly == 0) {
                    windowLineCounter_ = 0;
                }
            } else {
                setMode(mmu, 1);
            }
        }

        refreshStatLine(mmu);
    }
}

const std::array<uint8_t, Ppu::kWidth * Ppu::kHeight>& Ppu::framebuffer() const {
    return framebuffer_;
}

bool Ppu::writeFramebufferPgm(const std::string& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }

    out << "P5\n" << kWidth << " " << kHeight << "\n255\n";
    for (uint8_t shade : framebuffer_) {
        uint8_t value = 0;
        switch (shade & 0x03) {
        case 0:
            value = 255;
            break;
        case 1:
            value = 170;
            break;
        case 2:
            value = 85;
            break;
        case 3:
            value = 0;
            break;
        default:
            value = 255;
            break;
        }
        out.write(reinterpret_cast<const char*>(&value), 1);
    }

    return static_cast<bool>(out);
}

void Ppu::setMode(Mmu& mmu, uint8_t mode) {
    uint8_t stat = mmu.readRaw(Mmu::kRegStat);
    stat = static_cast<uint8_t>((stat & 0xFC) | (mode & 0x03));
    stat = static_cast<uint8_t>(stat | 0x80);
    mmu.writeRaw(Mmu::kRegStat, stat);
}

void Ppu::refreshStatLine(Mmu& mmu) {
    const uint8_t ly = mmu.readRaw(Mmu::kRegLy);
    const uint8_t lyc = mmu.readRaw(Mmu::kRegLyc);

    uint8_t stat = mmu.readRaw(Mmu::kRegStat);
    const uint8_t mode = static_cast<uint8_t>(stat & 0x03);

    const bool lycEqual = (ly == lyc);
    if (lycEqual) {
        stat = static_cast<uint8_t>(stat | 0x04);
    } else {
        stat = static_cast<uint8_t>(stat & ~0x04);
    }
    stat = static_cast<uint8_t>(stat | 0x80);
    mmu.writeRaw(Mmu::kRegStat, stat);

    const bool statLine = ((stat & 0x40) && lycEqual) || ((stat & 0x20) && mode == 2) ||
                          ((stat & 0x10) && mode == 1) || ((stat & 0x08) && mode == 0);

    if (statLine && !statIrqLine_) {
        mmu.requestInterrupt(Mmu::kInterruptLcdStat);
    }
    statIrqLine_ = statLine;
}

void Ppu::renderScanline(Mmu& mmu, uint8_t ly) {
    const uint8_t lcdc = mmu.readRaw(Mmu::kRegLcdc);
    std::array<uint8_t, kWidth> bgColorIndex{};

    const bool bgEnable = (lcdc & 0x01) != 0;
    const bool windowEnable = bgEnable && ((lcdc & 0x20) != 0);
    const bool spritesEnable = (lcdc & 0x02) != 0;

    const uint8_t scy = mmu.readRaw(Mmu::kRegScy);
    const uint8_t scx = mmu.readRaw(Mmu::kRegScx);
    const uint8_t wy = mmu.readRaw(0xFF4A);
    const uint8_t wx = mmu.readRaw(0xFF4B);

    const uint8_t bgp = mmu.readRaw(Mmu::kRegBgp);
    const uint8_t obp0 = mmu.readRaw(0xFF48);
    const uint8_t obp1 = mmu.readRaw(0xFF49);

    const uint16_t bgTileMapBase = (lcdc & 0x08) ? 0x9C00 : 0x9800;
    const uint16_t windowTileMapBase = (lcdc & 0x40) ? 0x9C00 : 0x9800;
    const bool unsignedTileData = (lcdc & 0x10) != 0;

    bool windowLineRendered = false;
    const bool windowActive = windowEnable && ly >= wy && wx <= 166;

    for (int x = 0; x < kWidth; ++x) {
        uint8_t colorIndex = 0;

        if (bgEnable) {
            bool useWindow = false;
            uint16_t mapBase = bgTileMapBase;
            uint16_t pixelX = static_cast<uint16_t>((x + scx) & 0xFF);
            uint16_t pixelY = static_cast<uint16_t>((ly + scy) & 0xFF);

            if (windowActive && x >= static_cast<int>(wx) - 7) {
                useWindow = true;
                mapBase = windowTileMapBase;
                pixelX = static_cast<uint16_t>(x - (static_cast<int>(wx) - 7));
                pixelY = windowLineCounter_;
                windowLineRendered = true;
            }

            const uint16_t tileCol = (pixelX / 8) & 31;
            const uint16_t tileRow = ((pixelY / 8) & 31) * 32;
            const uint16_t tileIndexAddr = static_cast<uint16_t>(mapBase + tileRow + tileCol);
            const uint8_t tileIndex = mmu.read8(tileIndexAddr);

            uint16_t tileDataAddr = 0;
            if (unsignedTileData) {
                tileDataAddr =
                    static_cast<uint16_t>(0x8000 + static_cast<uint16_t>(tileIndex) * 16 + ((pixelY % 8) * 2));
            } else {
                const int16_t signedIndex = static_cast<int8_t>(tileIndex);
                tileDataAddr = static_cast<uint16_t>(0x9000 + signedIndex * 16 + ((pixelY % 8) * 2));
            }

            const uint8_t low = mmu.read8(tileDataAddr);
            const uint8_t high = mmu.read8(static_cast<uint16_t>(tileDataAddr + 1));
            const uint8_t bit = static_cast<uint8_t>(7 - (pixelX % 8));
            colorIndex = static_cast<uint8_t>(((high >> bit) & 0x01) << 1 | ((low >> bit) & 0x01));
            (void)useWindow;
        }

        bgColorIndex[x] = colorIndex;
        framebuffer_[ly * kWidth + x] = mapPaletteColor(bgp, colorIndex);
    }

    if (windowLineRendered) {
        ++windowLineCounter_;
    }

    if (!spritesEnable) {
        return;
    }

    const bool spriteTall = (lcdc & 0x04) != 0;
    const int spriteHeight = spriteTall ? 16 : 8;

    struct SpriteCandidate {
        int x;
        int y;
        uint8_t tile;
        uint8_t attr;
    };
    std::vector<SpriteCandidate> candidates;
    candidates.reserve(10);

    for (int i = 0; i < 40 && candidates.size() < 10; ++i) {
        const uint16_t base = static_cast<uint16_t>(0xFE00 + i * 4);
        const int y = static_cast<int>(mmu.read8(base)) - 16;
        const int x = static_cast<int>(mmu.read8(static_cast<uint16_t>(base + 1))) - 8;
        const uint8_t tile = mmu.read8(static_cast<uint16_t>(base + 2));
        const uint8_t attr = mmu.read8(static_cast<uint16_t>(base + 3));

        if (ly >= y && ly < y + spriteHeight) {
            candidates.push_back({x, y, tile, attr});
        }
    }

    struct PixelOwner {
        bool valid = false;
        int spriteX = 0;
        uint8_t colorIndex = 0;
        uint8_t attr = 0;
    };
    std::array<PixelOwner, kWidth> owners{};

    for (const auto& s : candidates) {
        int line = static_cast<int>(ly) - s.y;
        if ((s.attr & 0x40) != 0) {
            line = spriteHeight - 1 - line;
        }

        uint8_t tile = s.tile;
        if (spriteTall) {
            tile = static_cast<uint8_t>(tile & 0xFE);
            if (line >= 8) {
                tile = static_cast<uint8_t>(tile + 1);
                line -= 8;
            }
        }

        const uint16_t tileAddr = static_cast<uint16_t>(0x8000 + static_cast<uint16_t>(tile) * 16 + line * 2);
        const uint8_t low = mmu.read8(tileAddr);
        const uint8_t high = mmu.read8(static_cast<uint16_t>(tileAddr + 1));

        for (int px = 0; px < 8; ++px) {
            const int screenX = s.x + px;
            if (screenX < 0 || screenX >= kWidth) {
                continue;
            }

            const int localX = ((s.attr & 0x20) != 0) ? px : (7 - px);
            const uint8_t colorIndex =
                static_cast<uint8_t>(((high >> localX) & 0x01) << 1 | ((low >> localX) & 0x01));
            if (colorIndex == 0) {
                continue;
            }

            auto& owner = owners[screenX];
            if (!owner.valid || s.x < owner.spriteX) {
                owner.valid = true;
                owner.spriteX = s.x;
                owner.colorIndex = colorIndex;
                owner.attr = s.attr;
            }
        }
    }

    for (int x = 0; x < kWidth; ++x) {
        const auto& owner = owners[x];
        if (!owner.valid) {
            continue;
        }

        const bool behindBg = (owner.attr & 0x80) != 0;
        if (behindBg && bgColorIndex[x] != 0) {
            continue;
        }

        const uint8_t palette = (owner.attr & 0x10) ? obp1 : obp0;
        framebuffer_[ly * kWidth + x] = mapPaletteColor(palette, owner.colorIndex);
    }
}

int Ppu::computeMode3DotsForLine(const Mmu& mmu, uint8_t ly) const {
    const uint8_t lcdc = mmu.readRaw(Mmu::kRegLcdc);
    if ((lcdc & 0x80) == 0 || ly >= 144) {
        return 172;
    }

    int dots = 172;

    if ((lcdc & 0x02) != 0) {
        dots += computeSpritePenaltyDotsForLine(mmu, ly);
    }

    // Window start incurs additional setup cost on real hardware.
    if ((lcdc & 0x21) == 0x21 && (lcdc & 0x20) != 0) {
        const uint8_t wy = mmu.readRaw(0xFF4A);
        const uint8_t wx = mmu.readRaw(0xFF4B);
        if (ly >= wy && wx <= 166) {
            dots += 6;
        }
    }

    // Keep line within 456 dots: mode2=80, mode0 at least 4 dots.
    if (dots > 372) {
        dots = 372;
    }
    return dots;
}

int Ppu::computeSpritePenaltyDotsForLine(const Mmu& mmu, uint8_t ly) const {
    const uint8_t lcdc = mmu.readRaw(Mmu::kRegLcdc);
    const bool spriteTall = (lcdc & 0x04) != 0;
    const int spriteHeight = spriteTall ? 16 : 8;
    const uint8_t scx = mmu.readRaw(Mmu::kRegScx);

    std::vector<int> spriteXs;
    spriteXs.reserve(10);

    for (int i = 0; i < 40 && spriteXs.size() < 10; ++i) {
        const uint16_t base = static_cast<uint16_t>(0xFE00 + i * 4);
        const int y = static_cast<int>(mmu.readRaw(base)) - 16;
        if (ly < y || ly >= y + spriteHeight) {
            continue;
        }

        const int x = static_cast<int>(mmu.readRaw(static_cast<uint16_t>(base + 1))) - 8;
        spriteXs.push_back(x);
    }

    std::sort(spriteXs.begin(), spriteXs.end());

    struct FetchWindow {
        int start = 0;
        int end = 0;
    };
    std::vector<FetchWindow> windows;
    windows.reserve(spriteXs.size());

    for (int x : spriteXs) {
        // Base sprite fetch stall plus x-alignment/fetcher synchronization cost.
        // Alignment depends on fine scroll and sprite X.
        const int fine = (x + scx) & 0x07;
        const int alignPenalty = (8 - fine) & 0x07;
        const int width = 6 + alignPenalty;
        const int start = std::max(0, x) + alignPenalty;
        windows.push_back({start, start + width});
    }

    std::sort(windows.begin(), windows.end(), [](const FetchWindow& a, const FetchWindow& b) {
        return a.start < b.start;
    });

    int penalty = 0;
    int curStart = -1;
    int curEnd = -1;

    for (const auto& w : windows) {
        if (curStart < 0) {
            curStart = w.start;
            curEnd = w.end;
            continue;
        }

        if (w.start <= curEnd) {
            if (w.end > curEnd) {
                curEnd = w.end;
            }
        } else {
            penalty += curEnd - curStart;
            curStart = w.start;
            curEnd = w.end;
        }
    }

    if (curStart >= 0) {
        penalty += curEnd - curStart;
    }

    return penalty;
}

uint8_t Ppu::mapPaletteColor(uint8_t palette, uint8_t colorIndex) {
    return static_cast<uint8_t>((palette >> (colorIndex * 2)) & 0x03);
}

} // namespace gb
