#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gb {

class Cartridge {
public:
    bool loadFromFile(const std::string& path);

    [[nodiscard]] bool isLoaded() const;
    [[nodiscard]] uint8_t readRom(uint16_t addr) const;
    void writeRom(uint16_t addr, uint8_t value);

    [[nodiscard]] uint8_t readRam(uint16_t addr) const;
    void writeRam(uint16_t addr, uint8_t value);

    [[nodiscard]] const std::string& title() const;
    [[nodiscard]] uint8_t cartridgeType() const;

    /// Returns true if the cartridge type includes battery backup.
    [[nodiscard]] bool hasBattery() const;

    /// Path where battery-backed SRAM is saved (romPath with .sav extension).
    [[nodiscard]] std::string savePath() const;

    /// Load SRAM from .sav file (called automatically by loadFromFile).
    void loadSram();

    /// Persist SRAM to .sav file. Call on exit or periodically.
    void saveSram() const;

private:
    void initializeRam();

    std::vector<uint8_t> rom_;
    std::vector<uint8_t> ram_;
    std::string title_;
    std::string romPath_;

    uint8_t cartridgeType_ = 0;
    uint8_t romSizeCode_ = 0;
    uint8_t ramSizeCode_ = 0;

    bool ramEnabled_ = false;
    bool bankingModeSelect_ = false;
    uint8_t romBankLow5_ = 1;
    uint8_t bankHigh2_ = 0;
};

} // namespace gb
