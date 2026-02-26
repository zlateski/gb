#!/usr/bin/env python3
"""Deep-dive into the multicart: startup, game table, and launch mechanism."""
import sys

ROM_PATH = sys.argv[1] if len(sys.argv) > 1 else 'games/32-in-1.gb'
data = open(ROM_PATH, 'rb').read()

# Minimal disassembler (same as before, compact)
OPCODES = {
    0x00: ("NOP", 1), 0x01: ("LD BC, 0x{:04X}", 3), 0x02: ("LD (BC), A", 1),
    0x03: ("INC BC", 1), 0x04: ("INC B", 1), 0x05: ("DEC B", 1),
    0x06: ("LD B, 0x{:02X}", 2), 0x07: ("RLCA", 1), 0x08: ("LD (0x{:04X}), SP", 3),
    0x09: ("ADD HL, BC", 1), 0x0A: ("LD A, (BC)", 1), 0x0B: ("DEC BC", 1),
    0x0C: ("INC C", 1), 0x0D: ("DEC C", 1), 0x0E: ("LD C, 0x{:02X}", 2),
    0x0F: ("RRCA", 1), 0x10: ("STOP", 2),
    0x11: ("LD DE, 0x{:04X}", 3), 0x12: ("LD (DE), A", 1), 0x13: ("INC DE", 1),
    0x14: ("INC D", 1), 0x15: ("DEC D", 1), 0x16: ("LD D, 0x{:02X}", 2),
    0x17: ("RLA", 1), 0x18: ("JR {:+d}", 2), 0x19: ("ADD HL, DE", 1),
    0x1A: ("LD A, (DE)", 1), 0x1B: ("DEC DE", 1), 0x1C: ("INC E", 1),
    0x1D: ("DEC E", 1), 0x1E: ("LD E, 0x{:02X}", 2), 0x1F: ("RRA", 1),
    0x20: ("JR NZ, {:+d}", 2), 0x21: ("LD HL, 0x{:04X}", 3),
    0x22: ("LD (HL+), A", 1), 0x23: ("INC HL", 1), 0x24: ("INC H", 1),
    0x25: ("DEC H", 1), 0x26: ("LD H, 0x{:02X}", 2), 0x27: ("DAA", 1),
    0x28: ("JR Z, {:+d}", 2), 0x29: ("ADD HL, HL", 1),
    0x2A: ("LD A, (HL+)", 1), 0x2B: ("DEC HL", 1), 0x2C: ("INC L", 1),
    0x2D: ("DEC L", 1), 0x2E: ("LD L, 0x{:02X}", 2), 0x2F: ("CPL", 1),
    0x30: ("JR NC, {:+d}", 2), 0x31: ("LD SP, 0x{:04X}", 3),
    0x32: ("LD (HL-), A", 1), 0x33: ("INC SP", 1), 0x34: ("INC (HL)", 1),
    0x35: ("DEC (HL)", 1), 0x36: ("LD (HL), 0x{:02X}", 2), 0x37: ("SCF", 1),
    0x38: ("JR C, {:+d}", 2), 0x39: ("ADD HL, SP", 1),
    0x3A: ("LD A, (HL-)", 1), 0x3B: ("DEC SP", 1), 0x3C: ("INC A", 1),
    0x3D: ("DEC A", 1), 0x3E: ("LD A, 0x{:02X}", 2), 0x3F: ("CCF", 1),
    0x76: ("HALT", 1), 0x77: ("LD (HL), A", 1),
    0xA7: ("AND A", 1), 0xAF: ("XOR A", 1), 0xB7: ("OR A", 1),
    0xBE: ("CP (HL)", 1),
    0xC0: ("RET NZ", 1), 0xC1: ("POP BC", 1), 0xC2: ("JP NZ, 0x{:04X}", 3),
    0xC3: ("JP 0x{:04X}", 3), 0xC4: ("CALL NZ, 0x{:04X}", 3), 0xC5: ("PUSH BC", 1),
    0xC6: ("ADD A, 0x{:02X}", 2), 0xC7: ("RST 0x00", 1), 0xC8: ("RET Z", 1),
    0xC9: ("RET", 1), 0xCA: ("JP Z, 0x{:04X}", 3), 0xCB: ("PREFIX CB", 2),
    0xCC: ("CALL Z, 0x{:04X}", 3), 0xCD: ("CALL 0x{:04X}", 3),
    0xCE: ("ADC A, 0x{:02X}", 2), 0xCF: ("RST 0x08", 1),
    0xD0: ("RET NC", 1), 0xD1: ("POP DE", 1), 0xD2: ("JP NC, 0x{:04X}", 3),
    0xD4: ("CALL NC, 0x{:04X}", 3), 0xD5: ("PUSH DE", 1),
    0xD6: ("SUB 0x{:02X}", 2), 0xD7: ("RST 0x10", 1), 0xD8: ("RET C", 1),
    0xD9: ("RETI", 1), 0xDA: ("JP C, 0x{:04X}", 3),
    0xDC: ("CALL C, 0x{:04X}", 3), 0xDE: ("SBC A, 0x{:02X}", 2),
    0xDF: ("RST 0x18", 1),
    0xE0: ("LDH (0xFF{:02X}), A", 2), 0xE1: ("POP HL", 1),
    0xE2: ("LD (0xFF00+C), A", 1), 0xE5: ("PUSH HL", 1),
    0xE6: ("AND 0x{:02X}", 2), 0xE7: ("RST 0x20", 1),
    0xE8: ("ADD SP, {:+d}", 2), 0xE9: ("JP HL", 1),
    0xEA: ("LD (0x{:04X}), A", 3), 0xEE: ("XOR 0x{:02X}", 2),
    0xEF: ("RST 0x28", 1),
    0xF0: ("LDH A, (0xFF{:02X})", 2), 0xF1: ("POP AF", 1),
    0xF2: ("LD A, (0xFF00+C)", 1), 0xF3: ("DI", 1), 0xF5: ("PUSH AF", 1),
    0xF6: ("OR 0x{:02X}", 2), 0xF7: ("RST 0x30", 1),
    0xF8: ("LD HL, SP+{:+d}", 2), 0xF9: ("LD SP, HL", 1),
    0xFA: ("LD A, (0x{:04X})", 3), 0xFB: ("EI", 1),
    0xFE: ("CP 0x{:02X}", 2), 0xFF: ("RST 0x38", 1),
}
REG_NAMES = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A']
for dst in range(8):
    for src in range(8):
        op = 0x40 + dst * 8 + src
        if op not in OPCODES:
            OPCODES[op] = (f"LD {REG_NAMES[dst]}, {REG_NAMES[src]}", 1)
