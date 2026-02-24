# Emulate — Game Boy (DMG) Emulator

A cycle-accurate Game Boy (DMG) emulator written in C++20.

## Features

- **CPU**: Full SM83 instruction set with M-cycle–accurate timing
- **PPU**: Scanline renderer with background, window, and sprite support
- **APU**: 4-channel audio (2× square, wave, noise) with frame sequencer, sweep, envelope, and length counters
- **Timer**: Cycle-accurate DIV/TIMA with falling-edge detection
- **MBC1**: Bank switching with RAM banking mode
- **Battery saves**: Automatic `.sav` file persistence for battery-backed cartridges
- **SDL2 renderer**: Scalable window with audio output
- **Terminal renderer**: ncurses-based ASCII/color rendering (256-color, 8-color, and no-color modes)

## Dependencies

| Dependency | Required | Purpose |
|------------|----------|---------|
| **CMake** ≥ 3.16 | Yes | Build system |
| **C++20 compiler** (Clang 14+, GCC 11+) | Yes | Core emulator |
| **SDL2** | Optional | Graphical renderer + audio output |
| **ncurses** | Yes | Terminal renderer |

### macOS (Homebrew)

```bash
brew install cmake sdl2
# ncurses ships with macOS
```

### Ubuntu / Debian

```bash
sudo apt install cmake g++ libsdl2-dev libncurses-dev
```

## Building

```bash
git clone --recurse-submodules <repo-url>
cd Emulate
mkdir -p build && cd build
cmake ..
make -j
```

If you already cloned without `--recurse-submodules`:
```bash
git submodule update --init --recursive
```

CMake will automatically download the pre-built Mooneye test ROMs on first configure.

This produces:
- `emulate` — headless emulator (runs a ROM for N steps, prints serial output)
- `emulate_play` — graphical/terminal player
- `emulate_tests` — unit test suite
- `rom_regression` — Blargg/Mooneye test ROM runner

## Usage

```bash
# SDL2 graphical window (default scale 3×)
./emulate_play path/to/game.gb

# Larger window
./emulate_play path/to/game.gb --scale 5

# Terminal (ncurses) renderer
./emulate_play path/to/game.gb --ascii
```

## Controls

| Key | Game Boy |
|-----|----------|
| W/A/S/D | D-pad |
| P | A (run) |
| O | B (jump) |
| Enter | Start |
| Backspace | Select |
| +/- | Scale window up/down |
| Space | Pause / Resume |
| Escape / Y | Quit |

## Battery Saves

Cartridges with battery backup (MBC1+Battery, MBC3+Battery, etc.) automatically save RAM to a `.sav` file next to the ROM. Saves are written on exit and auto-saved every ~60 seconds.

## Test Suites

The emulator passes:
- All 11 Blargg `cpu_instrs` tests
- Blargg `instr_timing`
- All Blargg `mem_timing` tests
- 64+ Mooneye acceptance tests

Run tests:
```bash
cd build
./emulate_tests                    # unit tests
ctest                              # all tests (sets ROM paths automatically)
```

Test ROM sources (fetched as git submodules / CMake downloads):
- [Blargg's gb-test-roms](https://github.com/retrio/gb-test-roms) — submodule at `roms/gb-test-roms/`
- [Mooneye test suite](https://github.com/Gekkio/mooneye-test-suite) — submodule at `roms/mooneye-test-suite/`
- [Mooneye pre-built ROMs](https://gekkio.fi/files/mooneye-test-suite/) — downloaded by CMake to `roms/mooneye-built/`

## Project Structure

```
include/gb/    — public headers (apu.h, cartridge.h, cpu.h, emulator.h, mmu.h, ppu.h, timer.h)
src/gb/        — core emulator implementation
src/main.cpp   — headless CLI driver
src/play.cpp   — SDL2 + ncurses player
tests/         — unit tests and ROM regression harness
scripts/       — helper scripts
```

## License

This project is for personal/educational use.
