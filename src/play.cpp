// Game Boy emulator player with SDL2 graphical and ASCII terminal renderers.
//
// Usage:
//   emulate_play <rom.gb> [--ascii] [--scale N]
//
// Keyboard controls (same in both modes):
//   W/A/S/D     = D-pad (Up/Left/Down/Right)
//   O           = B (jump)
//   P           = A (run)
//   Enter       = Start
//   Backspace   = Select
//   +/-         = Scale window up/down
//   Space       = Pause/Resume emulation
//   Escape / Y  = Quit

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#include "gb/apu.h"
#include "gb/cartridge.h"
#include "gb/emulator.h"
#include "gb/ppu.h"

// ── Forward declarations ────────────────────────────────────────────────────

static void runSdl(gb::Emulator& emu, int scale);
static void runAscii(gb::Emulator& emu);

// ── SDL2 renderer ───────────────────────────────────────────────────────────

#ifndef NO_SDL

#include <SDL.h>

// ── Lock-free stereo ring buffer for audio ──────────────────────────────────

struct AudioRing {
    // Must be power of 2.  ~186ms buffer at 44100 Hz.
    static constexpr int kCapacity = 8192;
    int16_t buf[kCapacity * 2]; // interleaved L, R
    std::atomic<int> writePos{0};
    std::atomic<int> readPos{0};

    int available() const {
        int w = writePos.load(std::memory_order_acquire);
        int r = readPos.load(std::memory_order_acquire);
        return (w - r + kCapacity) % kCapacity;
    }

    int freeSpace() const {
        return kCapacity - 1 - available();
    }

    void push(int16_t left, int16_t right) {
        int w = writePos.load(std::memory_order_relaxed);
        int next = (w + 1) % kCapacity;
        if (next == readPos.load(std::memory_order_acquire)) return; // full, drop
        buf[w * 2]     = left;
        buf[w * 2 + 1] = right;
        writePos.store(next, std::memory_order_release);
    }

    bool pop(int16_t& left, int16_t& right) {
        int r = readPos.load(std::memory_order_relaxed);
        if (r == writePos.load(std::memory_order_acquire)) return false; // empty
        left  = buf[r * 2];
        right = buf[r * 2 + 1];
        readPos.store((r + 1) % kCapacity, std::memory_order_release);
        return true;
    }
};

static AudioRing sAudioRing;

static void sdlAudioCallback(void* /*userdata*/, Uint8* stream, int len) {
    auto* out = reinterpret_cast<int16_t*>(stream);
    int samples = len / 4; // 2 channels × 2 bytes
    for (int i = 0; i < samples; ++i) {
        int16_t l, r;
        if (sAudioRing.pop(l, r)) {
            out[i * 2]     = l;
            out[i * 2 + 1] = r;
        } else {
            out[i * 2]     = 0;
            out[i * 2 + 1] = 0;
        }
    }
}

// Map SDL scancodes to GB joypad bits.
// Directions: bit0=Right, bit1=Left, bit2=Up, bit3=Down
// Buttons:    bit0=A, bit1=B, bit2=Select, bit3=Start
//
// When opposing directions are both held, last-pressed wins (like a real d-pad
// where you can't physically press both left and right).

// Track which direction was pressed most recently on each axis.
// 0 = neither, +1 = right/down, -1 = left/up.
static int sLastHoriz = 0; // +1 = right, -1 = left
static int sLastVert  = 0; // +1 = down,  -1 = up

