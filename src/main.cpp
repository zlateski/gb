#include <cstdlib>
#include <iostream>
#include <string>

#include "gb/emulator.h"

namespace {

void printUsage(const char* argv0) {
    std::cerr << "Usage: " << argv0 << " <rom.gb> [--trace] [--steps N] [--frame-out FILE] [--serial]\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    std::string romPath;
    std::string frameOut;
    bool trace = false;
    bool printSerial = false;
    uint64_t steps = 200000;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--trace") {
            trace = true;
            continue;
        }

        if (arg == "--serial") {
            printSerial = true;
            continue;
        }

        if (arg == "--steps") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for --steps\n";
                return EXIT_FAILURE;
            }
            steps = std::strtoull(argv[++i], nullptr, 10);
            continue;
        }

        if (arg == "--frame-out") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for --frame-out\n";
                return EXIT_FAILURE;
            }
            frameOut = argv[++i];
            continue;
        }

        if (romPath.empty()) {
            romPath = arg;
            continue;
        }

        std::cerr << "Unknown argument: " << arg << '\n';
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    if (romPath.empty()) {
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    gb::Emulator emulator;
    if (!emulator.loadRom(romPath)) {
        std::cerr << "Failed to load ROM: " << romPath << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "Loaded ROM: " << emulator.cartridge().title() << " (type 0x"
              << std::hex << static_cast<int>(emulator.cartridge().cartridgeType()) << std::dec << ")\n";

    emulator.run(steps, trace);

    if (!frameOut.empty()) {
        if (!emulator.writeFramebufferPgm(frameOut)) {
            std::cerr << "Failed to write framebuffer to " << frameOut << '\n';
            return EXIT_FAILURE;
        }
        std::cout << "Wrote framebuffer to " << frameOut << '\n';
    }

    if (printSerial) {
        std::cout << emulator.mmu().serialOutput();
        if (!emulator.mmu().serialOutput().empty()) {
            std::cout << '\n';
        }
    }

    return EXIT_SUCCESS;
}
