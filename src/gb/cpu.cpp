#include "gb/cpu.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "gb/mmu.h"

namespace gb {

void Cpu::reset() {
    // DMG post-BIOS register state.
    a_ = 0x01;
    f_ = 0xB0;
    b_ = 0x00;
    c_ = 0x13;
    d_ = 0x00;
    e_ = 0xD8;
    h_ = 0x01;
    l_ = 0x4D;
    sp_ = 0xFFFE;
    pc_ = 0x0100;

    ime_ = false;
    imeDelay_ = 0;
    haltBug_ = false;
    halted_ = false;
    stopped_ = false;
}

void Cpu::setTickCallback(TickFn fn) {
    tick4_ = std::move(fn);
}

void Cpu::emitMCycle() {
    if (tick4_) {
        tick4_();
    }
}

int Cpu::step(Mmu& mmu) {
    if (imeDelay_ > 0) {
        --imeDelay_;
        if (imeDelay_ == 0) {
            ime_ = true;
        }
    }

    if (const int interruptCycles = serviceInterruptIfNeeded(mmu); interruptCycles > 0) {
        return interruptCycles;
    }

    if (stopped_) {
        emitMCycle();
        return 4;
    }

    if (halted_) {
        emitMCycle();
        return 4;
    }

    const uint8_t opcode = fetch8(mmu); // M1: opcode fetch + tick

    if (opcode == 0xCB) {
        return executeCb(mmu);
    }

    // --- LD r,r block (0x40-0x7F, except 0x76=HALT) ---
    if (opcode >= 0x40 && opcode <= 0x7F) {
        if (opcode == 0x76) {
            if (!ime_ && mmu.pendingInterrupts() != 0) {
                haltBug_ = true;
            } else {
                halted_ = true;
            }
            return 4;
        }

        const uint8_t dst = (opcode >> 3) & 0x07;
        const uint8_t src = opcode & 0x07;
        // readReg8/writeReg8 tick internally when accessing (HL)
        writeReg8(mmu, dst, readReg8(mmu, src));
        return (dst == 6 || src == 6) ? 8 : 4;
    }

    // --- ALU r block (0x80-0xBF) ---
    if (opcode >= 0x80 && opcode <= 0xBF) {
        const uint8_t src = opcode & 0x07;
        const uint8_t value = readReg8(mmu, src); // ticks if src==6
        const uint8_t op = (opcode >> 3) & 0x07;

        switch (op) {
        case 0x00:
            a_ = aluAdd(a_, value, false, true);
            break;
        case 0x01:
            a_ = aluAdd(a_, value, true, true);
            break;
        case 0x02:
            a_ = aluSub(a_, value, false, true);
            break;
        case 0x03:
            a_ = aluSub(a_, value, true, true);
            break;
        case 0x04:
            a_ = aluAnd(a_, value);
            break;
        case 0x05:
            a_ = aluXor(a_, value);
            break;
        case 0x06:
            a_ = aluOr(a_, value);
            break;
        case 0x07:
            (void)aluCp(a_, value);
            break;
        default:
            break;
        }

        return (src == 6) ? 8 : 4;
    }

    // --- INC r ---
    if ((opcode & 0xC7) == 0x04) {
        const uint8_t reg = (opcode >> 3) & 0x07;
        const uint8_t value = readReg8(mmu, reg); // ticks if reg==6
        const uint8_t result = aluAdd(value, 1, false, false);
        writeReg8(mmu, reg, result); // ticks if reg==6
        return reg == 6 ? 12 : 4;
    }

    // --- DEC r ---
    if ((opcode & 0xC7) == 0x05) {
        const uint8_t reg = (opcode >> 3) & 0x07;
        const uint8_t value = readReg8(mmu, reg); // ticks if reg==6
        const uint8_t result = aluSub(value, 1, false, false);
        writeReg8(mmu, reg, result); // ticks if reg==6
        return reg == 6 ? 12 : 4;
    }

    // --- LD r,n ---
    if ((opcode & 0xC7) == 0x06) {
        const uint8_t reg = (opcode >> 3) & 0x07;
        const uint8_t imm = fetch8(mmu); // M2: tick
        writeReg8(mmu, reg, imm); // ticks if reg==6 (M3 for LD (HL),n)
        return reg == 6 ? 12 : 8;
    }

    switch (opcode) {
    // --- NOP ---
    case 0x00:
        return 4;

    // --- LD rr,nn ---
    case 0x01:
        setBc(fetch16(mmu)); // M2+M3: 2 ticks
        return 12;
    case 0x11:
        setDe(fetch16(mmu));
        return 12;
    case 0x21:
        setHl(fetch16(mmu));
        return 12;
    case 0x31:
        sp_ = fetch16(mmu);
        return 12;

    // --- LD (rr),A ---
    case 0x02:
        mmu.write8Cpu(bc(), a_);
        emitMCycle(); // M2: write tick
        return 8;
    case 0x12:
        mmu.write8Cpu(de(), a_);
        emitMCycle();
        return 8;
    case 0x22:
        mmu.write8Cpu(hl(), a_);
        emitMCycle();
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() + 1));
        return 8;
    case 0x32:
        mmu.write8Cpu(hl(), a_);
        emitMCycle();
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() - 1));
        return 8;

    // --- LD A,(rr) ---
    case 0x0A:
        a_ = mmu.read8Cpu(bc());
        emitMCycle(); // M2: read tick
        return 8;
    case 0x1A:
        a_ = mmu.read8Cpu(de());
        emitMCycle();
        return 8;
    case 0x2A:
        a_ = mmu.read8Cpu(hl());
        emitMCycle();
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() + 1));
        return 8;
    case 0x3A:
        a_ = mmu.read8Cpu(hl());
        emitMCycle();
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() - 1));
        return 8;

    // --- INC rr ---
    case 0x03:
        mmu.maybeTriggerOamBug(bc());
        setBc(static_cast<uint16_t>(bc() + 1));
        emitMCycle(); // M2: internal tick
        return 8;
    case 0x13:
        mmu.maybeTriggerOamBug(de());
        setDe(static_cast<uint16_t>(de() + 1));
        emitMCycle();
        return 8;
    case 0x23:
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() + 1));
        emitMCycle();
        return 8;
    case 0x33:
        mmu.maybeTriggerOamBug(sp_);
        ++sp_;
        emitMCycle();
        return 8;

    // --- DEC rr ---
    case 0x0B:
        mmu.maybeTriggerOamBug(bc());
        setBc(static_cast<uint16_t>(bc() - 1));
        emitMCycle();
        return 8;
    case 0x1B:
        mmu.maybeTriggerOamBug(de());
        setDe(static_cast<uint16_t>(de() - 1));
        emitMCycle();
        return 8;
    case 0x2B:
        mmu.maybeTriggerOamBug(hl());
        setHl(static_cast<uint16_t>(hl() - 1));
        emitMCycle();
        return 8;
    case 0x3B:
        mmu.maybeTriggerOamBug(sp_);
        --sp_;
        emitMCycle();
        return 8;

    // --- ADD HL,rr ---
    case 0x09: {
        const uint32_t lhs = hl();
        const uint32_t rhs = bc();
        const uint32_t result = lhs + rhs;
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((lhs & 0x0FFF) + (rhs & 0x0FFF)) > 0x0FFF);
        setFlag(Flag::C, result > 0xFFFF);
        setHl(static_cast<uint16_t>(result));
        emitMCycle(); // M2: internal tick
        return 8;
    }
    case 0x19: {
        const uint32_t lhs = hl();
        const uint32_t rhs = de();
        const uint32_t result = lhs + rhs;
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((lhs & 0x0FFF) + (rhs & 0x0FFF)) > 0x0FFF);
        setFlag(Flag::C, result > 0xFFFF);
        setHl(static_cast<uint16_t>(result));
        emitMCycle();
        return 8;
    }
    case 0x29: {
        const uint32_t lhs = hl();
        const uint32_t result = lhs + lhs;
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((lhs & 0x0FFF) + (lhs & 0x0FFF)) > 0x0FFF);
        setFlag(Flag::C, result > 0xFFFF);
        setHl(static_cast<uint16_t>(result));
        emitMCycle();
        return 8;
    }
    case 0x39: {
        const uint32_t lhs = hl();
        const uint32_t rhs = sp_;
        const uint32_t result = lhs + rhs;
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((lhs & 0x0FFF) + (rhs & 0x0FFF)) > 0x0FFF);
        setFlag(Flag::C, result > 0xFFFF);
        setHl(static_cast<uint16_t>(result));
        emitMCycle();
        return 8;
    }

    // --- LD (nn),SP ---
    case 0x08: {
        const uint16_t addr = fetch16(mmu); // M2+M3: 2 ticks
        mmu.write8Cpu(addr, static_cast<uint8_t>(sp_ & 0xFF));
        emitMCycle(); // M4: write lo tick
        mmu.write8Cpu(static_cast<uint16_t>(addr + 1), static_cast<uint8_t>(sp_ >> 8));
        emitMCycle(); // M5: write hi tick
        return 20;
    }

    // --- Rotates A ---
    case 0x07:
        a_ = rotateLeft(a_, false, false);
        setFlag(Flag::Z, false);
        return 4;
    case 0x0F:
        a_ = rotateRight(a_, false, false);
        setFlag(Flag::Z, false);
        return 4;
    case 0x17:
        a_ = rotateLeft(a_, true, false);
        setFlag(Flag::Z, false);
        return 4;
    case 0x1F:
        a_ = rotateRight(a_, true, false);
        setFlag(Flag::Z, false);
        return 4;

    // --- STOP ---
    case 0x10:
        (void)fetch8(mmu); // M2: tick
        stopped_ = true;
        return 4;

    // --- JR ---
    case 0x18: {
        const int8_t rel = static_cast<int8_t>(fetch8(mmu)); // M2: tick
        pc_ = static_cast<uint16_t>(pc_ + rel);
        emitMCycle(); // M3: internal tick
        return 12;
    }

    // --- JR cc ---
    case 0x20: {
        const int8_t rel = static_cast<int8_t>(fetch8(mmu)); // M2: tick
        if (!flag(Flag::Z)) {
            pc_ = static_cast<uint16_t>(pc_ + rel);
            emitMCycle(); // M3: internal tick (only when taken)
            return 12;
        }
        return 8;
    }
    case 0x28: {
        const int8_t rel = static_cast<int8_t>(fetch8(mmu));
        if (flag(Flag::Z)) {
            pc_ = static_cast<uint16_t>(pc_ + rel);
            emitMCycle();
            return 12;
        }
        return 8;
    }
    case 0x30: {
        const int8_t rel = static_cast<int8_t>(fetch8(mmu));
        if (!flag(Flag::C)) {
            pc_ = static_cast<uint16_t>(pc_ + rel);
            emitMCycle();
            return 12;
        }
        return 8;
    }
    case 0x38: {
        const int8_t rel = static_cast<int8_t>(fetch8(mmu));
        if (flag(Flag::C)) {
            pc_ = static_cast<uint16_t>(pc_ + rel);
            emitMCycle();
            return 12;
        }
        return 8;
    }

    // --- DAA ---
    case 0x27: {
        uint8_t correction = 0;
        bool carry = flag(Flag::C);

        if (!flag(Flag::N)) {
            if (flag(Flag::H) || (a_ & 0x0F) > 0x09) {
                correction |= 0x06;
            }
            if (carry || a_ > 0x99) {
                correction |= 0x60;
                carry = true;
            }
            a_ = static_cast<uint8_t>(a_ + correction);
        } else {
            if (flag(Flag::H)) {
                correction |= 0x06;
            }
            if (carry) {
                correction |= 0x60;
            }
            a_ = static_cast<uint8_t>(a_ - correction);
        }

        setFlag(Flag::Z, a_ == 0);
        setFlag(Flag::H, false);
        setFlag(Flag::C, carry);
        return 4;
    }

    // --- CPL ---
    case 0x2F:
        a_ = static_cast<uint8_t>(~a_);
        setFlag(Flag::N, true);
        setFlag(Flag::H, true);
        return 4;

    // --- SCF ---
    case 0x37:
        setFlag(Flag::N, false);
        setFlag(Flag::H, false);
        setFlag(Flag::C, true);
        return 4;

    // --- CCF ---
    case 0x3F:
        setFlag(Flag::N, false);
        setFlag(Flag::H, false);
        setFlag(Flag::C, !flag(Flag::C));
        return 4;

    // --- JP nn ---
    case 0xC3:
        pc_ = fetch16(mmu); // M2+M3: 2 ticks
        emitMCycle(); // M4: internal tick
        return 16;

    // --- JP cc,nn ---
    case 0xC2: {
        const uint16_t target = fetch16(mmu); // M2+M3: 2 ticks
        if (!flag(Flag::Z)) {
            pc_ = target;
            emitMCycle(); // M4: internal tick (only when taken)
            return 16;
        }
        return 12;
    }
    case 0xCA: {
        const uint16_t target = fetch16(mmu);
        if (flag(Flag::Z)) {
            pc_ = target;
            emitMCycle();
            return 16;
        }
        return 12;
    }
    case 0xD2: {
        const uint16_t target = fetch16(mmu);
        if (!flag(Flag::C)) {
            pc_ = target;
            emitMCycle();
            return 16;
        }
        return 12;
    }
    case 0xDA: {
        const uint16_t target = fetch16(mmu);
        if (flag(Flag::C)) {
            pc_ = target;
            emitMCycle();
            return 16;
        }
        return 12;
    }

    // --- JP (HL) ---
    case 0xE9:
        pc_ = hl();
        return 4;

    // --- CALL nn ---
    case 0xCD: {
        const uint16_t target = fetch16(mmu); // M2+M3: 2 ticks
        emitMCycle(); // M4: internal tick
        push16(mmu, pc_); // M5+M6: 2 ticks (inside push16)
        pc_ = target;
        return 24;
    }

    // --- CALL cc,nn ---
    case 0xC4: {
        const uint16_t target = fetch16(mmu); // M2+M3: 2 ticks
        if (!flag(Flag::Z)) {
            emitMCycle(); // M4: internal tick
            push16(mmu, pc_); // M5+M6: 2 ticks
            pc_ = target;
            return 24;
        }
        return 12;
    }
    case 0xCC: {
        const uint16_t target = fetch16(mmu);
        if (flag(Flag::Z)) {
            emitMCycle();
            push16(mmu, pc_);
            pc_ = target;
            return 24;
        }
        return 12;
    }
    case 0xD4: {
        const uint16_t target = fetch16(mmu);
        if (!flag(Flag::C)) {
            emitMCycle();
            push16(mmu, pc_);
            pc_ = target;
            return 24;
        }
        return 12;
    }
    case 0xDC: {
        const uint16_t target = fetch16(mmu);
        if (flag(Flag::C)) {
            emitMCycle();
            push16(mmu, pc_);
            pc_ = target;
            return 24;
        }
        return 12;
    }

    // --- RET ---
    case 0xC9:
        pc_ = pop16(mmu); // M2+M3: 2 ticks (inside pop16)
        emitMCycle(); // M4: internal tick
        return 16;

    // --- RET cc ---
    case 0xC0:
        emitMCycle(); // M2: internal tick (condition eval)
        if (!flag(Flag::Z)) {
            pc_ = pop16(mmu); // M3+M4: 2 ticks
            emitMCycle(); // M5: internal tick
            return 20;
        }
        return 8;
    case 0xC8:
        emitMCycle();
        if (flag(Flag::Z)) {
            pc_ = pop16(mmu);
            emitMCycle();
            return 20;
        }
        return 8;
    case 0xD0:
        emitMCycle();
        if (!flag(Flag::C)) {
            pc_ = pop16(mmu);
            emitMCycle();
            return 20;
        }
        return 8;
    case 0xD8:
        emitMCycle();
        if (flag(Flag::C)) {
            pc_ = pop16(mmu);
            emitMCycle();
            return 20;
        }
        return 8;

    // --- RETI ---
    case 0xD9:
        pc_ = pop16(mmu); // M2+M3: 2 ticks (inside pop16)
        ime_ = true;
        imeDelay_ = 0;
        emitMCycle(); // M4: internal tick
        return 16;

    // --- RST n ---
    case 0xC7:
    case 0xCF:
    case 0xD7:
    case 0xDF:
    case 0xE7:
    case 0xEF:
    case 0xF7:
    case 0xFF:
        emitMCycle(); // M2: internal tick
        push16(mmu, pc_); // M3+M4: 2 ticks
        pc_ = static_cast<uint16_t>(opcode & 0x38);
        return 16;

    // --- PUSH rr ---
    case 0xC5:
        emitMCycle(); // M2: internal tick
        push16(mmu, bc()); // M3+M4: 2 ticks
        return 16;
    case 0xD5:
        emitMCycle();
        push16(mmu, de());
        return 16;
    case 0xE5:
        emitMCycle();
        push16(mmu, hl());
        return 16;
    case 0xF5:
        emitMCycle();
        push16(mmu, af());
        return 16;

    // --- POP rr ---
    case 0xC1:
        setBc(pop16(mmu)); // M2+M3: 2 ticks (inside pop16)
        return 12;
    case 0xD1:
        setDe(pop16(mmu));
        return 12;
    case 0xE1:
        setHl(pop16(mmu));
        return 12;
    case 0xF1:
        setAf(pop16(mmu));
        return 12;

    // --- LDH (n),A ---
    case 0xE0: {
        const uint16_t addr = static_cast<uint16_t>(0xFF00 + fetch8(mmu)); // M2: tick
        mmu.write8Cpu(addr, a_);
        emitMCycle(); // M3: write tick
        return 12;
    }
    // --- LDH A,(n) ---
    case 0xF0: {
        const uint16_t addr = static_cast<uint16_t>(0xFF00 + fetch8(mmu)); // M2: tick
        a_ = mmu.read8Cpu(addr);
        emitMCycle(); // M3: read tick
        return 12;
    }
    // --- LD (C),A ---
    case 0xE2:
        mmu.write8Cpu(static_cast<uint16_t>(0xFF00 + c_), a_);
        emitMCycle(); // M2: write tick
        return 8;
    // --- LD A,(C) ---
    case 0xF2:
        a_ = mmu.read8Cpu(static_cast<uint16_t>(0xFF00 + c_));
        emitMCycle(); // M2: read tick
        return 8;

    // --- LD (nn),A ---
    case 0xEA: {
        const uint16_t addr = fetch16(mmu); // M2+M3: 2 ticks
        mmu.write8Cpu(addr, a_);
        emitMCycle(); // M4: write tick
        return 16;
    }
    // --- LD A,(nn) ---
    case 0xFA:
        a_ = mmu.read8Cpu(fetch16(mmu)); // M2+M3: 2 ticks from fetch16
        emitMCycle(); // M4: read tick
        return 16;

    // --- LD SP,HL ---
    case 0xF9:
        sp_ = hl();
        emitMCycle(); // M2: internal tick
        return 8;

    // --- ADD SP,e ---
    case 0xE8: {
        const int8_t imm = static_cast<int8_t>(fetch8(mmu)); // M2: tick
        const uint16_t value = static_cast<uint16_t>(sp_ + imm);
        setFlag(Flag::Z, false);
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((sp_ & 0x000F) + (static_cast<uint16_t>(imm) & 0x000F)) > 0x000F);
        setFlag(Flag::C, ((sp_ & 0x00FF) + (static_cast<uint16_t>(imm) & 0x00FF)) > 0x00FF);
        sp_ = value;
        emitMCycle(); // M3: internal tick
        emitMCycle(); // M4: internal tick
        return 16;
    }

    // --- LD HL,SP+e ---
    case 0xF8: {
        const int8_t imm = static_cast<int8_t>(fetch8(mmu)); // M2: tick
        const uint16_t value = static_cast<uint16_t>(sp_ + imm);
        setFlag(Flag::Z, false);
        setFlag(Flag::N, false);
        setFlag(Flag::H, ((sp_ & 0x000F) + (static_cast<uint16_t>(imm) & 0x000F)) > 0x000F);
        setFlag(Flag::C, ((sp_ & 0x00FF) + (static_cast<uint16_t>(imm) & 0x00FF)) > 0x00FF);
        setHl(value);
        emitMCycle(); // M3: internal tick
        return 12;
    }

    // --- ALU n (immediate) ---
    case 0xC6:
        a_ = aluAdd(a_, fetch8(mmu), false, true); // M2: tick in fetch8
        return 8;
    case 0xCE:
        a_ = aluAdd(a_, fetch8(mmu), true, true);
        return 8;
    case 0xD6:
        a_ = aluSub(a_, fetch8(mmu), false, true);
        return 8;
    case 0xDE:
        a_ = aluSub(a_, fetch8(mmu), true, true);
        return 8;
    case 0xE6:
        a_ = aluAnd(a_, fetch8(mmu));
        return 8;
    case 0xEE:
        a_ = aluXor(a_, fetch8(mmu));
        return 8;
    case 0xF6:
        a_ = aluOr(a_, fetch8(mmu));
        return 8;
    case 0xFE:
        (void)aluCp(a_, fetch8(mmu));
        return 8;

    // --- DI ---
    case 0xF3:
        ime_ = false;
        imeDelay_ = 0;
        return 4;
    // --- EI ---
    case 0xFB:
        // Schedule IME enable after the next instruction.
        // Don't restart the countdown if already pending (EI;EI sequence).
        if (imeDelay_ == 0) {
            imeDelay_ = 2;
        }
        return 4;

    default:
        break;
    }

    std::ostringstream oss;
    oss << "Unsupported opcode 0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
        << static_cast<int>(opcode) << " at PC=0x" << std::setw(4) << static_cast<int>(pc_ - 1);
    throw std::runtime_error(oss.str());
}

