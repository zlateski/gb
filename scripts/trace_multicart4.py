#!/usr/bin/env python3
"""Final analysis: game table, mapper mechanism, and bank-switch details."""
import sys

ROM_PATH = sys.argv[1] if len(sys.argv) > 1 else 'games/32-in-1.gb'
data = open(ROM_PATH, 'rb').read()

print("=" * 70)
print("1. Game table at CPU 0x7EE9 (file offset 0x7EE9)")
print("=" * 70)
print("   This table is indexed by the game selection from WRAM 0xD000")
print()
# The table starts at file 0x7EE9 and has one byte per game
for i in range(32):
    val = data[0x7EE9 + i]
    # The value is written to 0x1000 (MBC RAM enable area)
    # Then 0x10 is written to 0x2000
    print(f"  Game {i:2d}: table value = 0x{val:02X} ({val:3d})")
    
# Show extended area to see full table
print(f"\n  Raw hex at 0x7EE9: {data[0x7EE9:0x7EE9+40].hex(' ')}")
print(f"  Raw hex at 0x7F10: {data[0x7F10:0x7F10+40].hex(' ')}")

print("\n" + "=" * 70)
print("2. Complete game launch routine (file 0x6640-0x66B0, CPU 0x6640)")
print("   Correct CPU addresses (bank 1 = 0x4000-0x7FFF)")
print("=" * 70)

# Corrected disassembly with proper CPU addresses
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
            lines.append(f"  {cpu:04X}: {op:02X} {cb:02X}        {mn}")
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
            lines.append(f"  {cpu:04X}: {hx:12s}  {mn}")
            off += l; cpu += l
        else:
            lines.append(f"  {cpu:04X}: {op:02X}            DB 0x{op:02X}")
            off += 1; cpu += 1
    return lines

# Disassemble the launch code with correct addresses
# File 0x6640 = bank 1, CPU 0x6640
print()
for line in disasm(data, 0x6640, 0x6640, 60):
    print(line)

print("\n" + "=" * 70)
print("3. How the code gets to the launch routine")
print("   Trace backwards from the launch code")
print("=" * 70)

# At file 0x6640, look for what calls/jumps here
# Search for calls/jumps to 0x6640-0x66B0 range in banks 0-1
targets = set()
for off in range(0, min(0x8000, len(data) - 2)):
    op = data[off]
    if op in (0xC3, 0xCD, 0xC2, 0xCA, 0xD2, 0xDA, 0xC4, 0xCC, 0xD4, 0xDC):
        t = data[off+1] | (data[off+2] << 8)
        if 0x6640 <= t <= 0x66B0:
            bank = off // 0x4000
            cpu = off if bank == 0 else 0x4000 + (off % 0x4000)
            name = {0xC3: "JP", 0xCD: "CALL"}.get(op, f"op {op:02X}")
            print(f"  File 0x{off:04X} CPU 0x{cpu:04X}: {name} 0x{t:04X}")
            targets.add(t)

# Also search for JP 0xD003 which appears in the code
print("\n--- References to JP 0xD003 (WRAM jump target) ---")
for off in range(0, min(0x8000, len(data) - 2)):
    op = data[off]
    if op == 0xC3 and data[off+1] == 0x03 and data[off+2] == 0xD0:
        cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
        print(f"  File 0x{off:04X} CPU 0x{cpu:04X}: JP 0xD003")

