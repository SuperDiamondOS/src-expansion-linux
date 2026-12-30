"""Makes src/fonts.h from X.Org's misc-fixed fonts (public domain): pcf2h.py OUTPUT FONT.pcf.gz...
Only needed to change the choice of fonts; the header is part of the sources."""
import gzip, os, struct, sys

def table(data, kind):
    count = struct.unpack_from('<I', data, 4)[0]
    for i in range(count):
        t, fmt, size, at = struct.unpack_from('<4I', data, 8 + 16 * i)
        if t == kind: return fmt, at + 4
    raise ValueError('no table %d' % kind)

def read(path):
    data = gzip.open(path).read(); assert data[:4] == b'\1fcp'
    fmt, at = table(data, 4); e = '>' if fmt & 4 else '<'; metrics = []                       # metrics
    if fmt & 0x100:
        n = struct.unpack_from(e + 'H', data, at)[0]
        for i in range(n): metrics.append([b - 128 for b in data[at + 2 + 5 * i: at + 7 + 5 * i]])
    else:
        n = struct.unpack_from(e + 'I', data, at)[0]
        for i in range(n): metrics.append(list(struct.unpack_from(e + '5h', data, at + 4 + 12 * i)))
    fmt, at = table(data, 8); e = '>' if fmt & 4 else '<'; n = struct.unpack_from(e + 'I', data, at)[0]   # bitmaps
    offsets = struct.unpack_from(e + '%dI' % n, data, at + 4); bits = at + 4 + 4 * n + 16; pad = 1 << (fmt & 3); unit = 1 << (fmt >> 4 & 3)
    fmt2, at2 = table(data, 32); e2 = '>' if fmt2 & 4 else '<'                               # encodings
    lo2, hi2, lo1, hi1, default = struct.unpack_from(e2 + '5H', data, at2)
    fmt3, at3 = table(data, 2); e3 = '>' if fmt3 & 4 else '<'                                # accelerators
    ascent, descent = struct.unpack_from(e3 + '2i', data, at3 + 8)
    width = metrics[0][2]; height = ascent + descent; glyphs = []
    for code in range(256):
        rows = [0] * height; index = struct.unpack_from(e2 + 'H', data, at2 + 10 + 2 * (code - lo2))[0] if lo2 <= code <= hi2 else 0xffff
        if index != 0xffff:
            left, right, _, up, down = metrics[index]; stride = ((right - left + 7) // 8 + pad - 1) & ~(pad - 1)
            for y in range(up + down):
                row = bytearray(data[bits + offsets[index] + y * stride:][:stride])
                if (fmt >> 2 & 1) != (fmt >> 3 & 1) and unit > 1: row = b''.join(bytes(row[i:i + unit][::-1]) for i in range(0, stride, unit))
                for x in range(right - left):
                    bit = row[x >> 3] >> (7 - (x & 7) if fmt & 8 else x & 7) & 1
                    if bit and 0 <= ascent - up + y < height and 0 <= left + x < 16: rows[ascent - up + y] |= 0x8000 >> (left + x)
        glyphs.append(rows)
    return width, ascent, descent, glyphs

out = open(sys.argv[1], 'w', newline='\n')
out.write('/* Made by build/pcf2h.py from X.Org\'s misc-fixed fonts, which are in the public domain.\n   ISO 8859-1; the highest bit of a row is its leftmost pixel. */\n')
names = []
for path in sys.argv[2:]:
    w, up, down, glyphs = read(path); name = os.path.basename(path).split('-')[0]
    out.write('static const u16 font_%s[256 * %d] = {\n' % (name, up + down))
    for g in glyphs: out.write(','.join('%d' % r for r in g) + ',\n')
    out.write('};\n'); names.append((name, w, up, down))
out.write('static const struct XFace { const char* alias; int w, up, down; const u16* rows; } faces[] = {\n')
for n in names: out.write('    {"%s", %d, %d, %d, font_%s},\n' % (n[0], n[1], n[2], n[3], n[0]))
out.write('};\n')
