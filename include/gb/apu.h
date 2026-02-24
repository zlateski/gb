#pragma once

#include <array>
#include <cstdint>
#include <functional>

namespace gb {

class Mmu;

/// Game Boy APU — 4 channels mixed to stereo.
/// Clocked at T-cycle rate (4.194304 MHz).  The frame sequencer ticks
/// off DIV bit 4 falling edge (512 Hz).
class Apu {
public:
    static constexpr int kSampleRate = 44100;
    /// How many T-cycles per audio sample (approx).
    static constexpr double kCyclesPerSample = 4194304.0 / kSampleRate;

    /// Callback invoked each time a new stereo sample pair is ready.
    /// left, right are signed 16-bit.
    using SampleCallback = std::function<void(int16_t left, int16_t right)>;

    void reset();

    /// Tick the APU by `cycles` T-cycles.  Pass the current divCounter
    /// so the APU can track the DIV bit 12 falling edge per T-cycle.
    void tick(int cycles, uint16_t divCounter);

    /// Register read/write.  addr is 0xFF10–0xFF3F.
    [[nodiscard]] uint8_t readRegister(uint16_t addr) const;
    void writeRegister(uint16_t addr, uint8_t value);

    void setSampleCallback(SampleCallback cb) { sampleCallback_ = std::move(cb); }

private:
    // ── Frame sequencer ────────────────────────────────────────────────
    void clockFrameSequencer();
    void clockLength();
    void clockEnvelope();
    void clockSweep();

    // ── Channel 1: Square + sweep ──────────────────────────────────────
    struct Channel1 {
        // NR10–NR14
        uint8_t sweep = 0;        // NR10
        uint8_t duty = 0;         // NR11 duty+length
        uint8_t envelope = 0;     // NR12
        uint16_t freqRaw = 0;     // NR13 (lo) + NR14 (hi 3 bits)
        uint8_t control = 0;      // NR14 upper bits

        bool enabled = false;
        bool dacEnabled = false;
        int lengthCounter = 0;
        int freqTimer = 0;
        int dutyPos = 0;

        // Envelope
        int envVolume = 0;
        int envTimer = 0;
        bool envRunning = false;

        // Sweep
        bool sweepEnabled = false;
        int sweepTimer = 0;
        int sweepShadow = 0;
        bool sweepNegUsed = false;

        [[nodiscard]] uint8_t output() const;
        void trigger();
        void tickTimer();
    } ch1_;

    // ── Channel 2: Square ──────────────────────────────────────────────
    struct Channel2 {
        uint8_t duty = 0;         // NR21
        uint8_t envelope = 0;     // NR22
        uint16_t freqRaw = 0;     // NR23+NR24
        uint8_t control = 0;      // NR24

        bool enabled = false;
        bool dacEnabled = false;
        int lengthCounter = 0;
        int freqTimer = 0;
        int dutyPos = 0;

        int envVolume = 0;
        int envTimer = 0;
        bool envRunning = false;

        [[nodiscard]] uint8_t output() const;
        void trigger();
        void tickTimer();
    } ch2_;

    // ── Channel 3: Wave ────────────────────────────────────────────────
    struct Channel3 {
        uint8_t dacPower = 0;     // NR30
        uint8_t length = 0;       // NR31
        uint8_t volume = 0;       // NR32
        uint16_t freqRaw = 0;     // NR33+NR34
        uint8_t control = 0;      // NR34

        bool enabled = false;
        bool dacEnabled = false;
        int lengthCounter = 0;
        int freqTimer = 0;
        int wavePos = 0;
        uint8_t sampleBuffer = 0;

        std::array<uint8_t, 16> waveRam{};

        [[nodiscard]] uint8_t output() const;
        void trigger();
        void tickTimer();
    } ch3_;

    // ── Channel 4: Noise ───────────────────────────────────────────────
    struct Channel4 {
        uint8_t length = 0;       // NR41
        uint8_t envelope = 0;     // NR42
        uint8_t poly = 0;         // NR43
        uint8_t control = 0;      // NR44

        bool enabled = false;
        bool dacEnabled = false;
        int lengthCounter = 0;
        int freqTimer = 0;
        uint16_t lfsr = 0x7FFF;

        int envVolume = 0;
        int envTimer = 0;
        bool envRunning = false;

        [[nodiscard]] uint8_t output() const;
        void trigger();
        void tickTimer();
    } ch4_;

    // ── Master ─────────────────────────────────────────────────────────
    uint8_t nr50_ = 0; // Master volume / VIN
    uint8_t nr51_ = 0; // Sound panning
    uint8_t nr52_ = 0; // Sound on/off

    bool powerOn_ = true;
    int frameSeqStep_ = 0;

    // Down-sampling accumulator
    double sampleAccum_ = 0.0;

    // High-pass filter state (removes DC offset)
    float hpfCapL_ = 0.0f, hpfCapR_ = 0.0f;
    float hpfPrevL_ = 0.0f, hpfPrevR_ = 0.0f;

    // Low-pass filter state (smooths harsh square edges like real DAC)
    float lpfL_ = 0.0f, lpfR_ = 0.0f;

    // Sample accumulator for band-limited downsampling
    float accumL_ = 0.0f, accumR_ = 0.0f;
    int accumCount_ = 0;

    // Tracks the previous divCounter to detect bit-12 edges per T-cycle
    uint16_t prevDivCounter_ = 0;

    SampleCallback sampleCallback_;

    // Read masks for NR1x-NR5x (OR'd on read)
    static constexpr uint8_t kReadMask[0x30] = {
        // FF10-FF14: NR10-NR14
        0x80, 0x3F, 0x00, 0xFF, 0xBF,
        // FF15-FF19: NR20-NR24
        0xFF, 0x3F, 0x00, 0xFF, 0xBF,
        // FF1A-FF1E: NR30-NR34
        0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
        // FF1F-FF23: NR40-NR44
        0xFF, 0xFF, 0x00, 0x00, 0xBF,
        // FF24-FF26: NR50-NR52
        0x00, 0x00, 0x70,
        // FF27-FF2F: unused
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        // FF30-FF3F: wave RAM (no mask)
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };

    static constexpr uint8_t kDutyTable[4][8] = {
        {0, 0, 0, 0, 0, 0, 0, 1}, // 12.5%
        {1, 0, 0, 0, 0, 0, 0, 1}, // 25%
        {1, 0, 0, 0, 0, 1, 1, 1}, // 50%
        {0, 1, 1, 1, 1, 1, 1, 0}, // 75%
    };
};

} // namespace gb
