#!/usr/bin/env python3
"""Focused analysis of the multicart menu's bank-switch mechanism."""
import sys

ROM_PATH = sys.argv[1] if len(sys.argv) > 1 else 'games/32-in-1.gb'
data = open(ROM_PATH, 'rb').read()

# Minimal disassembler
OPCODES = {
    0x00: ("NOP", 1), 0x01: ("LD BC, 0x{:04X}", 3), 0x02: ("LD (BC), A", 1),
    0x03: ("INC BC", 1), 0x04: ("INC B", 1), 0x05: ("DEC B", 1),
    0x06: ("LD B, 0x{:02X}", 2), 0x07: ("RLCA", 1), 0x08: ("LD (0x{:04X}), SP", 3),
    0x09: ("ADD HL, BC", 1), 0x0A: ("LD A, (BC)", 1), 0x0B: ("DEC BC", 1),
    0x0C: ("INC C", 1), 0x0D: ("DEC C", 1), 0x0E: ("LD C, 0x{:02X}", 2),
    0x0F: ("RRCA", 1), 0x10: ("STOP", 2),
    0x11: ("LD DE, 0x{:04X}", 3), 0x12: ("LD (DE), A", 1), 0x13: ("INC DE", 1),
    0x14: ("INC D", 1), 0x15: ("DEC D", 1), 0x16: ("LD D, 0x{:02X}", 2),
    0x17: ("RLA", 1), 0x18: ("JR {:+d}", 2),
    0x19: ("ADD HL, DE", 1), 0x1A: ("LD A, (DE)", 1), 0x1B: ("DEC DE", 1),
    0x1C: ("INC E", 1), 0x1D: ("DEC E", 1), 0x1E: ("LD E, 0x{:02X}", 2),
    0x1F: ("RRA", 1), 0x20: ("JR NZ, {:+d}", 2),
    0x21: ("LD HL, 0x{:04X}", 3), 0x22: ("LD (HL+), A", 1), 0x23: ("INC HL", 1),
    0x24: ("INC H", 1), 0x25: ("DEC H", 1), 0x26: ("LD H, 0x{:02X}", 2),
    0x27: ("DAA", 1), 0x28: ("JR Z, {:+d}", 2),
    0x29: ("ADD HL, HL", 1), 0x2A: ("LD A, (HL+)", 1), 0x2B: ("DEC HL", 1),
    0x2C: ("INC L", 1), 0x2D: ("DEC L", 1), 0x2E: ("LD L, 0x{:02X}", 2),
    0x2F: ("CPL", 1), 0x30: ("JR NC, {:+d}", 2),
    0x31: ("LD SP, 0x{:04X}", 3), 0x32: ("LD (HL-), A", 1), 0x33: ("INC SP", 1),
    0x34: ("INC (HL)", 1), 0x35: ("DEC (HL)", 1), 0x36: ("LD (HL), 0x{:02X}", 2),
    0x37: ("SCF", 1), 0x38: ("JR C, {:+d}", 2),
    0x39: ("ADD HL, SP", 1), 0x3A: ("LD A, (HL-)", 1), 0x3B: ("DEC SP", 1),
    0x3C: ("INC A", 1), 0x3D: ("DEC A", 1), 0x3E: ("LD A, 0x{:02X}", 2),
    0x3F: ("CCF", 1), 0x76: ("HALT", 1), 0x77: ("LD (HL), A", 1),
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

def cpu_addr(foff):
    bank = foff // 0x4000
    return foff if bank == 0 else 0x4000 + (foff % 0x4000)

# ============================================================================
# 1. What's at file offset 0x6683?
# ============================================================================
print("=" * 70)
print("1. RAW HEX at file offset 0x6683 (+/- 20 bytes)")
print("=" * 70)
start = 0x6683 - 20
end = 0x6683 + 20
print(f"  File 0x{start:04X}-0x{end:04X}:")
for i in range(start, end, 16):
    hx = data[i:i+16].hex(' ')
    print(f"  {i:04X}: {hx}")
print()
print("Disassembly around 0x6683 (CPU 0x2683, bank 1):")
for line in disasm(data, 0x6683 - 30, cpu_addr(0x6683 - 30), 35):
    print(line)

# ============================================================================
# 2. All LD (0x2000), A in banks 0-1 only (file 0x0000-0x7FFF)
# ============================================================================
print("\n" + "=" * 70)
print("2. LD (0x2000), A in banks 0-1 (file 0x0000-0x7FFF)")
print("=" * 70)
count = 0
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA and data[off+1] == 0x00 and data[off+2] == 0x20:
        count += 1
        print(f"\n  Hit at file 0x{off:04X} (CPU 0x{cpu_addr(off):04X}):")
        s = max(0, off - 20)
        for line in disasm(data, s, cpu_addr(s), 30):
            print(line)
if count == 0:
    print("  NONE FOUND")

# Also broader: any write to 0x2000-0x3FFF
print("\n--- All LD (0x2000-0x3FFF), A in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:
        a = data[off+1] | (data[off+2] << 8)
        if 0x2000 <= a <= 0x3FFF:
            print(f"  File 0x{off:04X} CPU 0x{cpu_addr(off):04X}: LD (0x{a:04X}), A")

# ============================================================================
# 3. JP/CALL to WRAM/HRAM in banks 0-1
# ============================================================================
print("\n" + "=" * 70)
print("3. JP/CALL to WRAM (C000-DFFF) or HRAM (FF80-FFFE) in banks 0-1")
print("=" * 70)
JP_OPS = {0xC3: "JP", 0xCD: "CALL", 0xC2: "JP NZ", 0xCA: "JP Z",
           0xD2: "JP NC", 0xDA: "JP C", 0xC4: "CALL NZ", 0xCC: "CALL Z",
           0xD4: "CALL NC", 0xDC: "CALL C"}
for off in range(0, min(0x8000, len(data) - 2)):
    op = data[off]
    if op in JP_OPS and off + 2 < len(data):
        t = data[off+1] | (data[off+2] << 8)
        if (0xC000 <= t <= 0xDFFF) or (0xFF80 <= t <= 0xFFFE):
            print(f"\n  File 0x{off:04X} CPU 0x{cpu_addr(off):04X}: {JP_OPS[op]} 0x{t:04X}")
            s = max(0, off - 10)
            for line in disasm(data, s, cpu_addr(s), 15):
                print(line)

# ============================================================================
# 4. Search for copy-to-WRAM/HRAM stubs in banks 0-1
# ============================================================================
print("\n" + "=" * 70)
print("4. Explicit writes to WRAM (LD A, imm; LD (CXxx), A) in banks 0-1")
print("=" * 70)
for off in range(0, min(0x8000, len(data) - 4)):
    if data[off] == 0x3E and data[off+2] == 0xEA:
        a = data[off+3] | (data[off+4] << 8)
        if 0xC000 <= a <= 0xDFFF or 0xFF80 <= a <= 0xFFFE:
            v = data[off+1]
            print(f"  File 0x{off:04X}: LD A, 0x{v:02X}; LD (0x{a:04X}), A")

# ============================================================================
# 5. The CALL targets from bank 0 into bank 1 space
# ============================================================================
print("\n" + "=" * 70)
print("5. Key subroutine targets")
print("=" * 70)
for target, desc in [(0x4603, "CALL 0x4603"), (0x6387, "CALL 0x6387"),
                     (0x0100, "Entry point 0x0100")]:
    foff = target if target < 0x4000 else 0x4000 + (target - 0x4000)
    print(f"\n--- {desc} (file 0x{foff:04X}) ---")
    for line in disasm(data, foff, target, 40):
        print(line)

# ============================================================================
# 6. Search the LAST few bytes of each game bank (0x7FF0-0x7FFF area)
#    Many multicarts put bank-switch trampolines at the end of bank 1
# ============================================================================
print("\n" + "=" * 70)
print("6. End of bank 1 (file 0x7FE0-0x7FFF) — trampoline area")
print("=" * 70)
for line in disasm(data, 0x7FE0, 0x7FE0, 20):
    print(line)
print("\nRaw hex:")
print(f"  7FE0: {data[0x7FE0:0x7FF0].hex(' ')}")
print(f"  7FF0: {data[0x7FF0:0x8000].hex(' ')}")

# Check 0x7FF0 and 0x7FF3 specifically (CALL 0x7FF3 was seen in games)
print("\n--- Code at 0x7FF3 (seen as CALL target) ---")
for line in disasm(data, 0x7FF3, 0x7FF3, 8):
    print(line)

# ============================================================================
# 7. Search for game table — look for LD HL, <table_addr> near game launch
# ============================================================================
print("\n" + "=" * 70)
print("7. Search for game index tables and WRAM game storage in banks 0-1")
print("=" * 70)

# Look for all LD A, (WRAM) in banks 0-1
print("--- LD A, (Cxxx/Dxxx) in banks 0-1 ---")
wram_reads = []
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xFA:
        a = data[off+1] | (data[off+2] << 8)
        if 0xC000 <= a <= 0xDFFF:
            wram_reads.append((off, a))
print(f"  Total: {len(wram_reads)} reads from WRAM")
# Group by WRAM address
from collections import Counter
wram_addrs = Counter(a for _, a in wram_reads)
print("  Most referenced WRAM addresses:")
for addr, cnt in wram_addrs.most_common(20):
    print(f"    0x{addr:04X}: {cnt} reads")

# Look for sequential even numbers anywhere in banks 0-1
print("\n--- Tables of even ascending values in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 8)):
    vals = list(data[off:off+8])
    if (vals[0] == 0 and vals[1] == 2 and vals[2] == 4 and vals[3] == 6
        and vals[4] == 8):
        ext = list(data[off:off+40])
        print(f"  File 0x{off:04X} CPU 0x{cpu_addr(off):04X}: {' '.join(f'{v:02X}' for v in ext)}")

# Also look for pointers to 0x0100 or 0x0150 (game entry points) 
print("\n--- Pointers to 0x0100/0x0150 in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 2)):
    lo, hi = data[off], data[off+1]
    addr = lo | (hi << 8)
    if addr in (0x0100, 0x0150):
        print(f"  File 0x{off:04X}: word 0x{addr:04X}")

# ============================================================================
# 8. Look at what at what 0x7FF3 does in the FIRST 32KB (bank 0/1)
#    and also check what entry point the games jump back to
# ============================================================================
print("\n" + "=" * 70)
print("8. What's at CPU 0x0150 and 0x0100 (typical game startup)")
print("=" * 70)
print("--- CPU 0x0100 ---")
for line in disasm(data, 0x100, 0x100, 10):
    print(line)
print("\n--- CPU 0x0150 ---")
for line in disasm(data, 0x150, 0x150, 20):
    print(line)

# ============================================================================
# 9. Disassemble the game launch trigger — trace from menu selection
# ============================================================================
print("\n" + "=" * 70)
print("9. Trace the menu logic in bank 0")
print("=" * 70)
# Let's look at jump tables pointed to from bank 0
# The user mentioned there's a jump table at 0x054C
print("--- Jump table area 0x0540-0x0600 ---")
for line in disasm(data, 0x0540, 0x0540, 60):
    print(line)

# ============================================================================
# 10. The critical question: LD (HL), A with HL=0x2000 area via indirect
# ============================================================================
print("\n" + "=" * 70)
print("10. LD HL, 0x2000-0x3FFF then LD (HL),A in banks 0-1")
print("=" * 70)
for off in range(0, min(0x8000, len(data) - 4)):
    if data[off] == 0x21:
        hl = data[off+1] | (data[off+2] << 8)
        if 0x2000 <= hl <= 0x3FFF:
            for j in range(off+3, min(off+15, 0x8000)):
                if data[j] in (0x77, 0x22, 0x32):  # LD (HL),A / LD (HL+),A / LD (HL-),A
                    print(f"  File 0x{off:04X}: LD HL, 0x{hl:04X} ... write at +{j-off}")
                    for line in disasm(data, off, cpu_addr(off), 12):
                        print(line)
                    break

# ============================================================================
# 11. Check writes via LD (0xFF00+C), A where C could be mapped to MBC area
#     Actually this writes to 0xFF00+C, not MBC. Skip.
#     Instead: look for LD (DE), A or LD (BC), A where DE/BC = 0x2000
# ============================================================================
print("\n" + "=" * 70)
print("11. LD DE/BC, 0x2000-0x3FFF followed by LD (DE/BC), A in banks 0-1")
print("=" * 70)
for off in range(0, min(0x8000, len(data) - 4)):
    if data[off] in (0x01, 0x11):  # LD BC/DE, imm16
        reg = "BC" if data[off] == 0x01 else "DE"
        val = data[off+1] | (data[off+2] << 8)
        if 0x2000 <= val <= 0x3FFF:
            wr_op = 0x02 if reg == "BC" else 0x12
            for j in range(off+3, min(off+15, 0x8000)):
                if data[j] == wr_op:
                    print(f"  File 0x{off:04X}: LD {reg}, 0x{val:04X} ... LD ({reg}), A at +{j-off}")
                    for line in disasm(data, off, cpu_addr(off), 12):
                        print(line)
                    break

# ============================================================================
# 12. Check for RST-based bank switch (some multicarts use RST 0x00 after
#     writing bank) — look for writes to low ROM followed by RST
# ============================================================================
print("\n" + "=" * 70)  
print("12. Search ENTIRE ROM for the game-launch trampoline pattern")
print("    Pattern: DI; LD A, reg; LD (0x2000), A; ... JP 0x0100/0x0150")
print("=" * 70)
for off in range(0, len(data) - 10):
    if data[off] == 0xF3:  # DI
        # Check if nearby there's LD (0x2000), A followed by JP to low address
        for j in range(off+1, min(off+8, len(data)-5)):
            if data[j] == 0xEA and data[j+1] == 0x00 and data[j+2] == 0x20:
                # Found DI ... LD (0x2000), A, look for JP
                for k in range(j+3, min(j+10, len(data)-2)):
                    if data[k] == 0xC3:
                        jp_t = data[k+1] | (data[k+2] << 8)
                        bank = off // 0x4000
                        print(f"\n  File 0x{off:05X} bank {bank} CPU 0x{cpu_addr(off):04X}:")
                        for line in disasm(data, off, cpu_addr(off), 15):
                            print(line)
                        break
                break

# ============================================================================
# 13. Find what references CALL 0x7FF3 within bank 1
# ============================================================================
print("\n" + "=" * 70)
print("13. CALL 0x7FF3 references in banks 0-1")
print("=" * 70)
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xCD and data[off+1] == 0xF3 and data[off+2] == 0x7F:
        print(f"  File 0x{off:04X} CPU 0x{cpu_addr(off):04X}: CALL 0x7FF3")
        s = max(0, off - 15)
        for line in disasm(data, s, cpu_addr(s), 20):
            print(line)

print("\nDone.")
