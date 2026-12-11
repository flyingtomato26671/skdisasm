"""Descompresores de los formatos de Sonic 3 & Knuckles: Kosinski y Kosinski Moduled (KosM).

Kosinski: LZ77 con un campo de descripcion de 16 bits (little-endian, se lee del bit 0 hacia arriba).
KosM: palabra big-endian con el tamano total descomprimido, seguida de modulos Kosinski de hasta 0x1000 bytes;
cada modulo comprimido esta alineado a 16 bytes.
"""


class _BitReader:
    def __init__(self, data, pos):
        self.data = data
        self.pos = pos
        self._load()

    def _load(self):
        self.field = self.data[self.pos] | (self.data[self.pos + 1] << 8)
        self.pos += 2
        self.left = 16

    def bit(self):
        b = self.field & 1
        self.field >>= 1
        self.left -= 1
        if self.left == 0:  # el original recarga en cuanto se agota el campo
            self._load()
        return b

    def byte(self):
        b = self.data[self.pos]
        self.pos += 1
        return b


def kosinski(data, pos=0):
    """Devuelve (bytes descomprimidos, posicion final en data)."""
    r = _BitReader(data, pos)
    out = bytearray()
    while True:
        if r.bit():                      # 1: byte literal
            out.append(r.byte())
            continue
        if r.bit():                      # 01: copia con distancia de 13 bits
            lo = r.byte()
            hi = r.byte()
            dist = ((hi & 0xF8) << 5 | lo) - 0x2000
            count = hi & 7
            if count:
                count += 2
            else:
                c = r.byte()
                if c == 0:               # fin de datos
                    break
                if c == 1:               # marcador vacio
                    continue
                count = c + 1
        else:                            # 00: copia corta, distancia de 8 bits
            count = ((r.bit() << 1) | r.bit()) + 2
            dist = r.byte() - 0x100
        for _ in range(count):
            out.append(out[dist])
    return bytes(out), r.pos


def kosinski_moduled(data):
    total = (data[0] << 8) | data[1]
    if total == 0xA000:                  # valor especial del juego
        total = 0x8000
    out = bytearray()
    pos = 2
    while len(out) < total:
        start = pos
        chunk, end = kosinski(data, pos)
        out += chunk
        pos = start + ((end - start + 15) & ~15)
    return bytes(out[:total])


def nemesis(data, pos=0):
    """Nemesis: tiles 8x8 de 4bpp comprimidos con codigos de Huffman. Devuelve (bytes, posicion final)."""
    hdr = (data[pos] << 8) | data[pos + 1]
    pos += 2
    xor_mode = bool(hdr & 0x8000)
    num_tiles = hdr & 0x7FFF
    table = {}
    pal = 0
    while True:
        b = data[pos]
        pos += 1
        if b == 0xFF:
            break
        if b & 0x80:
            pal = b & 0x0F
            continue
        run, length = (b >> 4) + 1, b & 0x0F
        code = data[pos]
        pos += 1
        table[(length, code)] = (pal, run)
    # flujo de bits, del bit mas significativo al menos
    nbits = (len(data) - pos) * 8
    bitpos = pos * 8

    def bits(n):
        nonlocal bitpos
        v = 0
        for _ in range(n):
            byte = data[bitpos >> 3]
            v = (v << 1) | ((byte >> (7 - (bitpos & 7))) & 1)
            bitpos += 1
        return v

    out = bytearray()
    row = 0
    nibbles = 0
    prev = 0
    total_rows = num_tiles * 8
    rows = 0

    def put(pixel):
        nonlocal row, nibbles, prev, rows
        row = (row << 4) | pixel
        nibbles += 1
        if nibbles == 8:
            val = row ^ prev if xor_mode else row
            prev = val
            out.extend(val.to_bytes(4, "big"))
            row, nibbles = 0, 0
            rows += 1

    while rows < total_rows:
        code, length = 0, 0
        while True:
            code = (code << 1) | bits(1)
            length += 1
            if length == 6 and code == 0x3F:
                run = bits(3) + 1
                pixel = bits(4)
                break
            if (length, code) in table:
                pixel, run = table[(length, code)]
                break
            if length > 8:
                raise ValueError("codigo Nemesis invalido en el bit %d" % bitpos)
        for _ in range(run):
            if rows < total_rows:
                put(pixel)
    return bytes(out), (bitpos + 7) // 8