# What code writes to WRAM 0xD000 (the game selection index)?
print("\n--- Writes to 0xD000 (game selection) ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA and data[off+1] == 0x00 and data[off+2] == 0xD0:
        cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
        s = max(0, off - 15)
        cpu_s = s if s < 0x4000 else 0x4000 + (s % 0x4000)
        print(f"\n  File 0x{off:04X} CPU 0x{cpu:04X}: LD (0xD000), A")
        for line in disasm(data, s, cpu_s, 20):
            print(line)

# What reads 0xD000?
print("\n--- Reads from 0xD000 ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xFA and data[off+1] == 0x00 and data[off+2] == 0xD0:
        cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
        print(f"  File 0x{off:04X} CPU 0x{cpu:04X}: LD A, (0xD000)")

print("\n" + "=" * 70)
print("4. Analyze LD (0x1000), A — what does 0x1000 do?")
print("=" * 70)
# How many other places write to 0x1000?
for off in range(0, len(data) - 2):
    if data[off] == 0xEA and data[off+1] == 0x00 and data[off+2] == 0x10:
        bank = off // 0x4000
        cpu = off if bank == 0 else 0x4000 + (off % 0x4000)
        s = max(bank * 0x4000, off - 10)
        cpu_s = s if bank == 0 else 0x4000 + (s % 0x4000)
        print(f"\n  File 0x{off:05X} bank {bank} CPU 0x{cpu:04X}: LD (0x1000), A")
        for line in disasm(data, s, cpu_s, 12):
            print(line)

print("\n" + "=" * 70)
print("5. Code that copies data to 0xD000+ area (game launch stub?)")
print("=" * 70)
# Search for writes to D003 explicitly
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA and data[off+1] == 0x03 and data[off+2] == 0xD0:
        cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
        s = max(0, off - 20)
        cpu_s = s if s < 0x4000 else 0x4000 + (s % 0x4000)
        print(f"\n  File 0x{off:04X} CPU 0x{cpu:04X}: LD (0xD003), A")
        for line in disasm(data, s, cpu_s, 35):
            print(line)

# Also search for LD HL, 0xD000 or LD DE, 0xD000 (copy to WRAM)
print("\n--- LD HL/DE, 0xD000-0xD010 in banks 0-1 ---")
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] in (0x21, 0x11):
        val = data[off+1] | (data[off+2] << 8)
        if 0xD000 <= val <= 0xD010:
            reg = "HL" if data[off] == 0x21 else "DE"
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print(f"  File 0x{off:04X} CPU 0x{cpu:04X}: LD {reg}, 0x{val:04X}")

print("\n" + "=" * 70)
print("6. Cross-reference: code that copies the launch stub to WRAM")
print("   (the code at 0x6666 = JP 0xD003, so D003+ is the stub)")
print("=" * 70)
# Search for code that copies data into the 0xD000+ range
# Look for LD [D-reg], 0xD0xx and copy loops
for off in range(0, min(0x8000, len(data) - 5)):
    if data[off] == 0x11:  # LD DE, imm16
        val = data[off+1] | (data[off+2] << 8)
        if 0xD000 <= val <= 0xD0FF:
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print(f"\n  File 0x{off:04X} CPU 0x{cpu:04X}: LD DE, 0x{val:04X}")
            s = max(0, off - 5)
            cpu_s = s if s < 0x4000 else 0x4000 + (s % 0x4000)
            for line in disasm(data, s, cpu_s, 25):
                print(line)

print("\n" + "=" * 70) 
print("7. Verify game headers at each 32KB boundary")
print("=" * 70)
game_names = [
    "Alley Way / Menu", "Penguin Land", "Tetris", "Volley Fire",
    "Tennis", "Game 5", "Game 6", "Game 7",
    "Game 8", "Game 9", "Game 10", "Game 11",
    "Game 12", "Game 13", "Game 14", "Game 15"
]
for game_idx in range(len(data) // 0x8000):
    base = game_idx * 0x8000
    bank0 = base
    bank1 = base + 0x4000
    # Read title from header (0x134-0x143)
    title_off = base + 0x134
    title_bytes = data[title_off:title_off+16]
    title = ''.join(chr(b) if 0x20 <= b < 0x7F else '.' for b in title_bytes)
    cart_type = data[base + 0x147]
    rom_size = data[base + 0x148]
    # Entry point
    entry_bytes = data[base + 0x100:base + 0x104]
    entry_hex = entry_bytes.hex(' ')
    print(f"  Game {game_idx:2d} (file 0x{base:05X}): \"{title}\"  type=0x{cart_type:02X}  ROM=0x{rom_size:02X}  entry=[{entry_hex}]")

# Now show the game table values alongside the actual bank locations
print("\n" + "=" * 70)
print("8. Game table mapping (table at 0x7EE9)")
print("=" * 70)
print("  Index  Table_Val  Bank_Pair   File_Offset   Game_Title")
for i in range(32):
    if 0x7EE9 + i < len(data):
        val = data[0x7EE9 + i]
        # Each game is at file offset val * 0x4000 (if val is a bank number)
        # Or maybe val * 0x8000 (if val is a game number, each game = 2 banks)
        
        # Try interpreting as bank number (×16KB)
        file_off_bank = val * 0x4000
        # Try interpreting as game number (×32KB)  
        file_off_game = val * 0x8000
        
        title_bank = ""
        title_game = ""
        if file_off_bank + 0x143 < len(data):
            tb = data[file_off_bank + 0x134:file_off_bank + 0x144]
            title_bank = ''.join(chr(b) if 0x20 <= b < 0x7F else '' for b in tb).strip()
        if file_off_game + 0x143 < len(data):
            tg = data[file_off_game + 0x134:file_off_game + 0x144]
            title_game = ''.join(chr(b) if 0x20 <= b < 0x7F else '' for b in tg).strip()
        
        print(f"  {i:3d}    0x{val:02X} ({val:3d})  as bank→0x{file_off_bank:05X} \"{title_bank}\"  |  as game→0x{file_off_game:05X} \"{title_game}\"")

# Also: check what value L has after getting bank number, and the AND 0x3F test
print("\n" + "=" * 70)
print("9. Entry point selection logic")
print("=" * 70)
print("  After loading the table value, the code does:")
print("    LD L, A          ; L = table value")
print("    LD (0x1000), A   ; Write table value to mapper register")
print("    LD A, 0x10")
print("    LD (0x2000), A   ; Write 0x10 to MBC bank select")
print("    ...(restore IO)...")
print("    LD A, L          ; Recover table value")
print("    AND 0x3F         ; Mask lower 6 bits")
print("    JR NZ, +3        ; If non-zero, JP 0x0100 (normal entry)")
print("    JP 0x0150        ; If zero (value was 0x00 or 0x40/0x80/0xC0)")
print("    JP 0x0100        ; Normal game entry")
print()
print("  Game 0 entry behavior:")
val = data[0x7EE9]
print(f"    Table[0] = 0x{val:02X}, AND 0x3F = 0x{val & 0x3F:02X} → {'JP 0x0150' if (val & 0x3F) == 0 else 'JP 0x0100'}")

print("\nDone.")