static void pollSdlInput(gb::Emulator& emu, bool& quit,
                         SDL_Window* window, int& scale,
                         bool& paused) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) {
            quit = true;
            return;
        }
        if (ev.type == SDL_KEYDOWN && ev.key.repeat == 0) {
            // Track direction press order for last-pressed-wins behaviour
            switch (ev.key.keysym.scancode) {
                case SDL_SCANCODE_D: sLastHoriz =  1; break;
                case SDL_SCANCODE_A: sLastHoriz = -1; break;
                case SDL_SCANCODE_S: sLastVert  =  1; break;
                case SDL_SCANCODE_W: sLastVert  = -1; break;
                default: break;
            }
            // Space = pause toggle
            if (ev.key.keysym.scancode == SDL_SCANCODE_SPACE) {
                paused = !paused;
                if (paused)
                    SDL_SetWindowTitle(window, "Game Boy – Emulate [PAUSED]");
                else
                    SDL_SetWindowTitle(window, "Game Boy – Emulate");
            }
            // +/- to resize window
            auto sym = ev.key.keysym.sym;
            if (sym == SDLK_EQUALS || sym == SDLK_PLUS ||
                sym == SDLK_KP_PLUS) {
                if (scale < 10) {
                    ++scale;
                    SDL_SetWindowSize(window,
                        gb::Ppu::kWidth * scale,
                        gb::Ppu::kHeight * scale);
                }
            } else if (sym == SDLK_MINUS || sym == SDLK_KP_MINUS) {
                if (scale > 1) {
                    --scale;
                    SDL_SetWindowSize(window,
                        gb::Ppu::kWidth * scale,
                        gb::Ppu::kHeight * scale);
                }
            }
        }
    }

    const uint8_t* keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_ESCAPE] || keys[SDL_SCANCODE_Y]) {
        quit = true;
        return;
    }

    uint8_t dirs = 0;
    uint8_t btns = 0;

    // Horizontal: if both held, last-pressed wins; if only one, use that.
    bool heldRight = keys[SDL_SCANCODE_D];
    bool heldLeft  = keys[SDL_SCANCODE_A];
    if (heldRight && heldLeft) {
        if (sLastHoriz > 0) dirs |= 0x01;      // Right
        else                dirs |= 0x02;       // Left
    } else {
        if (heldRight) { dirs |= 0x01; sLastHoriz =  1; }
        if (heldLeft)  { dirs |= 0x02; sLastHoriz = -1; }
    }

    // Vertical: same logic
    bool heldDown = keys[SDL_SCANCODE_S];
    bool heldUp   = keys[SDL_SCANCODE_W];
    if (heldDown && heldUp) {
        if (sLastVert > 0) dirs |= 0x08;       // Down
        else               dirs |= 0x04;       // Up
    } else {
        if (heldDown) { dirs |= 0x08; sLastVert =  1; }
        if (heldUp)   { dirs |= 0x04; sLastVert = -1; }
    }

    if (keys[SDL_SCANCODE_P])         btns |= 0x01; // A (run)
    if (keys[SDL_SCANCODE_O])         btns |= 0x02; // B (jump)
    if (keys[SDL_SCANCODE_BACKSPACE]) btns |= 0x04; // Select
    if (keys[SDL_SCANCODE_RETURN])    btns |= 0x08; // Start

    emu.setJoypadState(dirs, btns);
}

// GB shade (0-3) → grayscale ARGB
static uint32_t shadeToArgb(uint8_t shade) {
    static constexpr uint32_t kPalette[4] = {
        0xFFE0F8D0, // 0 = lightest (greenish white)
        0xFF88C070, // 1
        0xFF346856, // 2
        0xFF081820, // 3 = darkest
    };
    return kPalette[shade & 3];
}