ALU_NAMES = ['ADD A,', 'ADC A,', 'SUB', 'SBC A,', 'AND', 'XOR', 'OR', 'CP']
for alu in range(8):
    for src in range(8):
        op = 0x80 + alu * 8 + src
        if op not in OPCODES:
            OPCODES[op] = (f"{ALU_NAMES[alu]} {REG_NAMES[src]}", 1)
CB_PREFIXED = {}
CB_NAMES = ['RLC', 'RRC', 'RL', 'RR', 'SLA', 'SRA', 'SWAP', 'SRL']
for grp in range(8):
    for r in range(8):
        CB_PREFIXED[grp * 8 + r] = f"{CB_NAMES[grp]} {REG_NAMES[r]}"
for bit in range(8):
    for r in range(8):
        CB_PREFIXED[0x40 + bit * 8 + r] = f"BIT {bit}, {REG_NAMES[r]}"
        CB_PREFIXED[0x80 + bit * 8 + r] = f"RES {bit}, {REG_NAMES[r]}"
        CB_PREFIXED[0xC0 + bit * 8 + r] = f"SET {bit}, {REG_NAMES[r]}"

def disasm(rom, foff, cpu, count=20):
    lines = []
    off = foff
    for _ in range(count):
        if off >= len(rom): break
        op = rom[off]
        if op == 0xCB and off + 1 < len(rom):
            cb = rom[off+1]
            mn = CB_PREFIXED.get(cb, f"CB 0x{cb:02X}")
            lines.append(f"  {cpu:04X} [{off:05X}]: {op:02X} {cb:02X}        {mn}")
            off += 2; cpu += 2
        elif op in OPCODES:
            fmt, l = OPCODES[op]
            raw = rom[off:off+l]
            hx = ' '.join(f'{b:02X}' for b in raw)
            if l == 1: mn = fmt
            elif l == 2:
                imm = raw[1]
                if 'JR' in fmt:
                    s = imm if imm < 128 else imm - 256
                    t = cpu + 2 + s
                    mn = fmt.format(s) + f"  ; -> 0x{t:04X}"
                else:
                    mn = fmt.format(imm)
            else:
                mn = fmt.format(raw[1] | (raw[2] << 8))
            lines.append(f"  {cpu:04X} [{off:05X}]: {hx:12s}  {mn}")
            off += l; cpu += l
        else:
            lines.append(f"  {cpu:04X} [{off:05X}]: {op:02X}            DB 0x{op:02X}")
            off += 1; cpu += 1
    return lines

# ============================================================================
# A. Startup: 0x6500 (jumped to from 0x0101: JP 0x6500)
# ============================================================================
print("=" * 70)
print("A. Startup routine at CPU 0x6500 (file 0x6500)")
print("=" * 70)
for line in disasm(data, 0x6500, 0x6500, 60):
    print(line)

# ============================================================================
# B. What's at file offset 0x6683? (The CPU address depends on bank mapping)
# ============================================================================
print("\n" + "=" * 70)
print("B. File offset 0x6683 (bank 1, CPU 0x2683)")
print("=" * 70)
# Raw hex
print(f"  Raw: {data[0x6670:0x66B0].hex(' ')}")
print()
for line in disasm(data, 0x6660, 0x2660, 50):
    print(line)

