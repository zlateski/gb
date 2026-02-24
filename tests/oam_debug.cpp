#include <iostream>
#include <string>
#include "gb/emulator.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: oam_debug <rom>\n";
        return 1;
    }
    gb::Emulator emu;
    if (!emu.loadRom(argv[1])) {
        std::cerr << "Failed to load\n";
        return 1;
    }

    std::cout << "Cart type: 0x" << std::hex
              << static_cast<int>(emu.cartridge().cartridgeType()) << std::dec << "\n";

    for (int batch = 0; batch < 20; batch++) {
        emu.run(10000000, false);

        uint8_t status = emu.mmu().read8(0xA000);
        uint8_t sig1 = emu.mmu().read8(0xA001);
        uint8_t sig2 = emu.mmu().read8(0xA002);
        uint8_t sig3 = emu.mmu().read8(0xA003);

        std::cout << "Batch " << batch << " (" << (batch + 1) * 10 << "M): "
                  << "status=0x" << std::hex << static_cast<int>(status)
                  << " sig=" << static_cast<int>(sig1) << ","
                  << static_cast<int>(sig2) << "," << static_cast<int>(sig3)
                  << std::dec;

        const auto& serial = emu.mmu().serialOutput();
        if (!serial.empty()) {
            std::cout << " serial=" << serial.size() << "ch";
        }

        bool validSig = (sig1 == 0xDE && sig2 == 0xB0 && sig3 == 0x61);
        if (validSig) {
            std::cout << " [SIG OK]";
            std::string text;
            for (uint16_t a = 0xA004; a < 0xA100; a++) {
                uint8_t c = emu.mmu().read8(a);
                if (c == 0) break;
                text += static_cast<char>(c);
            }
            if (!text.empty()) {
                std::cout << " \"" << text << "\"";
            }
            if (status != 0x80) {
                std::cout << "\nResult: " << (status == 0 ? "PASSED" : "FAILED")
                          << " (code " << static_cast<int>(status) << ")\n";
                return status;
            }
        }
        std::cout << "\n";
    }
    std::cout << "Timeout\n";
    return 1;
}