std::string Cpu::dumpState() const {
    std::ostringstream oss;
    oss << std::hex << std::uppercase << std::setfill('0')
        << "PC=" << std::setw(4) << static_cast<int>(pc_)
        << " SP=" << std::setw(4) << static_cast<int>(sp_)
        << " AF=" << std::setw(4) << static_cast<int>(af())
        << " BC=" << std::setw(4) << static_cast<int>(bc())
        << " DE=" << std::setw(4) << static_cast<int>(de())
        << " HL=" << std::setw(4) << static_cast<int>(hl())
        << " IME=" << (ime_ ? 1 : 0)
        << " HALT=" << (halted_ ? 1 : 0);
    return oss.str();
}

bool Cpu::isStopped() const {
    return stopped_;
}

bool Cpu::isHalted() const {
    return halted_;
}

bool Cpu::imeEnabled() const {
    return ime_;
}

uint16_t Cpu::pc() const {
    return pc_;
}

uint8_t Cpu::b() const {
    return b_;
}

uint8_t Cpu::c() const {
    return c_;
}

uint8_t Cpu::d() const {
    return d_;
}

uint8_t Cpu::e() const {
    return e_;
}

uint8_t Cpu::h() const {
    return h_;
}

uint8_t Cpu::l() const {
    return l_;
}

