#include "gb/cartridge.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>

namespace gb {
namespace {

size_t romBankCountFromCode(uint8_t code) {
    switch (code) {
    case 0x00:
        return 2;
    case 0x01:
        return 4;
    case 0x02:
        return 8;
    case 0x03:
        return 16;
    case 0x04:
        return 32;
    case 0x05:
        return 64;
    case 0x06:
        return 128;
    case 0x07:
        return 256;
    case 0x08:
        return 512;
    case 0x52:
        return 72;
    case 0x53:
        return 80;
    case 0x54:
        return 96;
    default:
        return 0;
    }
}

size_t ramSizeFromCode(uint8_t code) {
    switch (code) {
    case 0x00:
        return 0;
    case 0x01:
        return 2 * 1024;
    case 0x02:
        return 8 * 1024;
    case 0x03:
        return 32 * 1024;
    case 0x04:
        return 128 * 1024;
    case 0x05:
        return 64 * 1024;
    default:
        return 0;
    }
}

} // namespace

bool Cartridge::loadFromFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }

    rom_.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (rom_.size() < 0x150) {
        rom_.clear();
        return false;
    }

    romPath_ = path;
    cartridgeType_ = rom_[0x0147];
    romSizeCode_ = rom_[0x0148];
    ramSizeCode_ = rom_[0x0149];

    title_.clear();
    for (size_t i = 0x0134; i <= 0x0143; ++i) {
        uint8_t ch = rom_[i];
        if (ch == 0) {
            break;
        }
        title_.push_back(static_cast<char>(ch));
    }

    // Detect mapper type.
    if (cartridgeType_ >= 0x01 && cartridgeType_ <= 0x03) {
        mapper_ = MapperType::MBC1;
    } else if (cartridgeType_ == 0x00 && rom_.size() > 0x8000) {
        // Bootleg multicart: header says ROM-only but actual ROM is larger.
        mapper_ = MapperType::Multicart;
    } else {
        mapper_ = MapperType::None;
    }

    initializeRam();

    // Load battery-backed SRAM from .sav file if present.
    loadSram();

    ramEnabled_ = false;
    bankingModeSelect_ = false;
    romBankLow5_ = 1;
    bankHigh2_ = 0;
    multicartBase_ = 0;
    multicartBank_ = 1;

    return true;
}

bool Cartridge::isLoaded() const {
    return !rom_.empty();
}

uint8_t Cartridge::readRom(uint16_t addr) const {
    if (rom_.empty()) {
        return 0xFF;
    }

    const size_t numBanks = std::max<size_t>(1, rom_.size() / 0x4000);

    if (mapper_ == MapperType::Multicart) {
        // Menu mode: base selects 32KB page, multicartBank_ selects within.
        if (addr < 0x4000) {
            size_t bank = static_cast<size_t>(multicartBase_) % numBanks;
            size_t offset = bank * 0x4000 + addr;
            return rom_[offset % rom_.size()];
        }
        size_t bank = (static_cast<size_t>(multicartBase_) + multicartBank_) % numBanks;
        size_t offset = bank * 0x4000 + (addr - 0x4000);
        return rom_[offset % rom_.size()];
    }

    // MBC1 (or Multicart after game select — multicartBase_ offsets all banks).
    if (addr < 0x4000) {
        size_t bank = multicartBase_;
        if (mapper_ == MapperType::MBC1 && bankingModeSelect_) {
            bank += (static_cast<size_t>(bankHigh2_) << 5);
        }
        bank %= numBanks;
        size_t offset = bank * 0x4000 + addr;
        return rom_[offset % rom_.size()];
    }

    size_t bank = static_cast<size_t>(multicartBase_) + 1;
    if (mapper_ == MapperType::MBC1) {
        bank = static_cast<size_t>(multicartBase_) +
               ((static_cast<size_t>(bankHigh2_) << 5) | romBankLow5_);
        bank %= numBanks;
        if (bank == multicartBase_) {
            bank = multicartBase_ + 1;
        }
    }

    size_t offset = bank * 0x4000 + (addr - 0x4000);
    return rom_[offset % rom_.size()];
}