static void runSdl(gb::Emulator& emu, int scale) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << '\n';
        return;
    }

    // ── Audio setup ──
    SDL_AudioSpec want{}, have{};
    want.freq = gb::Apu::kSampleRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = sdlAudioCallback;

    SDL_AudioDeviceID audioDev = SDL_OpenAudioDevice(
        nullptr, 0, &want, &have, 0);
    if (audioDev == 0) {
        std::cerr << "Warning: SDL audio failed: " << SDL_GetError() << '\n';
    }

    // Wire APU sample output → ring buffer
    emu.apu().setSampleCallback([](int16_t left, int16_t right) {
        sAudioRing.push(left, right);
    });

    if (audioDev) SDL_PauseAudioDevice(audioDev, 0); // start playback

    const int winW = gb::Ppu::kWidth * scale;
    const int winH = gb::Ppu::kHeight * scale;

    SDL_Window* window = SDL_CreateWindow(
        "Game Boy – Emulate",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        winW, winH, SDL_WINDOW_SHOWN);
    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return;
    }

    SDL_Renderer* renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        // fallback without vsync
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    }
    if (!renderer) {
        std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << '\n';
        SDL_DestroyWindow(window);
        SDL_Quit();
        return;
    }

    SDL_Texture* texture = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        gb::Ppu::kWidth, gb::Ppu::kHeight);
    if (!texture) {
        std::cerr << "SDL_CreateTexture failed: " << SDL_GetError() << '\n';
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return;
    }

    using Clock = std::chrono::steady_clock;
    constexpr auto kFrameTime = std::chrono::microseconds(16742); // ~59.73 Hz

    bool quit = false;
    bool paused = false;
    int framesSinceAutoSave = 0;
    constexpr int kAutoSaveInterval = 3600; // ~60 seconds at ~60 fps
    while (!quit) {
        auto frameStart = Clock::now();

        pollSdlInput(emu, quit, window, scale, paused);
        if (quit) break;

        if (!paused) {
            emu.stepFrame();

            // Periodic auto-save for battery-backed cartridges
            if (++framesSinceAutoSave >= kAutoSaveInterval) {
                framesSinceAutoSave = 0;
                emu.cartridge().saveSram();
            }
        } else {
            // While paused, still need to sleep to avoid busy-spinning
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }

        // Blit framebuffer → texture
        const auto& fb = emu.ppu().framebuffer();
        uint32_t* pixels = nullptr;
        int pitch = 0;
        SDL_LockTexture(texture, nullptr, reinterpret_cast<void**>(&pixels), &pitch);
        for (int i = 0; i < gb::Ppu::kWidth * gb::Ppu::kHeight; ++i) {
            pixels[i] = shadeToArgb(fb[i]);
        }
        SDL_UnlockTexture(texture);

        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        // Frame limiter: sync to audio buffer level.
        // Target keeping ~2048 samples in the ring buffer.
        // If we have too many, sleep longer; too few, skip sleep.
        auto elapsed = Clock::now() - frameStart;
        int buffered = sAudioRing.available();
        if (buffered > 3072) {
            // Buffer is getting full — slow down a bit
            auto extra = std::chrono::microseconds(2000);
            if (elapsed < kFrameTime + extra) {
                std::this_thread::sleep_for(kFrameTime + extra - elapsed);
            }
        } else if (buffered < 1024) {
            // Buffer is draining — don't sleep, keep emulating
        } else {
            // Normal pacing
            if (elapsed < kFrameTime) {
                std::this_thread::sleep_for(kFrameTime - elapsed);
            }
        }
    }

    if (audioDev) {
        SDL_PauseAudioDevice(audioDev, 1);
        SDL_CloseAudioDevice(audioDev);
    }

    // Save battery-backed SRAM on exit
    emu.cartridge().saveSram();

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

#else // NO_SDL

static void runSdl(gb::Emulator&, int) {
    std::cerr << "SDL2 renderer not available (built with NO_SDL).\n";
}

#endif // NO_SDL

// ── Ncurses terminal renderer ──────────────────────────────────────────────

// Uses ncurses with color pairs and half-block characters (▀) to pack
// two pixel rows per terminal row. Renders at ~30 FPS.

#include <curses.h>
#include <locale.h>

// GB has 4 shades (0=lightest … 3=darkest). With half-blocks we need
// a color pair for every (top_shade, bottom_shade) combination = 16 pairs.

// Color mode detected at runtime
enum class ColorMode { kNone, kBasic, k256 };
static ColorMode sColorMode = ColorMode::kNone;

// 256-color palette indices (grayscale ramp)
static constexpr int kShade256[4] = { 255, 249, 243, 232 };
// Basic 8-color mapping: shade 0→WHITE, 1→CYAN, 2→BLUE, 3→BLACK
static constexpr int kShade8[4] = { COLOR_WHITE, COLOR_CYAN, COLOR_BLUE, COLOR_BLACK };

static int colorPairIndex(int topShade, int botShade) {
    return 1 + topShade * 4 + botShade; // pairs 1..16
}

// ASCII shade characters for no-color fallback (2 rows packed as chars)
static constexpr const char* kShadeChar[4] = { " ", ".", "o", "@" };

static void initColors() {
    if (!has_colors()) {
        sColorMode = ColorMode::kNone;
        return;
    }
    start_color();
    use_default_colors();

    const int* palette;
    if (COLORS >= 256) {
        sColorMode = ColorMode::k256;
        palette = kShade256;
    } else {
        sColorMode = ColorMode::kBasic;
        palette = kShade8;
    }

    for (int t = 0; t < 4; ++t) {
        for (int b = 0; b < 4; ++b) {
            init_pair(static_cast<short>(colorPairIndex(t, b)),
                      static_cast<short>(palette[t]),
                      static_cast<short>(palette[b]));
        }
    }
}

