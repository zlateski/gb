#!/usr/bin/env python3
"""
Trace the bank-switching mechanism in a bootleg multicart ROM.
Analyzes 32-in-1.gb to find the mapper type, game launch code,
WRAM stubs, and game-to-bank mapping table.
"""
import sys
import struct

ROM_PATH = sys.argv[1] if len(sys.argv) > 1 else 'games/32-in-1.gb'
data = open(ROM_PATH, 'rb').read()

print(f"ROM: {ROM_PATH}")
print(f"Size: {len(data)} bytes ({len(data)//1024} KB, {len(data)//0x4000} banks)")
print(f"Header cartridge type: 0x{data[0x147]:02X}")
print(f"Header ROM size: 0x{data[0x148]:02X}")
print()

# ---------------------------------------------------------------------------
# Simple SM83/LR35902 disassembler (subset sufficient for analysis)
# ---------------------------------------------------------------------------

# Opcode table: (mnemonic_format, length)
# We only need enough to understand the control flow and memory writes.
OPCODES = {
    0x00: ("NOP", 1),
    0x01: ("LD BC, 0x{:04X}", 3),
    0x02: ("LD (BC), A", 1),
    0x03: ("INC BC", 1),
    0x04: ("INC B", 1),
    0x05: ("DEC B", 1),
    0x06: ("LD B, 0x{:02X}", 2),
    0x07: ("RLCA", 1),
    0x08: ("LD (0x{:04X}), SP", 3),
    0x09: ("ADD HL, BC", 1),
    0x0A: ("LD A, (BC)", 1),
    0x0B: ("DEC BC", 1),
    0x0C: ("INC C", 1),
    0x0D: ("DEC C", 1),
    0x0E: ("LD C, 0x{:02X}", 2),
    0x0F: ("RRCA", 1),
    0x10: ("STOP", 2),
    0x11: ("LD DE, 0x{:04X}", 3),
    0x12: ("LD (DE), A", 1),
    0x13: ("INC DE", 1),
    0x14: ("INC D", 1),
    0x15: ("DEC D", 1),
    0x16: ("LD D, 0x{:02X}", 2),
    0x17: ("RLA", 1),
    0x18: ("JR 0x{:02X}", 2),  # relative
    0x19: ("ADD HL, DE", 1),
    0x1A: ("LD A, (DE)", 1),
    0x1B: ("DEC DE", 1),
    0x1C: ("INC E", 1),
    0x1D: ("DEC E", 1),
    0x1E: ("LD E, 0x{:02X}", 2),
    0x1F: ("RRA", 1),
    0x20: ("JR NZ, {:+d}", 2),  # relative
    0x21: ("LD HL, 0x{:04X}", 3),
    0x22: ("LD (HL+), A", 1),
    0x23: ("INC HL", 1),
    0x24: ("INC H", 1),
    0x25: ("DEC H", 1),
    0x26: ("LD H, 0x{:02X}", 2),
    0x27: ("DAA", 1),
    0x28: ("JR Z, {:+d}", 2),  # relative
    0x29: ("ADD HL, HL", 1),
    0x2A: ("LD A, (HL+)", 1),
    0x2B: ("DEC HL", 1),
    0x2C: ("INC L", 1),
    0x2D: ("DEC L", 1),
    0x2E: ("LD L, 0x{:02X}", 2),
    0x2F: ("CPL", 1),
    0x30: ("JR NC, {:+d}", 2),
    0x31: ("LD SP, 0x{:04X}", 3),
    0x32: ("LD (HL-), A", 1),
    0x33: ("INC SP", 1),
    0x34: ("INC (HL)", 1),
    0x35: ("DEC (HL)", 1),
    0x36: ("LD (HL), 0x{:02X}", 2),
    0x37: ("SCF", 1),
    0x38: ("JR C, {:+d}", 2),
    0x39: ("ADD HL, SP", 1),
    0x3A: ("LD A, (HL-)", 1),
    0x3B: ("DEC SP", 1),
    0x3C: ("INC A", 1),
    0x3D: ("DEC A", 1),
    0x3E: ("LD A, 0x{:02X}", 2),
    0x3F: ("CCF", 1),
    # 0x40-0x7F: LD r, r' and HALT (0x76)
    0x76: ("HALT", 1),
    0x77: ("LD (HL), A", 1),
    0x78: ("LD A, B", 1),
    0x79: ("LD A, C", 1),
    0x7A: ("LD A, D", 1),
    0x7B: ("LD A, E", 1),
    0x7C: ("LD A, H", 1),
    0x7D: ("LD A, L", 1),
    0x7E: ("LD A, (HL)", 1),
    0x7F: ("LD A, A", 1),
    0x80: ("ADD A, B", 1),
    0x87: ("ADD A, A", 1),
    0xA7: ("AND A", 1),
    0xA0: ("AND B", 1),
    0xAF: ("XOR A", 1),
    0xB0: ("OR B", 1),
    0xB1: ("OR C", 1),
    0xB7: ("OR A", 1),
    0xBE: ("CP (HL)", 1),
    0xC0: ("RET NZ", 1),
    0xC1: ("POP BC", 1),
    0xC2: ("JP NZ, 0x{:04X}", 3),
    0xC3: ("JP 0x{:04X}", 3),
    0xC4: ("CALL NZ, 0x{:04X}", 3),
    0xC5: ("PUSH BC", 1),
    0xC6: ("ADD A, 0x{:02X}", 2),
    0xC7: ("RST 0x00", 1),
    0xC8: ("RET Z", 1),
    0xC9: ("RET", 1),
    0xCA: ("JP Z, 0x{:04X}", 3),
    0xCB: ("PREFIX CB", 2),  # handled separately
    0xCC: ("CALL Z, 0x{:04X}", 3),
    0xCD: ("CALL 0x{:04X}", 3),
    0xCE: ("ADC A, 0x{:02X}", 2),
    0xCF: ("RST 0x08", 1),
    0xD0: ("RET NC", 1),
    0xD1: ("POP DE", 1),
    0xD2: ("JP NC, 0x{:04X}", 3),
    0xD4: ("CALL NC, 0x{:04X}", 3),
    0xD5: ("PUSH DE", 1),
    0xD6: ("SUB 0x{:02X}", 2),
    0xD7: ("RST 0x10", 1),
    0xD8: ("RET C", 1),
    0xD9: ("RETI", 1),
    0xDA: ("JP C, 0x{:04X}", 3),
    0xDC: ("CALL C, 0x{:04X}", 3),
    0xDE: ("SBC A, 0x{:02X}", 2),
    0xDF: ("RST 0x18", 1),
    0xE0: ("LDH (0xFF{:02X}), A", 2),
    0xE1: ("POP HL", 1),
    0xE2: ("LD (0xFF00+C), A", 1),
    0xE5: ("PUSH HL", 1),
    0xE6: ("AND 0x{:02X}", 2),
    0xE7: ("RST 0x20", 1),
    0xE8: ("ADD SP, {:+d}", 2),
    0xE9: ("JP HL", 1),
    0xEA: ("LD (0x{:04X}), A", 3),
    0xEE: ("XOR 0x{:02X}", 2),
    0xEF: ("RST 0x28", 1),
    0xF0: ("LDH A, (0xFF{:02X})", 2),
    0xF1: ("POP AF", 1),
    0xF2: ("LD A, (0xFF00+C)", 1),
    0xF3: ("DI", 1),
    0xF5: ("PUSH AF", 1),
    0xF6: ("OR 0x{:02X}", 2),
    0xF7: ("RST 0x30", 1),
    0xF8: ("LD HL, SP+{:+d}", 2),
    0xF9: ("LD SP, HL", 1),
    0xFA: ("LD A, (0x{:04X})", 3),
    0xFB: ("EI", 1),
    0xFE: ("CP 0x{:02X}", 2),
    0xFF: ("RST 0x38", 1),
}

