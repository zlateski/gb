#!/usr/bin/env python3
"""Analyze a bootleg multi-cart ROM to find the bank-switching mechanism."""
import sys

data = open(sys.argv[1] if len(sys.argv) > 1 else 'games/32-in-1.gb', 'rb').read()

print(f"ROM size: {len(data)} bytes ({len(data)//1024} KB, {len(data)//0x4000} banks)")
print(f"Cartridge type: 0x{data[0x147]:02X}")
print(f"ROM size code:  0x{data[0x148]:02X}")
print()

# Search for LD (0x2000), A  -- opcode EA 00 20
print("=== Writes to 0x2000 (MBC bank select) in bank 0 ===")
for i in range(0, min(0x4000, len(data) - 2)):
    if data[i] == 0xEA and data[i+1] == 0x00 and data[i+2] == 0x20:
        ctx = data[max(0,i-4):i+3].hex(' ')
        print(f"  0x{i:04X}: ... {ctx}")

# Search for LD (HL), A where HL might be 0x2100 (MBC bank reg)
# Pattern: 21 00 21 ... 77 or 22
print()
print("=== Writes via (HL) to 0x2100 area in bank 0 ===")
for i in range(0, min(0x4000, len(data) - 5)):
    if data[i] == 0x21:
        hl = data[i+1] | (data[i+2] << 8)
        if 0x2000 <= hl <= 0x3FFF:
            # Look ahead for LD (HL), A (0x77) or LD (HL+), A (0x22)
            for j in range(i+3, min(i+10, 0x4000)):
                if data[j] in (0x77, 0x22):
                    print(f"  0x{i:04X}: LD HL, 0x{hl:04X} ... LD (HL), A at 0x{j:04X}")
                    break

# Look for the specific Wisdom Tree / Sachen / multicart registers
# Many bootleg carts write to 0x0000-0x1FFF or special addresses
print()
print("=== Writes to 0x0000-0x1FFF in bank 0 (multicart switch?) ===")
for i in range(0, min(0x4000, len(data) - 2)):
    if data[i] == 0xEA:
        addr = data[i+1] | (data[i+2] << 8)
        if 0x0000 <= addr <= 0x1FFF and addr != 0x0000:
            print(f"  0x{i:04X}: LD (0x{addr:04X}), A")

# Look for writes to 0x6000-0x7FFF (MBC1 mode select or multicart base)
print()
print("=== Writes to 0x6000-0x7FFF in bank 0 ===")
for i in range(0, min(0x4000, len(data) - 2)):
    if data[i] == 0xEA:
        addr = data[i+1] | (data[i+2] << 8)
        if 0x6000 <= addr <= 0x7FFF:
            ctx_before = data[max(0,i-6):i].hex(' ')
            print(f"  0x{i:04X}: LD (0x{addr:04X}), A  (preceded by: {ctx_before})")

# Look for writes to 0x4000-0x5FFF (MBC1 RAM bank / upper bits)
print()
print("=== Writes to 0x4000-0x5FFF in bank 0 ===")
for i in range(0, min(0x4000, len(data) - 2)):
    if data[i] == 0xEA:
        addr = data[i+1] | (data[i+2] << 8)
        if 0x4000 <= addr <= 0x5FFF:
            ctx_before = data[max(0,i-6):i].hex(' ')
            print(f"  0x{i:04X}: LD (0x{addr:04X}), A  (preceded by: {ctx_before})")

# Check the game launch subroutine more carefully
# At 0x56C we see entry to "state 1" and addresses like 056C, 0578, 0582, 0613
print()
print("=== Jump table at 0x054C ===")
for i in range(0x54c, 0x570, 2):
    if i+1 < len(data):
        addr = data[i] | (data[i+1] << 8)
        print(f"  Entry {(i-0x54c)//2}: 0x{addr:04X}")

# Dump the game launch routine at 0x056C
print()
print("=== Code at 0x056C (game launch?) ===")
for i in range(0x56c, 0x5a0, 16):
    print(f"  {i:04X}: {data[i:i+16].hex(' ')}")

# Check for the Bung/Makon multicart pattern:
# These carts have a latch at 0x2000 that selects both the
# base bank AND maps bank 0 to that base
print()
print("=== Looking for game table with bank numbers ===")
# The table at 0xCA45 etc referenced by FA 45 CA
for addr_name, base in [("0x1B00", 0x1B00), ("0x1C00", 0x1C00), ("0x1BE1", 0x1BE1)]:
    if base + 32 <= len(data):
        vals = [data[base + i] for i in range(32)]
        if any(v > 0 for v in vals):
            print(f"  Data at {addr_name}: {' '.join(f'{v:02X}' for v in vals)}")