void Cartridge::writeRom(uint16_t addr, uint8_t value) {
    if (mapper_ == MapperType::Multicart) {
        if (addr <= 0x1FFF) {
            // Base bank register: selects the 32KB game page.
            // A non-zero value latches the game and switches to MBC1 mode
            // so the selected game's own MBC1 writes work normally.
            multicartBase_ = value;
            if (value != 0) {
                mapper_ = MapperType::MBC1;
                romBankLow5_ = 1;
                bankHigh2_ = 0;
                ramEnabled_ = false;
                bankingModeSelect_ = false;
            }
            return;
        }
        if (addr <= 0x3FFF) {
            // Bank select within current game page (4-bit, MBC1M-style).
            multicartBank_ = value & 0x0F;
            if (multicartBank_ == 0) {
                multicartBank_ = 1;
            }
            return;
        }
        return;
    }

    if (mapper_ != MapperType::MBC1) {
        return;
    }

    if (addr <= 0x1FFF) {
        ramEnabled_ = ((value & 0x0F) == 0x0A);
        return;
    }

    if (addr <= 0x3FFF) {
        romBankLow5_ = value & 0x1F;
        if (romBankLow5_ == 0) {
            romBankLow5_ = 1;
        }
        return;
    }

    if (addr <= 0x5FFF) {
        bankHigh2_ = value & 0x03;
        return;
    }

    if (addr <= 0x7FFF) {
        bankingModeSelect_ = (value & 0x01) != 0;
    }
}

uint8_t Cartridge::readRam(uint16_t addr) const {
    if (ram_.empty()) {
        return 0xFF;
    }

    if (!ramEnabled_ && mapper_ == MapperType::MBC1) {
        return 0xFF;
    }

    size_t index = addr - 0xA000;
    if (mapper_ == MapperType::MBC1 && bankingModeSelect_) {
        index += static_cast<size_t>(bankHigh2_) * 0x2000;
    }

    return ram_[index % ram_.size()];
}

void Cartridge::writeRam(uint16_t addr, uint8_t value) {
    if (ram_.empty()) {
        return;
    }

    if (!ramEnabled_ && mapper_ == MapperType::MBC1) {
        return;
    }

    size_t index = addr - 0xA000;
    if (mapper_ == MapperType::MBC1 && bankingModeSelect_) {
        index += static_cast<size_t>(bankHigh2_) * 0x2000;
    }

    ram_[index % ram_.size()] = value;
}

const std::string& Cartridge::title() const {
    return title_;
}

uint8_t Cartridge::cartridgeType() const {
    return cartridgeType_;
}

bool Cartridge::hasBattery() const {
    switch (cartridgeType_) {
    case 0x03: // MBC1+RAM+Battery
    case 0x06: // MBC2+Battery
    case 0x09: // ROM+RAM+Battery
    case 0x0D: // MMM01+RAM+Battery
    case 0x0F: // MBC3+Timer+Battery
    case 0x10: // MBC3+Timer+RAM+Battery
    case 0x13: // MBC3+RAM+Battery
    case 0x1B: // MBC5+RAM+Battery
    case 0x1E: // MBC5+Rumble+RAM+Battery
    case 0x22: // MBC7+Sensor+Rumble+RAM+Battery
    case 0xFF: // HuC1+RAM+Battery
        return true;
    default:
        return false;
    }
}

std::string Cartridge::savePath() const {
    if (romPath_.empty()) return {};
    // Replace extension with .sav
    std::string path = romPath_;
    auto dot = path.rfind('.');
    if (dot != std::string::npos) {
        path = path.substr(0, dot);
    }
    path += ".sav";
    return path;
}

void Cartridge::loadSram() {
    if (!hasBattery() || ram_.empty()) return;

    std::string path = savePath();
    if (path.empty()) return;

    std::ifstream file(path, std::ios::binary);
    if (!file) return; // no save file yet — that's fine

    std::vector<uint8_t> data{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()};

    // Only load if the size matches the expected RAM size.
    if (data.size() == ram_.size()) {
        ram_ = std::move(data);
    }
}

void Cartridge::saveSram() const {
    if (!hasBattery() || ram_.empty()) return;

    std::string path = savePath();
    if (path.empty()) return;

    std::ofstream file(path, std::ios::binary);
    if (!file) return;

    file.write(reinterpret_cast<const char*>(ram_.data()),
               static_cast<std::streamsize>(ram_.size()));
}

void Cartridge::initializeRam() {
    size_t ramSize = ramSizeFromCode(ramSizeCode_);
    size_t expectedRomBanks = romBankCountFromCode(romSizeCode_);

    // Don't resize multicart ROMs based on header — the header lies.
    if (mapper_ != MapperType::Multicart &&
        expectedRomBanks != 0 && rom_.size() < expectedRomBanks * 0x4000) {
        rom_.resize(expectedRomBanks * 0x4000, 0xFF);
    }

    ram_.assign(ramSize, 0x00);
}

} // namespace gb
