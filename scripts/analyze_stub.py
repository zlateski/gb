#!/usr/bin/env python3
"""Disassemble the multicart launch stub to understand bank switching."""
import sys

data = open('games/32-in-1.gb', 'rb').read()

OPCODES = {
    0x00: ('NOP', 1), 0x01: ('LD BC, 0x{:04X}', 3), 0x03: ('INC BC', 1),
    0x05: ('DEC B', 1), 0x06: ('LD B, 0x{:02X}', 2), 0x07: ('RLCA', 1),
    0x0A: ('LD A, (BC)', 1), 0x0E: ('LD C, 0x{:02X}', 2),
    0x11: ('LD DE, 0x{:04X}', 3), 0x12: ('LD (DE), A', 1), 0x13: ('INC DE', 1),
    0x18: ('JR {:+d}', 2), 0x1A: ('LD A, (DE)', 1),
    0x20: ('JR NZ, {:+d}', 2), 0x21: ('LD HL, 0x{:04X}', 3),
    0x22: ('LD (HL+), A', 1), 0x23: ('INC HL', 1),
    0x26: ('LD H, 0x{:02X}', 2), 0x28: ('JR Z, {:+d}', 2),
    0x2A: ('LD A, (HL+)', 1), 0x2E: ('LD L, 0x{:02X}', 2),
    0x31: ('LD SP, 0x{:04X}', 3), 0x32: ('LD (HL-), A', 1),
    0x36: ('LD (HL), 0x{:02X}', 2), 0x3E: ('LD A, 0x{:02X}', 2),
    0xAF: ('XOR A', 1), 0x87: ('ADD A, A', 1),
    0xC3: ('JP 0x{:04X}', 3), 0xC9: ('RET', 1), 0xCD: ('CALL 0x{:04X}', 3),
    0xE0: ('LDH (0xFF{:02X}), A', 2), 0xE6: ('AND 0x{:02X}', 2),
    0xE9: ('JP HL', 1),
    0xEA: ('LD (0x{:04X}), A', 3),
    0xF0: ('LDH A, (0xFF{:02X})', 2), 0xF3: ('DI', 1), 0xFB: ('EI', 1),
    0xFA: ('LD A, (0x{:04X})', 3), 0xFE: ('CP 0x{:02X}', 2),
}
REG = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A']
for d in range(8):
    for s in range(8):
        op = 0x40 + d*8 + s
        if op != 0x76 and op not in OPCODES:
            OPCODES[op] = ('LD %s, %s' % (REG[d], REG[s]), 1)

def dis(rom, foff, cpu, n=30):
    off = foff
    for _ in range(n):
        if off >= len(rom):
            break
        op = rom[off]
        if op in OPCODES:
            fmt, l = OPCODES[op]
            raw = rom[off:off+l]
            hx = ' '.join('%02X' % b for b in raw)
            if l == 1:
                mn = fmt
            elif l == 2:
                imm = raw[1]
                if 'JR' in fmt:
                    s2 = imm if imm < 128 else imm - 256
                    t = cpu + 2 + s2
                    mn = fmt.format(s2) + '  ; -> 0x%04X' % t
                else:
                    mn = fmt.format(imm)
            else:
                mn = fmt.format(raw[1] | (raw[2] << 8))
            print('  %04X: %-14s %s' % (cpu, hx, mn))
            off += l
            cpu += l
        else:
            print('  %04X: %02X             DB 0x%02X' % (cpu, op, op))
            off += 1
            cpu += 1

print('=== Launch routine at 0x6640 (bank 1, CPU addresses) ===')
dis(data, 0x6640, 0x6640, 50)

print()
print('=== Stub raw bytes at file 0x6669 ===')
stub = data[0x6669:0x6669+0x80]
for i in range(0, len(stub), 16):
    row = stub[i:i+16]
    hx = ' '.join('%02X' % b for b in row)
    print('  %04X: %s' % (i, hx))

print()
print('=== Disassembly of stub as CPU 0xD003 ===')
dis(stub, 0, 0xD003, 50)

print()
print('=== What does the menu do at startup? Check bank 0 entry ===')
dis(data, 0x0100, 0x0100, 8)
print()
print('=== Check if boot writes to 0x6000 (mode select) ===')
# Search for LD (0x6000), A or similar in banks 0-1
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:
        addr = data[off+1] | (data[off+2] << 8)
        if 0x6000 <= addr <= 0x7FFF and addr in (0x6000, 0x6001):
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print('  File 0x%04X CPU 0x%04X: LD (0x%04X), A' % (off, cpu, addr))

# Also check for writes via E0 (LDH) - no, those are FF00+
# Check for writes to 0x4000-0x5FFF (BANK2)
print()
print('=== Writes to 0x4000-0x5FFF (BANK2) in banks 0-1 ===')
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:
        addr = data[off+1] | (data[off+2] << 8)
        if 0x4000 <= addr <= 0x5FFF:
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print('  File 0x%04X CPU 0x%04X: LD (0x%04X), A' % (off, cpu, addr))

print()
print('=== Writes to 0x2000-0x3FFF (BANK1) in banks 0-1 ===')
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:
        addr = data[off+1] | (data[off+2] << 8)
        if 0x2000 <= addr <= 0x3FFF:
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print('  File 0x%04X CPU 0x%04X: LD (0x%04X), A' % (off, cpu, addr))

print()
print('=== Writes to 0x0000-0x1FFF in banks 0-1 ===')
for off in range(0, min(0x8000, len(data) - 2)):
    if data[off] == 0xEA:
        addr = data[off+1] | (data[off+2] << 8)
        if 0x0000 <= addr <= 0x1FFF:
            cpu = off if off < 0x4000 else 0x4000 + (off % 0x4000)
            print('  File 0x%04X CPU 0x%04X: LD (0x%04X), A' % (off, cpu, addr))