uint8_t Cpu::fetch8(Mmu& mmu) {
    if (haltBug_) {
        haltBug_ = false;
        const uint8_t value = mmu.read8Cpu(pc_);
        emitMCycle();
        return value;
    }

    const uint8_t value = mmu.read8Cpu(pc_);
    ++pc_;
    emitMCycle();
    return value;
}

uint16_t Cpu::fetch16(Mmu& mmu) {
    const uint8_t lo = fetch8(mmu); // tick
    const uint8_t hi = fetch8(mmu); // tick
    return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

uint16_t Cpu::af() const {
    return static_cast<uint16_t>((static_cast<uint16_t>(a_) << 8) | f_);
}

uint16_t Cpu::bc() const {
    return static_cast<uint16_t>((static_cast<uint16_t>(b_) << 8) | c_);
}

uint16_t Cpu::de() const {
    return static_cast<uint16_t>((static_cast<uint16_t>(d_) << 8) | e_);
}

uint16_t Cpu::hl() const {
    return static_cast<uint16_t>((static_cast<uint16_t>(h_) << 8) | l_);
}

void Cpu::setAf(uint16_t value) {
    a_ = static_cast<uint8_t>(value >> 8);
    f_ = static_cast<uint8_t>(value & 0x00F0);
}

void Cpu::setBc(uint16_t value) {
    b_ = static_cast<uint8_t>(value >> 8);
    c_ = static_cast<uint8_t>(value & 0x00FF);
}

void Cpu::setDe(uint16_t value) {
    d_ = static_cast<uint8_t>(value >> 8);
    e_ = static_cast<uint8_t>(value & 0x00FF);
}

void Cpu::setHl(uint16_t value) {
    h_ = static_cast<uint8_t>(value >> 8);
    l_ = static_cast<uint8_t>(value & 0x00FF);
}

bool Cpu::flag(Flag f) const {
    return (f_ & static_cast<uint8_t>(f)) != 0;
}

void Cpu::setFlag(Flag f, bool value) {
    if (value) {
        f_ |= static_cast<uint8_t>(f);
    } else {
        f_ &= static_cast<uint8_t>(~static_cast<uint8_t>(f));
    }

    f_ &= 0xF0;
}

uint8_t Cpu::readReg8(Mmu& mmu, uint8_t regIndex) {
    switch (regIndex & 0x07) {
    case 0:
        return b_;
    case 1:
        return c_;
    case 2:
        return d_;
    case 3:
        return e_;
    case 4:
        return h_;
    case 5:
        return l_;
    case 6: {
        const uint8_t val = mmu.read8Cpu(hl());
        emitMCycle(); // tick for (HL) read
        return val;
    }
    case 7:
        return a_;
    default:
        return 0xFF;
    }
}

void Cpu::writeReg8(Mmu& mmu, uint8_t regIndex, uint8_t value) {
    switch (regIndex & 0x07) {
    case 0:
        b_ = value;
        break;
    case 1:
        c_ = value;
        break;
    case 2:
        d_ = value;
        break;
    case 3:
        e_ = value;
        break;
    case 4:
        h_ = value;
        break;
    case 5:
        l_ = value;
        break;
    case 6:
        mmu.write8Cpu(hl(), value);
        emitMCycle(); // tick for (HL) write
        break;
    case 7:
        a_ = value;
        break;
    default:
        break;
    }
}

uint8_t Cpu::aluAdd(uint8_t lhs, uint8_t rhs, bool carryIn, bool setCarry) {
    const uint8_t carry = (carryIn && flag(Flag::C)) ? 1 : 0;
    const uint16_t result = static_cast<uint16_t>(lhs) + rhs + carry;

    setFlag(Flag::Z, static_cast<uint8_t>(result & 0x00FF) == 0);
    setFlag(Flag::N, false);
    setFlag(Flag::H, ((lhs & 0x0F) + (rhs & 0x0F) + carry) > 0x0F);
    if (setCarry) {
        setFlag(Flag::C, result > 0xFF);
    }

    return static_cast<uint8_t>(result & 0x00FF);
}

uint8_t Cpu::aluSub(uint8_t lhs, uint8_t rhs, bool carryIn, bool setCarry) {
    const uint8_t carry = (carryIn && flag(Flag::C)) ? 1 : 0;
    const int result = static_cast<int>(lhs) - static_cast<int>(rhs) - carry;

    setFlag(Flag::Z, static_cast<uint8_t>(result & 0x00FF) == 0);
    setFlag(Flag::N, true);
    setFlag(Flag::H, static_cast<int>(lhs & 0x0F) - static_cast<int>(rhs & 0x0F) - carry < 0);
    if (setCarry) {
        setFlag(Flag::C, result < 0);
    }

    return static_cast<uint8_t>(result & 0x00FF);
}

uint8_t Cpu::aluAnd(uint8_t lhs, uint8_t rhs) {
    const uint8_t result = static_cast<uint8_t>(lhs & rhs);
    setFlag(Flag::Z, result == 0);
    setFlag(Flag::N, false);
    setFlag(Flag::H, true);
    setFlag(Flag::C, false);
    return result;
}

uint8_t Cpu::aluOr(uint8_t lhs, uint8_t rhs) {
    const uint8_t result = static_cast<uint8_t>(lhs | rhs);
    setFlag(Flag::Z, result == 0);
    setFlag(Flag::N, false);
    setFlag(Flag::H, false);
    setFlag(Flag::C, false);
    return result;
}

uint8_t Cpu::aluXor(uint8_t lhs, uint8_t rhs) {
    const uint8_t result = static_cast<uint8_t>(lhs ^ rhs);
    setFlag(Flag::Z, result == 0);
    setFlag(Flag::N, false);
    setFlag(Flag::H, false);
    setFlag(Flag::C, false);
    return result;
}

uint8_t Cpu::aluCp(uint8_t lhs, uint8_t rhs) {
    (void)aluSub(lhs, rhs, false, true);
    return lhs;
}

uint8_t Cpu::rotateLeft(uint8_t value, bool throughCarry, bool setZero) {
    const bool oldCarry = flag(Flag::C);
    const bool newCarry = (value & 0x80) != 0;
    uint8_t result = static_cast<uint8_t>(value << 1);

    if (throughCarry) {
        result |= oldCarry ? 0x01 : 0x00;
    } else {
        result |= newCarry ? 0x01 : 0x00;
    }

    setFlag(Flag::Z, setZero ? (result == 0) : false);
    setFlag(Flag::N, false);
    setFlag(Flag::H, false);
    setFlag(Flag::C, newCarry);
    return result;
}

uint8_t Cpu::rotateRight(uint8_t value, bool throughCarry, bool setZero) {
    const bool oldCarry = flag(Flag::C);
    const bool newCarry = (value & 0x01) != 0;
    uint8_t result = static_cast<uint8_t>(value >> 1);

    if (throughCarry) {
        result |= oldCarry ? 0x80 : 0x00;
    } else {
        result |= newCarry ? 0x80 : 0x00;
    }

    setFlag(Flag::Z, setZero ? (result == 0) : false);
    setFlag(Flag::N, false);
    setFlag(Flag::H, false);
    setFlag(Flag::C, newCarry);
    return result;
}

int Cpu::executeCb(Mmu& mmu) {
    const uint8_t opcode = fetch8(mmu); // M2: tick
    const uint8_t x = opcode >> 6;
    const uint8_t y = (opcode >> 3) & 0x07;
    const uint8_t z = opcode & 0x07;

    if (x == 0) {
        uint8_t value = cbRead(mmu, z); // ticks if z==6

        switch (y) {
        case 0:
            value = rotateLeft(value, false, true);
            break;
        case 1:
            value = rotateRight(value, false, true);
            break;
        case 2:
            value = rotateLeft(value, true, true);
            break;
        case 3:
            value = rotateRight(value, true, true);
            break;
        case 4: {
            const bool carry = (value & 0x80) != 0;
            value = static_cast<uint8_t>(value << 1);
            setFlag(Flag::Z, value == 0);
            setFlag(Flag::N, false);
            setFlag(Flag::H, false);
            setFlag(Flag::C, carry);
            break;
        }
        case 5: {
            const bool carry = (value & 0x01) != 0;
            value = static_cast<uint8_t>((value >> 1) | (value & 0x80));
            setFlag(Flag::Z, value == 0);
            setFlag(Flag::N, false);
            setFlag(Flag::H, false);
            setFlag(Flag::C, carry);
            break;
        }
        case 6:
            value = static_cast<uint8_t>((value << 4) | (value >> 4));
            setFlag(Flag::Z, value == 0);
            setFlag(Flag::N, false);
            setFlag(Flag::H, false);
            setFlag(Flag::C, false);
            break;
        case 7: {
            const bool carry = (value & 0x01) != 0;
            value = static_cast<uint8_t>(value >> 1);
            setFlag(Flag::Z, value == 0);
            setFlag(Flag::N, false);
            setFlag(Flag::H, false);
            setFlag(Flag::C, carry);
            break;
        }
        default:
            break;
        }

        cbWrite(mmu, z, value); // ticks if z==6
        return z == 6 ? 16 : 8;
    }

    if (x == 1) {
        const uint8_t value = cbRead(mmu, z); // ticks if z==6
        const bool bitSet = (value & static_cast<uint8_t>(1u << y)) != 0;
        setFlag(Flag::Z, !bitSet);
        setFlag(Flag::N, false);
        setFlag(Flag::H, true);
        return z == 6 ? 12 : 8;
    }

    if (x == 2) {
        uint8_t value = cbRead(mmu, z); // ticks if z==6
        value = static_cast<uint8_t>(value & ~static_cast<uint8_t>(1u << y));
        cbWrite(mmu, z, value); // ticks if z==6
        return z == 6 ? 16 : 8;
    }

    uint8_t value = cbRead(mmu, z); // ticks if z==6
    value = static_cast<uint8_t>(value | static_cast<uint8_t>(1u << y));
    cbWrite(mmu, z, value); // ticks if z==6
    return z == 6 ? 16 : 8;
}

uint8_t Cpu::cbRead(Mmu& mmu, uint8_t regIndex) {
    return readReg8(mmu, regIndex);
}

void Cpu::cbWrite(Mmu& mmu, uint8_t regIndex, uint8_t value) {
    writeReg8(mmu, regIndex, value);
}

int Cpu::serviceInterruptIfNeeded(Mmu& mmu) {
    const uint8_t pending = mmu.pendingInterrupts();
    if (halted_) {
        if (pending == 0) {
            return 0;
        }

        halted_ = false;

        // Wake from HALT when interrupt becomes pending, even if IME=0.
        if (!ime_) {
            return 0;
        }
    } else if (pending == 0 || !ime_) {
        return 0;
    }

    uint8_t interruptBit = 0;
    while (((pending >> interruptBit) & 0x01) == 0) {
        ++interruptBit;
    }

    ime_ = false;
    imeDelay_ = 0;
    mmu.setInterruptFlags(static_cast<uint8_t>(mmu.interruptFlags() & ~(1u << interruptBit)));

    emitMCycle(); // M1: internal
    emitMCycle(); // M2: internal

    push16(mmu, pc_); // M3+M4: 2 ticks (inside push16)

    switch (interruptBit) {
    case Mmu::kInterruptVBlank:
        pc_ = 0x0040;
        break;
    case Mmu::kInterruptLcdStat:
        pc_ = 0x0048;
        break;
    case Mmu::kInterruptTimer:
        pc_ = 0x0050;
        break;
    case Mmu::kInterruptSerial:
        pc_ = 0x0058;
        break;
    case Mmu::kInterruptJoypad:
        pc_ = 0x0060;
        break;
    default:
        pc_ = 0x0040;
        break;
    }

    emitMCycle(); // M5: internal (set PC)

    return 20;
}

void Cpu::push16(Mmu& mmu, uint16_t value) {
    mmu.maybeTriggerOamBug(sp_);
    mmu.write8Cpu(static_cast<uint16_t>(--sp_), static_cast<uint8_t>(value >> 8));
    emitMCycle(); // tick for push high byte
    mmu.write8Cpu(static_cast<uint16_t>(--sp_), static_cast<uint8_t>(value & 0x00FF));
    emitMCycle(); // tick for push low byte
}

uint16_t Cpu::pop16(Mmu& mmu) {
    mmu.maybeTriggerOamBug(sp_);
    const uint8_t lo = mmu.read8Cpu(sp_++);
    emitMCycle(); // tick for pop low byte
    const uint8_t hi = mmu.read8Cpu(sp_++);
    emitMCycle(); // tick for pop high byte
    return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
}

} // namespace gb
