#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace gb {

class Mmu;

class Cpu {
public:
    using TickFn = std::function<void()>;

    void reset();
    int step(Mmu& mmu);

    void setTickCallback(TickFn fn);

    [[nodiscard]] std::string dumpState() const;
    [[nodiscard]] bool isStopped() const;
    [[nodiscard]] bool isHalted() const;
    [[nodiscard]] bool imeEnabled() const;
    [[nodiscard]] uint16_t pc() const;
    [[nodiscard]] uint8_t b() const;
    [[nodiscard]] uint8_t c() const;
    [[nodiscard]] uint8_t d() const;
    [[nodiscard]] uint8_t e() const;
    [[nodiscard]] uint8_t h() const;
    [[nodiscard]] uint8_t l() const;

private:
    enum class Flag : uint8_t {
        Z = 0x80,
        N = 0x40,
        H = 0x20,
        C = 0x10,
    };

    void emitMCycle();

    [[nodiscard]] uint8_t fetch8(Mmu& mmu);
    [[nodiscard]] uint16_t fetch16(Mmu& mmu);

    [[nodiscard]] uint16_t af() const;
    [[nodiscard]] uint16_t bc() const;
    [[nodiscard]] uint16_t de() const;
    [[nodiscard]] uint16_t hl() const;

    void setAf(uint16_t value);
    void setBc(uint16_t value);
    void setDe(uint16_t value);
    void setHl(uint16_t value);

    [[nodiscard]] bool flag(Flag f) const;
    void setFlag(Flag f, bool value);

    [[nodiscard]] uint8_t readReg8(Mmu& mmu, uint8_t regIndex);
    void writeReg8(Mmu& mmu, uint8_t regIndex, uint8_t value);

    [[nodiscard]] uint8_t aluAdd(uint8_t lhs, uint8_t rhs, bool carryIn, bool setCarry);
    [[nodiscard]] uint8_t aluSub(uint8_t lhs, uint8_t rhs, bool carryIn, bool setCarry);
    [[nodiscard]] uint8_t aluAnd(uint8_t lhs, uint8_t rhs);
    [[nodiscard]] uint8_t aluOr(uint8_t lhs, uint8_t rhs);
    [[nodiscard]] uint8_t aluXor(uint8_t lhs, uint8_t rhs);
    [[nodiscard]] uint8_t aluCp(uint8_t lhs, uint8_t rhs);

    [[nodiscard]] uint8_t rotateLeft(uint8_t value, bool throughCarry, bool setZero);
    [[nodiscard]] uint8_t rotateRight(uint8_t value, bool throughCarry, bool setZero);

    [[nodiscard]] int executeCb(Mmu& mmu);
    [[nodiscard]] uint8_t cbRead(Mmu& mmu, uint8_t regIndex);
    void cbWrite(Mmu& mmu, uint8_t regIndex, uint8_t value);

    [[nodiscard]] int serviceInterruptIfNeeded(Mmu& mmu);

    void push16(Mmu& mmu, uint16_t value);
    [[nodiscard]] uint16_t pop16(Mmu& mmu);

    TickFn tick4_;

    uint8_t a_ = 0;
    uint8_t f_ = 0;
    uint8_t b_ = 0;
    uint8_t c_ = 0;
    uint8_t d_ = 0;
    uint8_t e_ = 0;
    uint8_t h_ = 0;
    uint8_t l_ = 0;

    uint16_t sp_ = 0;
    uint16_t pc_ = 0;

    bool ime_ = false;
    uint8_t imeDelay_ = 0;
    bool haltBug_ = false;
    bool halted_ = false;
    bool stopped_ = false;
};

} // namespace gb