# Fill in LD r, r' opcodes (0x40-0x7F range, except 0x76=HALT)
REG_NAMES = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A']
for dst in range(8):
    for src in range(8):
        op = 0x40 + dst * 8 + src
        if op not in OPCODES:
            dn = REG_NAMES[dst]
            sn = REG_NAMES[src]
            OPCODES[op] = (f"LD {dn}, {sn}", 1)

# Fill in ALU ops
ALU_NAMES = ['ADD A,', 'ADC A,', 'SUB', 'SBC A,', 'AND', 'XOR', 'OR', 'CP']
for alu in range(8):
    for src in range(8):
        op = 0x80 + alu * 8 + src
        if op not in OPCODES:
            sn = REG_NAMES[src]
            OPCODES[op] = (f"{ALU_NAMES[alu]} {sn}", 1)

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


def disasm_at(rom, file_offset, cpu_addr, count=20):
    """Disassemble `count` instructions starting at file_offset, showing cpu_addr."""
    lines = []
    off = file_offset
    for _ in range(count):
        if off >= len(rom):
            break
        op = rom[off]
        if op == 0xCB:
            if off + 1 < len(rom):
                cb_op = rom[off + 1]
                mnem = CB_PREFIXED.get(cb_op, f"CB 0x{cb_op:02X}")
                hexb = f"{op:02X} {cb_op:02X}"
                lines.append(f"  {cpu_addr:04X}: {hexb:12s}  {mnem}")
                off += 2
                cpu_addr += 2
            else:
                break
        elif op in OPCODES:
            fmt, length = OPCODES[op]
            raw = rom[off:off+length]
            hexb = ' '.join(f'{b:02X}' for b in raw)
            if length == 1:
                mnem = fmt
            elif length == 2:
                imm = raw[1]
                if 'JR' in fmt:
                    # Signed offset for JR
                    signed = imm if imm < 128 else imm - 256
                    target = cpu_addr + 2 + signed
                    mnem = fmt.format(signed) + f"  ; -> 0x{target:04X}"
                else:
                    mnem = fmt.format(imm)
            elif length == 3:
                imm16 = raw[1] | (raw[2] << 8)
                mnem = fmt.format(imm16)
            lines.append(f"  {cpu_addr:04X}: {hexb:12s}  {mnem}")
            off += length
            cpu_addr += length
        else:
            hexb = f"{op:02X}"
            lines.append(f"  {cpu_addr:04X}: {hexb:12s}  DB 0x{op:02X}")
            off += 1
            cpu_addr += 1
    return lines