// Key indices for hold-state tracking
enum KeyIdx : int {
    kKeyRight = 0, kKeyLeft, kKeyUp, kKeyDown,
    kKeyA, kKeyB, kKeySelect, kKeyStart,
    kKeyCount
};

static void runAscii(gb::Emulator& emu) {
    setlocale(LC_ALL, "");

    initscr();
    cbreak();
    noecho();
    nodelay(stdscr, TRUE);
    keypad(stdscr, TRUE);
    curs_set(0);

    initColors();

    using Clock = std::chrono::steady_clock;
    constexpr auto kFrameTime = std::chrono::microseconds(16742); // ~59.73 Hz
    constexpr int kRenderEvery = 4; // terminal update every 4th frame (~15 FPS)

    // Downsampled: 80×72 (each cell = 2×2 GB pixels)
    constexpr int kCols = gb::Ppu::kWidth / 2;    // 80
    constexpr int kRows = gb::Ppu::kHeight / 2;   // 72

    int termRows, termCols;
    getmaxyx(stdscr, termRows, termCols);
    const int offsetY = std::max(0, (termRows - kRows) / 2);
    const int offsetX = std::max(0, (termCols - kCols) / 2);

    if (termCols < kCols || termRows < kRows) {
        endwin();
        std::cerr << "Terminal too small: need at least " << kCols << "x"
                  << kRows << " but have " << termCols << "x" << termRows << ".\n";
        return;
    }

    // Pre-compute shade → chtype lookup (space+BG color, or density char)
    chtype shadeCh[4];
    if (sColorMode != ColorMode::kNone) {
        for (int s = 0; s < 4; ++s)
            shadeCh[s] = ' ' | COLOR_PAIR(colorPairIndex(0, s));
    } else {
        shadeCh[0] = ' ';
        shadeCh[1] = '.';
        shadeCh[2] = 'o';
        shadeCh[3] = '#';
    }

    constexpr int kHoldFrames = 120; // ~2s at 60fps – long enough for terminal key repeat to keep refreshing
    int holdCounters[kKeyCount] = {};

    // Previous frame for dirty-row detection
    uint8_t prevShade[kRows][kCols];
    std::memset(prevShade, 0xFF, sizeof(prevShade)); // force full draw first time

    int frameCount = 0;
    bool quit = false;
    bool paused = false;
    int framesSinceAutoSave2 = 0;
    constexpr int kAutoSaveInterval2 = 3600; // ~60s at ~60 fps

    while (!quit) {
        auto frameStart = Clock::now();

        // ── Input ──
        int ch;
        while ((ch = getch()) != ERR) {
            switch (ch) {
                case 'y': case 'Y': case 27: quit = true; break;
                // Opposing direction cancels the other (last-pressed wins)
                case 'w': case 'W':
                    holdCounters[kKeyUp]   = kHoldFrames;
                    holdCounters[kKeyDown] = 0;
                    break;
                case 's': case 'S':
                    holdCounters[kKeyDown] = kHoldFrames;
                    holdCounters[kKeyUp]   = 0;
                    break;
                case 'a': case 'A':
                    holdCounters[kKeyLeft]  = kHoldFrames;
                    holdCounters[kKeyRight] = 0;
                    break;
                case 'd': case 'D':
                    holdCounters[kKeyRight] = kHoldFrames;
                    holdCounters[kKeyLeft]  = 0;
                    break;
                case 'p': case 'P':   holdCounters[kKeyA]      = kHoldFrames; break;
                case 'o': case 'O':   holdCounters[kKeyB]      = kHoldFrames; break;
                case ' ':             paused = !paused; break;
                case KEY_BACKSPACE:
                case 127: case 8:     holdCounters[kKeySelect]  = kHoldFrames; break;
                case '\n': case '\r':
                case KEY_ENTER:       holdCounters[kKeyStart]   = kHoldFrames; break;
                default: break;
            }
        }
        if (quit) break;

        uint8_t dirs = 0, btns = 0;
        if (holdCounters[kKeyRight]  > 0) { dirs |= 0x01; --holdCounters[kKeyRight]; }
        if (holdCounters[kKeyLeft]   > 0) { dirs |= 0x02; --holdCounters[kKeyLeft]; }
        if (holdCounters[kKeyUp]     > 0) { dirs |= 0x04; --holdCounters[kKeyUp]; }
        if (holdCounters[kKeyDown]   > 0) { dirs |= 0x08; --holdCounters[kKeyDown]; }
        if (holdCounters[kKeyA]      > 0) { btns |= 0x01; --holdCounters[kKeyA]; }
        if (holdCounters[kKeyB]      > 0) { btns |= 0x02; --holdCounters[kKeyB]; }
        if (holdCounters[kKeySelect] > 0) { btns |= 0x04; --holdCounters[kKeySelect]; }
        if (holdCounters[kKeyStart]  > 0) { btns |= 0x08; --holdCounters[kKeyStart]; }
        emu.setJoypadState(dirs, btns);

        if (paused) {
            // Still update screen but don't emulate
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }

        // ── Emulate one GB frame ──
        emu.stepFrame();

        // Periodic auto-save for battery-backed cartridges
        if (++framesSinceAutoSave2 >= kAutoSaveInterval2) {
            framesSinceAutoSave2 = 0;
            emu.cartridge().saveSram();
        }

        // ── Render every Nth frame ──
        if (++frameCount % kRenderEvery == 0) {
            const auto& fb = emu.ppu().framebuffer();
            chtype rowBuf[kCols];
            bool anyDirty = false;

            for (int r = 0; r < kRows; ++r) {
                const int py = r * 2;
                // Downsample 2×2 block → single shade
                uint8_t rowShade[kCols];
                for (int c = 0; c < kCols; ++c) {
                    const int px = c * 2;
                    int sum = (fb[py * 160 + px] & 3)
                            + (fb[py * 160 + px + 1] & 3)
                            + (fb[(py + 1) * 160 + px] & 3)
                            + (fb[(py + 1) * 160 + px + 1] & 3);
                    rowShade[c] = static_cast<uint8_t>((sum + 2) / 4);
                }

                // Skip unchanged rows
                if (std::memcmp(rowShade, prevShade[r], kCols) == 0)
                    continue;
                std::memcpy(prevShade[r], rowShade, kCols);
                anyDirty = true;

                for (int c = 0; c < kCols; ++c)
                    rowBuf[c] = shadeCh[rowShade[c]];
                mvaddchnstr(offsetY + r, offsetX, rowBuf, kCols);
            }

            if (anyDirty)
                refresh();
        }

        // ── Frame limiter (real-time ~59.73 Hz) ──
        auto elapsed = Clock::now() - frameStart;
        if (elapsed < kFrameTime) {
            std::this_thread::sleep_for(kFrameTime - elapsed);
        }
    }

    endwin();

    // Save battery-backed SRAM on exit
    emu.cartridge().saveSram();
}

