#!/usr/bin/env python3
"""tiny_roms.py <folder>: three games of our own, a few bytes each, so that emulators can be tried without anybody else's ROMs.
Each fills the screen with a pattern and changes a colour with every frame: nes/tiny.nes, gb/tiny.gb, sms/tiny.sms; and nes/Zipped.zip."""
import os, sys, zipfile
def put(system, name, data): os.makedirs(os.path.join(sys.argv[1], system), exist_ok=True); open(os.path.join(sys.argv[1], system, name), 'wb').write(bytes(data))
def at(size, *parts):
    b = bytearray(size)
    for off, data in parts: data = bytes.fromhex(data) if isinstance(data, str) else bytes(data); b[off:off + len(data)] = data
    return b

# NES, mapper 0. Two waits for the picture's end, palette, a name table of tiles 0-255, picture on; then colour 0 counts up
code = '''78 D8 A2 FF 9A A9 00 8D 00 20 8D 01 20 2C 02 20 10 FB 2C 02 20 10 FB
A9 3F 8D 06 20 A9 00 8D 06 20 A9 01 8D 07 20 A9 16 8D 07 20 A9 2A 8D 07 20 A9 30 8D 07 20
A9 20 8D 06 20 A9 00 8D 06 20 A0 04 A2 00 8A 8D 07 20 E8 D0 F9 88 D0 F6
A9 08 8D 01 20 2C 02 20 10 FB A9 3F 8D 06 20 A9 00 8D 06 20 E6 10 A5 10 4A 4A 29 0F 8D 07 20 A9 00 8D 06 20 8D 06 20 8D 05 20 8D 05 20'''
code = bytes.fromhex(code); wait = code.index(bytes.fromhex('A9088D0120')) + 5; code += bytes([0x4C, wait & 255, 0x80 + (wait >> 8)]); end = len(code); code += b'\x40'
prg = at(0x4000, (0, code), (0x3FFA, [end & 255, 0x80 + (end >> 8), 0, 0x80, end & 255, 0x80 + (end >> 8)]))
chr_ = bytes((0xF0 if (t + y // 4) & 1 else 0x0F) if y < 8 else (0xFF if t & 2 else 0) for t in range(512) for y in range(16))
nes = b'NES\x1a' + bytes([1, 1]) + bytes(10) + prg + chr_
put('nes', 'tiny.nes', nes)
with zipfile.ZipFile(os.path.join(sys.argv[1], 'nes', 'Zipped.zip'), 'w', zipfile.ZIP_DEFLATED) as z: z.writestr('readme.txt', 'tiny'); z.writestr('Zipped.nes', nes)

# Game Boy: screen off, tiles 0-1 striped, map of 0 and 1, screen on; then the palette turns once a second or so
gbc = '''F3 F0 44 FE 90 20 FA AF E0 40 21 00 80 06 10 3E F0 22 3E 0F 22 05 20 F7 06 10 3E FF 22 AF 22 05 20 F8
21 00 98 01 00 04 7D E6 01 22 0B 78 B1 20 F7 3E 91 E0 40 3E E4 E0 47 F0 44 FE 90 20 FA F0 44 FE 90 28 FA 0C 79 E6 1F 20 EE F0 47 07 07 E0 47 18 E6'''
gb = at(0x8000, (0x100, '00 C3 50 01'), (0x134, b'TINY'), (0x150, gbc)); x = 0
for i in range(0x134, 0x14D): x = (x - gb[i] - 1) & 255
gb[0x14D] = x; put('gb', 'tiny.gb', gb)

# Master System: mode 4, tile 1 solid in the map's odd columns, two colours; then the background's colour counts up
regs = [0x04, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB, 0x00, 0x00, 0x00, 0xFF]
sms = bytearray(bytes.fromhex('F3 ED 56 31 F0 DF'))
def ctrl(v): return bytes([0x3E, v & 255, 0xD3, 0xBF, 0x3E, v >> 8, 0xD3, 0xBF])
for i, v in enumerate(regs): sms += ctrl(v | (0x80 + i) << 8)
sms += ctrl(0x4000) + bytes.fromhex('01 00 40 AF D3 BE 0B 78 B1 20 F8')                         # clear 16 KB
sms += ctrl(0x4020) + bytes.fromhex('06 08 3E FF D3 BE AF D3 BE D3 BE D3 BE 10 F3')             # tile 1: colour 1
sms += ctrl(0x7800) + bytes.fromhex('01 80 03 79 E6 01 D3 BE AF D3 BE 0B 78 B1 20 F3')          # the map
sms += ctrl(0xC000) + bytes.fromhex('3E 10 D3 BE 3E 0F D3 BE') + ctrl(0x81C0)
loop = len(sms); sms += bytes.fromhex('DB BF E6 80 28 FA 14') + ctrl(0xC000) + bytes.fromhex('7A CB 3F CB 3F E6 3F D3 BE') + bytes([0xC3, loop & 255, loop >> 8])
put('sms', 'tiny.sms', at(0x8000, (0, sms), (0x7FF0, b'TMR SEGA'), (0x7FFF, [0x4C])))