def file_offset_to_cpu(off):
    """Convert file offset to CPU address (bank 0 = 0x0000, bank 1+ = 0x4000)."""
    bank = off // 0x4000
    if bank == 0:
        return off
    else:
        return 0x4000 + (off % 0x4000)


# ============================================================================
# (a) Search banks 0-1 for WRAM/HRAM copy stubs and writes to MBC registers
# ============================================================================
print("=" * 72)
print("SECTION A: Search banks 0-1 for copy-to-WRAM/HRAM stubs & MBC writes")
print("=" * 72)

# Search for LD (imm16), A where imm16 is in MBC register ranges
print("\n--- Writes to MBC registers (0x2000-0x7FFF) via LD (imm16), A ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:  # LD (imm16), A
        addr = data[off + 1] | (data[off + 2] << 8)
        if 0x2000 <= addr <= 0x7FFF:
            bank = off // 0x4000
            cpu = file_offset_to_cpu(off)
            print(f"\n  File offset 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}): LD (0x{addr:04X}), A")
            # Disassemble context around it
            start = max(0, off - 15)
            cpu_start = file_offset_to_cpu(start)
            for line in disasm_at(data, start, cpu_start, 20):
                print(line)

# Search for LD HL, <MBC addr> followed by LD (HL), A
print("\n--- Writes to MBC registers via LD (HL), A ---")
for off in range(0, min(0x8000, len(data) - 4)):
    if data[off] == 0x21:  # LD HL, imm16
        hl = data[off + 1] | (data[off + 2] << 8)
        if 0x2000 <= hl <= 0x7FFF:
            # Look ahead for LD (HL), A = 0x77
            for j in range(off + 3, min(off + 12, 0x8000)):
                if data[j] == 0x77:
                    bank = off // 0x4000
                    cpu = file_offset_to_cpu(off)
                    print(f"\n  File 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}): LD HL, 0x{hl:04X} ... LD (HL), A at +{j-off}")
                    for line in disasm_at(data, off, cpu, 15):
                        print(line)
                    break

# Search for copy loops to WRAM/HRAM
# Common pattern: LD HL, <src>; LD DE, <WRAM/HRAM dest>; LD BC, <count>; copy loop
# Or: LD HL, <src>; LD DE, <dest>; copy with LD A,(HL+); LD (DE),A; INC DE; DEC BC
print("\n--- Copy-to-WRAM/HRAM patterns (LD DE, 0xC0xx-0xFFxx) ---")
for off in range(0, min(0x8000, len(data) - 5)):
    if data[off] == 0x11:  # LD DE, imm16
        de = data[off + 1] | (data[off + 2] << 8)
        if (0xC000 <= de <= 0xDFFF) or (0xFF80 <= de <= 0xFFFE):
            # Check nearby for a copy pattern
            # Look for LD A, (HL+) [0x2A] or LD A, (HL) [0x7E] nearby
            snippet = data[off:min(off+20, 0x8000)]
            if 0x2A in snippet or 0x7E in snippet:
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                print(f"\n  File 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}): LD DE, 0x{de:04X}")
                start = max(0, off - 5)
                for line in disasm_at(data, start, file_offset_to_cpu(start), 25):
                    print(line)

# Also search for LD HL pointing to WRAM/HRAM as destination with (HL+) writes
print("\n--- JP/CALL to WRAM (0xC000-0xDFFF) or HRAM (0xFF80+) ---")
for off in range(0, min(0x8000, len(data) - 2)):
    op = data[off]
    if op in (0xC3, 0xCD, 0xC2, 0xCA, 0xD2, 0xDA, 0xC4, 0xCC, 0xD4, 0xDC):
        if off + 2 < len(data):
            target = data[off + 1] | (data[off + 2] << 8)
            if (0xC000 <= target <= 0xDFFF) or (0xFF80 <= target <= 0xFFFE):
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                op_name = {0xC3: "JP", 0xCD: "CALL", 0xC2: "JP NZ", 0xCA: "JP Z",
                           0xD2: "JP NC", 0xDA: "JP C", 0xC4: "CALL NZ", 0xCC: "CALL Z",
                           0xD4: "CALL NC", 0xDC: "CALL C"}.get(op, "?")
                print(f"\n  File 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}): {op_name} 0x{target:04X}")
                start = max(0, off - 10)
                for line in disasm_at(data, start, file_offset_to_cpu(start), 20):
                    print(line)

# ============================================================================
# (b) Disassemble around file offset 0x6683 (bank 1, writes to 0x2000)
# ============================================================================
print("\n" + "=" * 72)
print("SECTION B: Disassembly around file offset 0x6683 (bank 1)")
print("=" * 72)
print("\n  File offset 0x6683 = bank 1, CPU addr 0x2683")
# Show 30 bytes of context before and disassemble from there
start = 0x6683 - 30
cpu_start = file_offset_to_cpu(start)
print(f"\n  Starting from file offset 0x{start:04X} (CPU 0x{cpu_start:04X}):")
for line in disasm_at(data, start, cpu_start, 40):
    print(line)

# ============================================================================
# (c) Search ALL banks for writes to 0x2000 (EA 00 20)
# ============================================================================
print("\n" + "=" * 72)
print("SECTION C: Search ALL banks for LD (0x2000), A [EA 00 20]")
print("=" * 72)
for off in range(0, len(data) - 2):
    if data[off] == 0xEA and data[off + 1] == 0x00 and data[off + 2] == 0x20:
        bank = off // 0x4000
        cpu = file_offset_to_cpu(off)
        print(f"\n  File 0x{off:05X} (bank {bank:2d}, CPU 0x{cpu:04X})")
        start = max(0, off - 10)
        for line in disasm_at(data, start, file_offset_to_cpu(start), 15):
            print(line)

# Also search for writes to 0x2000-0x3FFF range broadly
print("\n--- All LD (0x2xxx/0x3xxx), A across entire ROM ---")
found = []
for off in range(0, len(data) - 2):
    if data[off] == 0xEA:
        addr = data[off + 1] | (data[off + 2] << 8)
        if 0x2000 <= addr <= 0x3FFF:
            bank = off // 0x4000
            cpu = file_offset_to_cpu(off)
            found.append((off, bank, cpu, addr))
print(f"  Total writes to 0x2000-0x3FFF: {len(found)}")
for off, bank, cpu, addr in found:
    print(f"    File 0x{off:05X} bank {bank:2d} CPU 0x{cpu:04X}: LD (0x{addr:04X}), A")

# Also check for writes to 0x0000-0x1FFF, 0x4000-0x5FFF, 0x6000-0x7FFF across all banks
for region_name, lo, hi in [("0x0000-0x1FFF", 0x0000, 0x1FFF),
                             ("0x4000-0x5FFF", 0x4000, 0x5FFF),
                             ("0x6000-0x7FFF", 0x6000, 0x7FFF)]:
    found = []
    for off in range(0, len(data) - 2):
        if data[off] == 0xEA:
            addr = data[off + 1] | (data[off + 2] << 8)
            if lo <= addr <= hi:
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                found.append((off, bank, cpu, addr))
    if found:
        print(f"\n--- All LD ({region_name}), A across entire ROM: {len(found)} ---")
        for off, bank, cpu, addr in found[:30]:
            ctx_before = data[max(0, off-3):off].hex(' ')
            print(f"    File 0x{off:05X} bank {bank:2d} CPU 0x{cpu:04X}: LD (0x{addr:04X}), A  [before: {ctx_before}]")
        if len(found) > 30:
            print(f"    ... and {len(found)-30} more")

# ============================================================================
# (d) Search for JP/CALL to WRAM/HRAM addresses across all banks
# ============================================================================
print("\n" + "=" * 72)
print("SECTION D: JP/CALL to WRAM (C000-DFFF) or HRAM (FF80-FFFE) — all banks")
print("=" * 72)
for off in range(0, len(data) - 2):
    op = data[off]
    if op in (0xC3, 0xCD, 0xC2, 0xCA, 0xD2, 0xDA, 0xC4, 0xCC, 0xD4, 0xDC):
        if off + 2 < len(data):
            target = data[off + 1] | (data[off + 2] << 8)
            if (0xC000 <= target <= 0xDFFF) or (0xFF80 <= target <= 0xFFFE):
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                op_name = {0xC3: "JP", 0xCD: "CALL", 0xC2: "JP NZ", 0xCA: "JP Z",
                           0xD2: "JP NC", 0xDA: "JP C", 0xC4: "CALL NZ", 0xCC: "CALL Z",
                           0xD4: "CALL NC", 0xDC: "CALL C"}.get(op, "?")
                print(f"  File 0x{off:05X} bank {bank:2d} CPU 0x{cpu:04X}: {op_name} 0x{target:04X}")

# ============================================================================
# (e) Search for game selection table (maps menu index → bank number)
# ============================================================================
print("\n" + "=" * 72)
print("SECTION E: Search for game-to-bank mapping table")
print("=" * 72)

# Strategy 1: Look for a table of even ascending numbers (0,2,4,6,8,10,12,14...)
# or (1,3,5,7,9,11,13,15...) which would be bank numbers for 16 or 32 games
print("\n--- Searching for tables of even numbers in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 16)):
    # Check for a run of ascending even numbers
    vals = list(data[off:off+16])
    if all(v % 2 == 0 for v in vals) and all(v < 64 for v in vals):
        # Check it's not all zeros
        if len(set(vals)) >= 8:
            bank = off // 0x4000
            cpu = file_offset_to_cpu(off)
            print(f"  File 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}): {' '.join(f'{v:02X}' for v in vals)}")
            # Show more if it continues
            ext = list(data[off:off+40])
            print(f"    Extended: {' '.join(f'{v:02X}' for v in ext)}")

# Strategy 2: Look for tables with values 0,2,4,6... (exact sequence for first entries)
print("\n--- Searching for exact sequence 00 02 04 06 08 ---")
for off in range(0, len(data) - 5):
    if (data[off] == 0x00 and data[off+1] == 0x02 and data[off+2] == 0x04
            and data[off+3] == 0x06 and data[off+4] == 0x08):
        bank = off // 0x4000
        cpu = file_offset_to_cpu(off)
        ext = list(data[off:off+40])
        print(f"  File 0x{off:05X} (bank {bank}, CPU 0x{cpu:04X}): {' '.join(f'{v:02X}' for v in ext)}")

# Strategy 3: Look for consecutive pairs of identical bank numbers (game = 2 banks each)
# Pattern: each entry is a bank number, could be the base bank
print("\n--- Searching for tables where entries are small multiples of 2, in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 32)):
    vals = list(data[off:off+32])
    # All values should be even, <= 62, and we should see diversity
    if (all(v % 2 == 0 for v in vals) and
        all(v <= 62 for v in vals) and
        len(set(vals)) >= 10):
        bank = off // 0x4000
        cpu = file_offset_to_cpu(off)
        print(f"  File 0x{off:04X} (bank {bank}, CPU 0x{cpu:04X}):")
        print(f"    {' '.join(f'{v:02X}' for v in vals)}")

# Strategy 4: find references to WRAM addresses that store game index
# Look for LD A, (WRAM) instructions in banks 0-1 near launch code
print("\n--- LD A, (0xCxxx/0xDxxx) in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xFA:  # LD A, (imm16)
        addr = data[off + 1] | (data[off + 2] << 8)
        if 0xC000 <= addr <= 0xDFFF:
            bank = off // 0x4000
            cpu = file_offset_to_cpu(off)
            # Only show if near interesting code
            print(f"  File 0x{off:04X} bank {bank} CPU 0x{cpu:04X}: LD A, (0x{addr:04X})")

# Strategy 5: Look for table lookup patterns: LD HL, <table>; LD A, (game_index);
# add A to HL; LD A, (HL) - this fetches a bank number from a table
print("\n--- Table lookup: LD HL followed by ADD and LD A,(HL) in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 10)):
    if data[off] == 0x21:  # LD HL, imm16
        hl = data[off + 1] | (data[off + 2] << 8)
        # Check if within banks 0-1 ROM space or first 2 banks
        if hl < 0x8000:
            # Look ahead for pattern involving ADD to HL and reading from (HL)
            snippet = data[off:min(off+15, 0x8000)]
            # Look for LD A, (HL) = 0x7E after some ADD
            if 0x7E in snippet[3:] and (0x85 in snippet[3:] or 0x09 in snippet[3:] or 
                                         0x19 in snippet[3:] or 0x87 in snippet[3:]):
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                # Only show if HL points to ROM area
                if hl >= 0x100:  # skip vector area
                    print(f"\n  File 0x{off:04X} bank {bank} CPU 0x{cpu:04X}: LD HL, 0x{hl:04X}")
                    for line in disasm_at(data, off, cpu, 12):
                        print(line)

# ============================================================================
# Additional: RST vectors & entry point analysis
# ============================================================================
print("\n" + "=" * 72)
print("BONUS: RST vectors and entry point")
print("=" * 72)

# Entry point at 0x100
print("\n--- Entry point (0x0100) ---")
for line in disasm_at(data, 0x100, 0x100, 6):
    print(line)

# Check what's at the CALL targets in bank 0
# The user mentioned CALL 0x6387 and CALL 0x4603
for target_cpu, desc in [(0x6387, "CALL 0x6387 target (bank 1)"),
                          (0x4603, "CALL 0x4603 target (bank 1)")]:
    file_off = 0x4000 + (target_cpu - 0x4000) if target_cpu >= 0x4000 else target_cpu
    print(f"\n--- {desc} (file offset 0x{file_off:04X}) ---")
    for line in disasm_at(data, file_off, target_cpu, 30):
        print(line)

# ============================================================================
# Detailed: trace game launch — find what happens with the bank number
# ============================================================================
print("\n" + "=" * 72)
print("TRACE: Follow the game launch/switch code in detail")
print("=" * 72)

# Let's look near the WRAM stub targets we found
# Also examine code around any LD (0x2000), A in bank 1

# If there's a WRAM stub, the code that sets it up should be identifiable
# Look for patterns where data is being loaded byte-by-byte into WRAM
# Common: LD HL, <src>; LD DE, <C0xx>; LD B, count; .loop: LD A,(HL+); LD (DE),A; INC DE; DEC B; JR NZ loop
print("\n--- Inline WRAM stub setup patterns ---")
for off in range(0, min(0x8000, len(data) - 3)):
    # Look for sequential LDH or LD (C0xx), imm patterns
    # Or look for a compact stub being assembled
    if data[off] == 0x3E:  # LD A, imm8
        imm = data[off + 1]
        if off + 4 < 0x8000 and data[off + 2] == 0xEA:  # followed by LD (imm16), A
            addr = data[off + 3] | (data[off + 4] << 8)
            if 0xC000 <= addr <= 0xDFFF or 0xFF80 <= addr <= 0xFFFE:
                bank = off // 0x4000
                cpu = file_offset_to_cpu(off)
                # Check if this is part of writing a stub
                print(f"  File 0x{off:04X} bank {bank} CPU 0x{cpu:04X}: LD A, 0x{imm:02X}; LD (0x{addr:04X}), A")

# ============================================================================
# Let's directly look for the data that constructs a WRAM trampoline
# A typical trampoline for multicart bank switch would be:
#   LD A, <bank_num>     ; 3E xx
#   LD (0x2000), A       ; EA 00 20
#   JP 0x0100 (or 0x0150); C3 00 01 (or C3 50 01)
# That's 8 bytes. Look for 3E xx EA 00 20 C3 pattern anywhere.
# ============================================================================
print("\n--- Search for trampoline pattern: LD A, nn; LD (0x2000), A; JP anywhere ---")
for off in range(0, len(data) - 8):
    if (data[off] == 0x3E and 
        data[off + 2] == 0xEA and data[off + 3] == 0x00 and data[off + 4] == 0x20 and
        data[off + 5] == 0xC3):
        bank_val = data[off + 1]
        jp_target = data[off + 6] | (data[off + 7] << 8)
        bank = off // 0x4000
        cpu = file_offset_to_cpu(off)
        print(f"  File 0x{off:05X} bank {bank} CPU 0x{cpu:04X}: LD A, 0x{bank_val:02X}; LD (0x2000), A; JP 0x{jp_target:04X}")
        for line in disasm_at(data, off, cpu, 6):
            print(line)

# Also variant: the bank number might be in a register already
# Pattern: EA 00 20 C3 xx xx
print("\n--- Search for pattern: LD (0x2000), A; JP xxxx ---")
for off in range(0, len(data) - 6):
    if (data[off] == 0xEA and data[off + 1] == 0x00 and data[off + 2] == 0x20 and
        data[off + 3] == 0xC3):
        jp_target = data[off + 4] | (data[off + 5] << 8)
        bank = off // 0x4000
        cpu = file_offset_to_cpu(off)
        print(f"  File 0x{off:05X} bank {bank} CPU 0x{cpu:04X}: LD (0x2000), A; JP 0x{jp_target:04X}")
        # Show more context
        start = max(0, off - 15)
        for line in disasm_at(data, start, file_offset_to_cpu(start), 20):
            print(line)

# ============================================================================
# Let's also search for writes via RST or CALL to routines that do bank switch
# Check what's at the write to 0x2000  location more carefully
# ============================================================================
print("\n" + "=" * 72)
print("DEEP DIVE: All code paths involving 0x2000 writes")
print("=" * 72)

# Find all LD (0x2000-0x3FFF), A and LD (HL), A where HL=0x2000-0x3FFF
# across entire ROM, with extended context
for off in range(0, len(data) - 2):
    if data[off] == 0xEA:
        addr = data[off + 1] | (data[off + 2] << 8)
        if 0x2000 <= addr <= 0x3FFF:
            bank = off // 0x4000
            cpu = file_offset_to_cpu(off)
            print(f"\n=== LD (0x{addr:04X}), A at file 0x{off:05X} bank {bank} CPU 0x{cpu:04X} ===")
            # Disassemble generous context
            start = max(bank * 0x4000, off - 30)
            cpu_start = file_offset_to_cpu(start)
            for line in disasm_at(data, start, cpu_start, 45):
                print(line)

# ============================================================================
# Check for Wisdom Tree mapper (writes to ROM space to select bank)
# These write the bank to (0x0000-0x3FFF) by writing to the MBC
# Also check for writes via JP (HL) landing in ROM low bank
# ============================================================================
print("\n" + "=" * 72)
print("ANALYSIS: Unique LD (ROM_ADDR), A targets across entire ROM")
print("=" * 72)
addr_counts = {}
for off in range(0, len(data) - 2):
    if data[off] == 0xEA:
        addr = data[off + 1] | (data[off + 2] << 8)
        if 0x0000 <= addr <= 0x7FFF:
            addr_counts[addr] = addr_counts.get(addr, 0) + 1
for addr in sorted(addr_counts.keys()):
    print(f"  LD (0x{addr:04X}), A — {addr_counts[addr]} occurrence(s)")

print("\n\nDone.")