# ============================================================================
# C. What's at CPU 0x750D (called from 0x7FF3)
# ============================================================================
print("\n" + "=" * 70)
print("C. CPU 0x750D (file 0x750D, called from 0x7FF3)")
print("=" * 70)
for line in disasm(data, 0x750D, 0x750D, 40):
    print(line)

# ============================================================================
# D. The densely packed 0x0100 pointers at 0x1E76 — this looks like game table
# ============================================================================
print("\n" + "=" * 70)
print("D. Game table area 1: file 0x1E60-0x1F00 (CPU 0x1E60)")
print("=" * 70)
# These are 5-byte or variable-length entries; let's dump raw
for i in range(0x1E60, 0x1F00, 16):
    hx = data[i:i+16].hex(' ')
    print(f"  {i:04X}: {hx}")
# Try to interpret as a table of entries with bank number + JP target
# Look at the pattern: byte, 00 01 (0x0100 le) repeated
# Actually it might be: bank_number, entry_point_lo, entry_point_hi
print("\nInterpreting as 3-byte entries (bank, addr_lo, addr_hi):")
off = 0x1E76
while off < 0x1EE6:
    if off + 2 < len(data):
        bank_num = data[off]
        addr = data[off+1] | (data[off+2] << 8)
        print(f"  [{off:04X}] Bank/val: {bank_num:3d} (0x{bank_num:02X}), Addr: 0x{addr:04X}")
        off += 3
    else:
        break

# Also 0x28FE area
print("\n" + "=" * 70)
print("D2. Game table area 2: file 0x28F0-0x2970 (CPU 0x28F0)")
print("=" * 70)
for i in range(0x28F0, 0x2970, 16):
    hx = data[i:i+16].hex(' ')
    print(f"  {i:04X}: {hx}")

# ============================================================================
# E. Look at what's at 0x66A5-0x66B0 (contains both 0x0150 and 0x0100 refs)
# ============================================================================
print("\n" + "=" * 70)
print("E. Area around 0x66A0 (file offset, bank 1, CPU 0x26A0)")
print("=" * 70)
for line in disasm(data, 0x6680, 0x2680, 40):
    print(line)

# ============================================================================
# F. Game launch code — look for state 0x0A/0x0B/0x0C in jump table
# ============================================================================
print("\n" + "=" * 70)
print("F. Jump table entries and state machine")
print("=" * 70)
# The jump table at 0x054C has entries as 2-byte LE addresses
print("Jump table at 0x054C:")
for i in range(0, 30, 2):
    off = 0x054C + i
    addr = data[off] | (data[off+1] << 8)
    state = i // 2
    print(f"  State {state:2d}: JP 0x{addr:04X}")

# State 0x0B (index 11) and 0x0C (index 12) from the jump table
# Let's see state 3 = 0x0613, which the user hinted at
for state_addr, name in [(0x0613, "State 3 (0x0613)"), (0x06A2, "State 5 (0x06A2)"),
                          (0x0773, "State 6 (0x0773)"), (0x07A4, "State 7 (0x07A4)"),
                          (0x07D3, "State 8 (0x07D3)"),
                          (0x0805, "State 9 (0x0805)"), (0x0839, "State 10 (0x0839)")]:
    print(f"\n--- {name} ---")
    for line in disasm(data, state_addr, state_addr, 30):
        print(line)

# ============================================================================
# G. Look for the game selection mechanism — what sets 0xCA45?
# ============================================================================
print("\n" + "=" * 70)
print("G. Code that writes to 0xCA45 (game selection variable)")
print("=" * 70)
# Search for EA 45 CA (LD (0xCA45), A) in banks 0-1
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA and data[off+1] == 0x45 and data[off+2] == 0xCA:
        s = max(0, off - 20)
        print(f"\n  File 0x{off:04X} CPU 0x{off:04X if off < 0x4000 else 0x4000 + (off % 0x4000):04X}:")
        for line in disasm(data, s, s if s < 0x4000 else 0x4000 + (s % 0x4000), 30):
            print(line)

# ============================================================================
# H. Check 0x6800 (JP from 0x7FF0) — this might be the VBlank handler
# ============================================================================
print("\n" + "=" * 70)
print("H. VBlank/main loop at 0x6800 (jumped from 0x7FF0)")
print("=" * 70)
for line in disasm(data, 0x6800, 0x6800, 40):
    print(line)

# ============================================================================
# I. Look at 0x0150 in more detail — alternate entry  
# ============================================================================
print("\n" + "=" * 70)
print("I. 0x0150 — game entry point after bank switch")
print("=" * 70)
for line in disasm(data, 0x0150, 0x0150, 60):
    print(line)

# ============================================================================
# J. Check if 0x0150 route does a different init — trace to understand
#    what happens after game selection
# ============================================================================
print("\n" + "=" * 70)
print("J. File 0x66A0-0x66D0 raw hex + disasm")
print("=" * 70)
for i in range(0x6690, 0x66D0, 16):
    hx = data[i:i+16].hex(' ')
    print(f"  {i:04X}: {hx}")
for line in disasm(data, 0x6690, 0x2690, 30):
    print(line)

print("\nDone.")