// ── Main ────────────────────────────────────────────────────────────────────

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: emulate_play <rom.gb> [--ascii] [--scale N]\n"
                  << "\nKeyboard:\n"
                  << "  WASD = D-pad,  P = A (run),  O = B (jump)\n"
                  << "  Enter = Start,  Backspace = Select\n"
                  << "  +/- = Scale window,  Space = Pause,  Escape/Y = Quit\n";
        return EXIT_FAILURE;
    }

    std::string romPath;
    bool ascii = false;
    int scale = 3;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--ascii") == 0) {
            ascii = true;
        } else if (std::strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            scale = std::atoi(argv[++i]);
            if (scale < 1) scale = 1;
            if (scale > 10) scale = 10;
        } else if (argv[i][0] != '-') {
            romPath = argv[i];
        } else {
            std::cerr << "Unknown option: " << argv[i] << '\n';
            return EXIT_FAILURE;
        }
    }

    if (romPath.empty()) {
        std::cerr << "No ROM file specified.\n";
        return EXIT_FAILURE;
    }

    gb::Emulator emu;
    if (!emu.loadRom(romPath)) {
        std::cerr << "Failed to load ROM: " << romPath << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "Loaded: " << emu.cartridge().title()
              << " (type 0x" << std::hex
              << static_cast<int>(emu.cartridge().cartridgeType())
              << std::dec << ")\n";

    if (emu.cartridge().hasBattery()) {
        std::cout << "Battery save: " << emu.cartridge().savePath() << '\n';
    }

    if (ascii) {
        std::cout << "Starting terminal renderer (80x72). Press Y or Esc to quit.\n";
        std::this_thread::sleep_for(std::chrono::seconds(1));
        // Clear screen before starting
        std::cout << "\033[2J\033[H";
        std::cout.flush();
        runAscii(emu);
    } else {
        runSdl(emu, scale);
    }

    return EXIT_SUCCESS;
}
