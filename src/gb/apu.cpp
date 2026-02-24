#include "gb/apu.h"

#include <algorithm>
#include <cstring>

namespace gb {

// ── Duty table for square channels ─────────────────────────────────────────

// ── Channel 1 ──────────────────────────────────────────────────────────────

uint8_t Apu::Channel1::output() const {
    if (!enabled || !dacEnabled) return 0;
    return kDutyTable[(duty >> 6) & 3][dutyPos] ? static_cast<uint8_t>(envVolume) : 0;
}

void Apu::Channel1::trigger() {
    enabled = true;
    if (lengthCounter == 0) lengthCounter = 64;

    freqTimer = (2048 - freqRaw) * 4;
    envVolume = (envelope >> 4) & 0x0F;
    envTimer = envelope & 0x07;
    envRunning = true;

    // Sweep
    sweepShadow = static_cast<int>(freqRaw);
    sweepTimer = (sweep >> 4) & 0x07;
    if (sweepTimer == 0) sweepTimer = 8;
    sweepNegUsed = false;
    sweepEnabled = (sweepTimer != 8) || ((sweep & 0x07) != 0);

    // If sweep shift is non-zero, do an overflow check immediately
    if ((sweep & 0x07) != 0) {
        int shift = sweep & 0x07;
        int delta = sweepShadow >> shift;
        if (sweep & 0x08) {
            delta = -delta;
            sweepNegUsed = true;
        }
        int newFreq = sweepShadow + delta;
        if (newFreq > 2047) {
            enabled = false;
        }
    }

    dacEnabled = (envelope & 0xF8) != 0;
    if (!dacEnabled) enabled = false;
}

void Apu::Channel1::tickTimer() {
    if (--freqTimer <= 0) {
        freqTimer = (2048 - freqRaw) * 4;
        dutyPos = (dutyPos + 1) & 7;
    }
}

// ── Channel 2 ──────────────────────────────────────────────────────────────

uint8_t Apu::Channel2::output() const {
    if (!enabled || !dacEnabled) return 0;
    return kDutyTable[(duty >> 6) & 3][dutyPos] ? static_cast<uint8_t>(envVolume) : 0;
}

void Apu::Channel2::trigger() {
    enabled = true;
    if (lengthCounter == 0) lengthCounter = 64;

    freqTimer = (2048 - freqRaw) * 4;
    envVolume = (envelope >> 4) & 0x0F;
    envTimer = envelope & 0x07;
    envRunning = true;

    dacEnabled = (envelope & 0xF8) != 0;
    if (!dacEnabled) enabled = false;
}

void Apu::Channel2::tickTimer() {
    if (--freqTimer <= 0) {
        freqTimer = (2048 - freqRaw) * 4;
        dutyPos = (dutyPos + 1) & 7;
    }
}

// ── Channel 3: Wave ────────────────────────────────────────────────────────

uint8_t Apu::Channel3::output() const {
    if (!enabled || !dacEnabled) return 0;
    uint8_t sample = sampleBuffer;
    int shift = 0;
    switch ((volume >> 5) & 0x03) {
        case 0: shift = 4; break; // mute
        case 1: shift = 0; break; // 100%
        case 2: shift = 1; break; // 50%
        case 3: shift = 2; break; // 25%
    }
    return static_cast<uint8_t>(sample >> shift);
}

void Apu::Channel3::trigger() {
    enabled = true;
    if (lengthCounter == 0) lengthCounter = 256;

    freqTimer = (2048 - freqRaw) * 2;
    wavePos = 0;

    dacEnabled = (dacPower & 0x80) != 0;
    if (!dacEnabled) enabled = false;
}

void Apu::Channel3::tickTimer() {
    if (--freqTimer <= 0) {
        freqTimer = (2048 - freqRaw) * 2;
        wavePos = (wavePos + 1) & 31;
        // Read 4-bit sample from wave RAM
        uint8_t byte = waveRam[wavePos / 2];
        sampleBuffer = (wavePos & 1) ? (byte & 0x0F) : (byte >> 4);
    }
}

// ── Channel 4: Noise ───────────────────────────────────────────────────────

uint8_t Apu::Channel4::output() const {
    if (!enabled || !dacEnabled) return 0;
    return (~lfsr & 1) ? static_cast<uint8_t>(envVolume) : 0;
}

void Apu::Channel4::trigger() {
    enabled = true;
    if (lengthCounter == 0) lengthCounter = 64;

    // Divisor table
    static constexpr int kDivisors[8] = { 8, 16, 32, 48, 64, 80, 96, 112 };
    int divisor = kDivisors[poly & 0x07];
    int shift = (poly >> 4) & 0x0F;
    freqTimer = divisor << shift;

    envVolume = (envelope >> 4) & 0x0F;
    envTimer = envelope & 0x07;
    envRunning = true;
    lfsr = 0x7FFF;

    dacEnabled = (envelope & 0xF8) != 0;
    if (!dacEnabled) enabled = false;
}

void Apu::Channel4::tickTimer() {
    if (--freqTimer <= 0) {
        static constexpr int kDivisors[8] = { 8, 16, 32, 48, 64, 80, 96, 112 };
        int divisor = kDivisors[poly & 0x07];
        int shift = (poly >> 4) & 0x0F;
        freqTimer = divisor << shift;

        // Clock LFSR
        uint16_t xorBit = ((lfsr & 1) ^ ((lfsr >> 1) & 1));
        lfsr = static_cast<uint16_t>((lfsr >> 1) | (xorBit << 14));
        if (poly & 0x08) {
            // 7-bit mode: also set bit 6
            lfsr = static_cast<uint16_t>((lfsr & ~(1 << 6)) | (xorBit << 6));
        }
    }
}

// ── APU core ───────────────────────────────────────────────────────────────

void Apu::reset() {
    ch1_ = Channel1{};
    ch2_ = Channel2{};
    ch3_ = Channel3{};
    ch4_ = Channel4{};

    nr50_ = 0x77;
    nr51_ = 0xF3;
    nr52_ = 0xF1;
    powerOn_ = true;
    frameSeqStep_ = 0;
    sampleAccum_ = 0.0;
    hpfCapL_ = 0.0f; hpfCapR_ = 0.0f;
    hpfPrevL_ = 0.0f; hpfPrevR_ = 0.0f;
    lpfL_ = 0.0f; lpfR_ = 0.0f;
    accumL_ = 0.0f; accumR_ = 0.0f;
    accumCount_ = 0;
    prevDivCounter_ = 0;

    // Post-boot register values (match DMG).
    // After the boot ROM jingle, ch1 has played and its envelope has
    // decayed to 0, so it is effectively silent.  Ch2–Ch4 were never
    // triggered.  None of the channels are enabled (actively producing
    // output) post-boot — only their register shadows are set.
    ch1_.sweep = 0x80;
    ch1_.duty = 0xBF;
    ch1_.envelope = 0xF3;
    ch1_.freqRaw = 0x7FF;
    ch1_.control = 0xBF;
    ch1_.dacEnabled = (ch1_.envelope & 0xF8) != 0; // DAC on, but…
    ch1_.enabled = false;   // …channel is not active (boot jingle finished)
    ch1_.envVolume = 0;     // envelope fully decayed
    ch1_.lengthCounter = 0;

    ch2_.duty = 0x3F;
    ch2_.envelope = 0x00;
    ch2_.freqRaw = 0x7FF;
    ch2_.control = 0xBF;
    ch2_.dacEnabled = false; // envelope 0x00 → DAC off
    ch2_.enabled = false;

    ch3_.dacPower = 0x7F;
    ch3_.volume = 0x9F;
    ch3_.freqRaw = 0x7FF;
    ch3_.control = 0xBF;
    ch3_.dacEnabled = false; // bit 7 of NR30 is 0 → DAC off
    ch3_.enabled = false;

    ch4_.envelope = 0x00;
    ch4_.poly = 0x00;
    ch4_.control = 0xBF;
    ch4_.dacEnabled = false;
    ch4_.enabled = false;
}

void Apu::tick(int cycles, uint16_t divCounter) {
    if (!powerOn_) {
        sampleAccum_ += cycles;
        while (sampleAccum_ >= kCyclesPerSample) {
            sampleAccum_ -= kCyclesPerSample;
            if (sampleCallback_) sampleCallback_(0, 0);
        }
        prevDivCounter_ = divCounter;
        return;
    }

    // We receive the divCounter AFTER the timer has ticked these cycles.
    // Reconstruct per-T-cycle state by walking backwards then forwards.
    // The timer increments divCounter by 1 each T-cycle.
    // We need to detect the falling edge of bit 12 each T-cycle.
    uint16_t div = static_cast<uint16_t>(divCounter - cycles);

    for (int i = 0; i < cycles; ++i) {
        uint16_t prevDiv = div;
        div = static_cast<uint16_t>(div + 1);

        // Frame sequencer: falling edge of bit 12 (512 Hz)
        bool oldBit = (prevDiv >> 12) & 1;
        bool newBit = (div >> 12) & 1;
        if (oldBit && !newBit) {
            clockFrameSequencer();
        }

        // Tick channel frequency timers
        ch1_.tickTimer();
        ch2_.tickTimer();
        ch3_.tickTimer();
        ch4_.tickTimer();

        // --- Accumulate samples for averaging downsampler ---
        // DAC converts digital 0–15 to analog centered around 0.
        // Channel output() already returns 0 when disabled.
        // We only apply signed conversion for enabled+dacOn channels;
        // a disabled channel is electrically disconnected → 0.
        auto dacConvert = [](int raw, bool enabled, bool dacOn) -> float {
            if (!enabled || !dacOn) return 0.0f;
            return 7.5f - static_cast<float>(raw);
        };
        float c1 = dacConvert(ch1_.output(), ch1_.enabled, ch1_.dacEnabled);
        float c2 = dacConvert(ch2_.output(), ch2_.enabled, ch2_.dacEnabled);
        float c3 = dacConvert(ch3_.output(), ch3_.enabled, ch3_.dacEnabled);
        float c4 = dacConvert(ch4_.output(), ch4_.enabled, ch4_.dacEnabled);

        // Panning (NR51)
        float leftSamp = 0.0f, rightSamp = 0.0f;
        if (nr51_ & 0x10) leftSamp  += c1;
        if (nr51_ & 0x20) leftSamp  += c2;
        if (nr51_ & 0x40) leftSamp  += c3;
        if (nr51_ & 0x80) leftSamp  += c4;
        if (nr51_ & 0x01) rightSamp += c1;
        if (nr51_ & 0x02) rightSamp += c2;
        if (nr51_ & 0x04) rightSamp += c3;
        if (nr51_ & 0x08) rightSamp += c4;

        // Master volume
        float leftVol  = static_cast<float>(((nr50_ >> 4) & 0x07) + 1);
        float rightVol = static_cast<float>((nr50_ & 0x07) + 1);

        accumL_ += leftSamp * leftVol;
        accumR_ += rightSamp * rightVol;
        ++accumCount_;

        sampleAccum_ += 1.0;
        if (sampleAccum_ >= kCyclesPerSample) {
            sampleAccum_ -= kCyclesPerSample;

            // Average all accumulated T-cycle samples
            float avgL = accumL_ / static_cast<float>(accumCount_);
            float avgR = accumR_ / static_cast<float>(accumCount_);
            accumL_ = 0.0f; accumR_ = 0.0f; accumCount_ = 0;

            // Scale: max per-channel ±7.5, ×4ch ×8vol = ±240.
            // Target ~70% of int16 range: 240 → ~23000
            constexpr float kScale = 96.0f;
            float rawL = avgL * kScale;
            float rawR = avgR * kScale;

            // Low-pass filter (1st order): smooths like real GB DAC
            // α ≈ 0.4 gives cutoff ~12 kHz at 44100 Hz
            constexpr float kLpfAlpha = 0.4f;
            lpfL_ += kLpfAlpha * (rawL - lpfL_);
            lpfR_ += kLpfAlpha * (rawR - lpfR_);

            // High-pass filter: removes DC offset
            constexpr float kHpfAlpha = 0.999f;
            hpfCapL_ = lpfL_ - hpfPrevL_ + kHpfAlpha * hpfCapL_;
            hpfPrevL_ = lpfL_;
            hpfCapR_ = lpfR_ - hpfPrevR_ + kHpfAlpha * hpfCapR_;
            hpfPrevR_ = lpfR_;

            auto left  = static_cast<int16_t>(std::clamp(static_cast<int>(hpfCapL_), -32768, 32767));
            auto right = static_cast<int16_t>(std::clamp(static_cast<int>(hpfCapR_), -32768, 32767));

            if (sampleCallback_) {
                sampleCallback_(left, right);
            }
        }
    }

    prevDivCounter_ = divCounter;
}

// ── Frame sequencer ────────────────────────────────────────────────────────

void Apu::clockFrameSequencer() {
    // Step 0: Length
    // Step 1: —
    // Step 2: Length, Sweep
    // Step 3: —
    // Step 4: Length
    // Step 5: —
    // Step 6: Length, Sweep
    // Step 7: Volume Envelope

    switch (frameSeqStep_) {
        case 0: clockLength(); break;
        case 2: clockLength(); clockSweep(); break;
        case 4: clockLength(); break;
        case 6: clockLength(); clockSweep(); break;
        case 7: clockEnvelope(); break;
        default: break;
    }
    frameSeqStep_ = (frameSeqStep_ + 1) & 7;
}

void Apu::clockLength() {
    // Channel 1
    if ((ch1_.control & 0x40) && ch1_.lengthCounter > 0) {
        if (--ch1_.lengthCounter == 0) ch1_.enabled = false;
    }
    // Channel 2
    if ((ch2_.control & 0x40) && ch2_.lengthCounter > 0) {
        if (--ch2_.lengthCounter == 0) ch2_.enabled = false;
    }
    // Channel 3
    if ((ch3_.control & 0x40) && ch3_.lengthCounter > 0) {
        if (--ch3_.lengthCounter == 0) ch3_.enabled = false;
    }
    // Channel 4
    if ((ch4_.control & 0x40) && ch4_.lengthCounter > 0) {
        if (--ch4_.lengthCounter == 0) ch4_.enabled = false;
    }
}

void Apu::clockEnvelope() {
    // Channel 1
    if (ch1_.envRunning && (ch1_.envelope & 0x07) != 0) {
        if (--ch1_.envTimer <= 0) {
            ch1_.envTimer = ch1_.envelope & 0x07;
            if (ch1_.envelope & 0x08) {
                if (ch1_.envVolume < 15) ++ch1_.envVolume;
                else ch1_.envRunning = false;
            } else {
                if (ch1_.envVolume > 0) --ch1_.envVolume;
                else ch1_.envRunning = false;
            }
        }
    }
    // Channel 2
    if (ch2_.envRunning && (ch2_.envelope & 0x07) != 0) {
        if (--ch2_.envTimer <= 0) {
            ch2_.envTimer = ch2_.envelope & 0x07;
            if (ch2_.envelope & 0x08) {
                if (ch2_.envVolume < 15) ++ch2_.envVolume;
                else ch2_.envRunning = false;
            } else {
                if (ch2_.envVolume > 0) --ch2_.envVolume;
                else ch2_.envRunning = false;
            }
        }
    }
    // Channel 4
    if (ch4_.envRunning && (ch4_.envelope & 0x07) != 0) {
        if (--ch4_.envTimer <= 0) {
            ch4_.envTimer = ch4_.envelope & 0x07;
            if (ch4_.envelope & 0x08) {
                if (ch4_.envVolume < 15) ++ch4_.envVolume;
                else ch4_.envRunning = false;
            } else {
                if (ch4_.envVolume > 0) --ch4_.envVolume;
                else ch4_.envRunning = false;
            }
        }
    }
}

void Apu::clockSweep() {
    if (!ch1_.sweepEnabled) return;

    if (--ch1_.sweepTimer <= 0) {
        int period = (ch1_.sweep >> 4) & 0x07;
        ch1_.sweepTimer = period ? period : 8;

        if (period != 0) {
            int shift = ch1_.sweep & 0x07;
            int delta = ch1_.sweepShadow >> shift;
            if (ch1_.sweep & 0x08) {
                delta = -delta;
                ch1_.sweepNegUsed = true;
            }
            int newFreq = ch1_.sweepShadow + delta;

            if (newFreq > 2047) {
                ch1_.enabled = false;
            } else if (shift != 0) {
                ch1_.sweepShadow = newFreq;
                ch1_.freqRaw = static_cast<uint16_t>(newFreq & 0x7FF);

                // Overflow check again with new frequency
                delta = ch1_.sweepShadow >> shift;
                if (ch1_.sweep & 0x08) delta = -delta;
                if (ch1_.sweepShadow + delta > 2047) {
                    ch1_.enabled = false;
                }
            }
        }
    }
}

// ── Register read/write ────────────────────────────────────────────────────

uint8_t Apu::readRegister(uint16_t addr) const {
    if (addr >= 0xFF30 && addr <= 0xFF3F) {
        // Wave RAM — readable anytime (on DMG, during ch3 active returns
        // current byte, but we simplify)
        return ch3_.waveRam[addr - 0xFF30];
    }

    if (addr < 0xFF10 || addr > 0xFF26) return 0xFF;

    uint8_t idx = static_cast<uint8_t>(addr - 0xFF10);
    uint8_t mask = kReadMask[idx];
    uint8_t value = 0;

    switch (addr) {
        case 0xFF10: value = ch1_.sweep; break;
        case 0xFF11: value = ch1_.duty; break;
        case 0xFF12: value = ch1_.envelope; break;
        case 0xFF13: value = 0xFF; break; // write-only
        case 0xFF14: value = ch1_.control; break;

        case 0xFF15: value = 0xFF; break; // NR20 unused
        case 0xFF16: value = ch2_.duty; break;
        case 0xFF17: value = ch2_.envelope; break;
        case 0xFF18: value = 0xFF; break;
        case 0xFF19: value = ch2_.control; break;

        case 0xFF1A: value = ch3_.dacPower; break;
        case 0xFF1B: value = 0xFF; break; // write-only
        case 0xFF1C: value = ch3_.volume; break;
        case 0xFF1D: value = 0xFF; break;
        case 0xFF1E: value = ch3_.control; break;

        case 0xFF1F: value = 0xFF; break; // NR40 unused
        case 0xFF20: value = 0xFF; break; // write-only
        case 0xFF21: value = ch4_.envelope; break;
        case 0xFF22: value = ch4_.poly; break;
        case 0xFF23: value = ch4_.control; break;

        case 0xFF24: value = nr50_; break;
        case 0xFF25: value = nr51_; break;
        case 0xFF26: {
            value = (powerOn_ ? 0x80 : 0x00);
            if (ch1_.enabled) value |= 0x01;
            if (ch2_.enabled) value |= 0x02;
            if (ch3_.enabled) value |= 0x04;
            if (ch4_.enabled) value |= 0x08;
            mask = 0x70; // bits 4-6 always read as 1
            break;
        }

        default: value = 0xFF; break;
    }

    return value | mask;
}

void Apu::writeRegister(uint16_t addr, uint8_t value) {
    if (addr >= 0xFF30 && addr <= 0xFF3F) {
        ch3_.waveRam[addr - 0xFF30] = value;
        return;
    }

    if (addr < 0xFF10 || addr > 0xFF26) return;

    // NR52: only bit 7 writable (power on/off)
    if (addr == 0xFF26) {
        bool wasPower = powerOn_;
        powerOn_ = (value & 0x80) != 0;
        if (!powerOn_ && wasPower) {
            // Power off: zero all registers, disable all channels
            ch1_.sweep = 0; ch1_.duty = 0; ch1_.envelope = 0;
            ch1_.freqRaw = 0; ch1_.control = 0; ch1_.enabled = false;
            ch1_.dacEnabled = false;

            ch2_.duty = 0; ch2_.envelope = 0;
            ch2_.freqRaw = 0; ch2_.control = 0; ch2_.enabled = false;
            ch2_.dacEnabled = false;

            ch3_.dacPower = 0; ch3_.volume = 0;
            ch3_.freqRaw = 0; ch3_.control = 0; ch3_.enabled = false;
            ch3_.dacEnabled = false;

            ch4_.envelope = 0; ch4_.poly = 0;
            ch4_.control = 0; ch4_.enabled = false;
            ch4_.dacEnabled = false;

            nr50_ = 0; nr51_ = 0;
            frameSeqStep_ = 0;
        }
        if (powerOn_ && !wasPower) {
            frameSeqStep_ = 0;
        }
        return;
    }

    // When power is off, ignore writes (except wave RAM handled above)
    if (!powerOn_) return;

    switch (addr) {
        // ── Channel 1 ──
        case 0xFF10:
            // If sweep was in negate mode and we now clear negate, disable ch1
            if (ch1_.sweepNegUsed && !(value & 0x08)) {
                ch1_.enabled = false;
            }
            ch1_.sweep = value;
            break;
        case 0xFF11:
            ch1_.duty = value;
            ch1_.lengthCounter = 64 - (value & 0x3F);
            break;
        case 0xFF12:
            ch1_.envelope = value;
            ch1_.dacEnabled = (value & 0xF8) != 0;
            if (!ch1_.dacEnabled) ch1_.enabled = false;
            break;
        case 0xFF13:
            ch1_.freqRaw = (ch1_.freqRaw & 0x700) | value;
            break;
        case 0xFF14:
            ch1_.freqRaw = (ch1_.freqRaw & 0xFF) | (static_cast<uint16_t>(value & 0x07) << 8);
            ch1_.control = value;
            if (value & 0x80) ch1_.trigger();
            break;

        // ── Channel 2 ──
        case 0xFF15: break; // unused
        case 0xFF16:
            ch2_.duty = value;
            ch2_.lengthCounter = 64 - (value & 0x3F);
            break;
        case 0xFF17:
            ch2_.envelope = value;
            ch2_.dacEnabled = (value & 0xF8) != 0;
            if (!ch2_.dacEnabled) ch2_.enabled = false;
            break;
        case 0xFF18:
            ch2_.freqRaw = (ch2_.freqRaw & 0x700) | value;
            break;
        case 0xFF19:
            ch2_.freqRaw = (ch2_.freqRaw & 0xFF) | (static_cast<uint16_t>(value & 0x07) << 8);
            ch2_.control = value;
            if (value & 0x80) ch2_.trigger();
            break;

        // ── Channel 3 ──
        case 0xFF1A:
            ch3_.dacPower = value;
            ch3_.dacEnabled = (value & 0x80) != 0;
            if (!ch3_.dacEnabled) ch3_.enabled = false;
            break;
        case 0xFF1B:
            ch3_.length = value;
            ch3_.lengthCounter = 256 - value;
            break;
        case 0xFF1C:
            ch3_.volume = value;
            break;
        case 0xFF1D:
            ch3_.freqRaw = (ch3_.freqRaw & 0x700) | value;
            break;
        case 0xFF1E:
            ch3_.freqRaw = (ch3_.freqRaw & 0xFF) | (static_cast<uint16_t>(value & 0x07) << 8);
            ch3_.control = value;
            if (value & 0x80) ch3_.trigger();
            break;

        // ── Channel 4 ──
        case 0xFF1F: break; // unused
        case 0xFF20:
            ch4_.length = value;
            ch4_.lengthCounter = 64 - (value & 0x3F);
            break;
        case 0xFF21:
            ch4_.envelope = value;
            ch4_.dacEnabled = (value & 0xF8) != 0;
            if (!ch4_.dacEnabled) ch4_.enabled = false;
            break;
        case 0xFF22:
            ch4_.poly = value;
            break;
        case 0xFF23:
            ch4_.control = value;
            if (value & 0x80) ch4_.trigger();
            break;

        // ── Master ──
        case 0xFF24: nr50_ = value; break;
        case 0xFF25: nr51_ = value; break;

        default: break;
    }
}

} // namespace gb
