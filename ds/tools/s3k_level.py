#!/usr/bin/env python3
"""Convierte un nivel de Sonic 3 & Knuckles (datos del disasm) al formato que lee el port de DS.

Uso:
    python3 s3k_level.py --disasm .. --out ../nitrofs/levels --png aiz1.png

Lee los archivos que produce el split del disasm a partir de la ROM del usuario; nunca hay datos del juego en el repo.

Formato de salida (todo little-endian), por nivel <id>:
    <id>.pal   64 colores BGR555 (u16): linea 0 = Sonic/Tails, lineas 1..3 = nivel
    <id>.til   tiles 8x8 de 4bpp en orden DS (nibble bajo = pixel izquierdo), 32 bytes cada uno
    <id>.blk   bloques 16x16: 4 entradas de mapa DS (u16) por bloque, en orden TL TR BL BR.
               bits 0-9 tile, 10 flip H, 11 flip V, 12-13 paleta, bit 15 = prioridad (Mega Drive);
               el bit 15 se quita antes de escribir al mapa de la DS
    <id>.chk   chunks 128x128: 64 u16 por chunk (bits 0-9 bloque, 10 flip H, 11 flip V, 12-15 solidez)
    <id>.sta   u16 x, y: posicion inicial de Sonic; u16 camara xmin, xmax, ymin, ymax (LevelSizes, en pixeles de MD)
    <id>.col   768 bytes: indice de colision primario por bloque, luego 768 del secundario
Ademas, en <out>/../common (tablas generales del motor):
    sine.bin     320 s16 (GetSineCosine)      atan.bin    ArcTanTable
    angles.bin   256 bytes (AngleArray)       height.bin  HeightMaps   heightrot.bin  HeightMapsRot
    <id>.lay   u16 fg_ancho, fg_alto, bg_ancho, bg_alto (en chunks), luego fg_ancho*fg_alto bytes y bg_ancho*bg_alto bytes
"""
import argparse
import os
import struct

from compression import kosinski, kosinski_moduled

# Como cada nivel carga su arte: (archivo, tile destino) para 8x8; (archivo, byte destino en Block_table) para 16x16.
# Valores tomados de sonic3k.asm (levartptrs y el cambio de arte en loc_1C4D0 / loc_5AC12).
LEVELS = {
    # AIZ1 parte principal: Primary + Main Level (el juego cambia a este arte al pasar X=$1400)
    "aiz1": dict(
        tiles=[("Levels/AIZ/Tiles/Act 1 Primary.kosm", 0x000), ("Levels/AIZ/Tiles/Act 1 Main Level.kosm", 0x0BE),
               # llamas que cubren el nivel cuando se incendia (AIZ1_8x8_Flames_KosM, cargadas en $500)
               ("Levels/AIZ/Tiles/Act 1 Fire Overlay.kosm", 0x500)],
        blocks=[("Levels/AIZ/Blocks/Act 1 Primary.kos", 0x000), ("Levels/AIZ/Blocks/Act 1 Main Level.kos", 0x268)],
        chunks="Levels/AIZ/Chunks/Act 1.kos",
        layout="Levels/AIZ/Layout/1.bin",
        collision="Levels/AIZ/Collision/1.bin",
        start="Levels/AIZ/Start Location/Sonic/1.bin",
        anim="AniPLC_AIZ1",
        rings="Levels/AIZ/Ring Pos/1.bin",
        objects="Levels/AIZ/Object Pos/1.bin",
        # LevelSizes: xstart, xend, ystart, yend de la camara (resoluciones de Mega Drive)
        camera=(0x1308, 0x6000, 0, 0x390),
        palettes=[("General/Sprites/Sonic/Palettes/SonicAndTails.bin", 0x20), ("Levels/AIZ/Palettes/Main.bin", 0x60)],
        # agua: paleta submarina (4 lineas) y altura (StartingWaterHeights, AIZ1 no la cambia)
        water=("Levels/AIZ/Palettes/Water.bin", 0x504),
    ),
    # AIZ1 intro (playa en llamas): Primary + Secondary
    "aiz1intro": dict(
        tiles=[("Levels/AIZ/Tiles/Act 1 Primary.kosm", 0x000), ("Levels/AIZ/Tiles/Act 1 Secondary.kosm", 0x0BE)],
        blocks=[("Levels/AIZ/Blocks/Act 1 Primary.kos", 0x000), ("Levels/AIZ/Blocks/Act 1 Secondary.kos", 0x268)],
        chunks="Levels/AIZ/Chunks/Act 1.kos",
        layout="Levels/AIZ/Layout/1.bin",
        collision="Levels/AIZ/Collision/1.bin",
        start="Levels/AIZ/Start Location/Sonic/Intro.bin",
        rings="Levels/AIZ/Ring Pos/1.bin",
        objects="Levels/AIZ/Object Pos/1.bin",
        camera=(0, 0x6000, 0, 0x390),
        palettes=[("General/Sprites/Sonic/Palettes/SonicAndTails.bin", 0x20), ("Levels/AIZ/Palettes/Intro.bin", 0x60)],
    ),
}


def read(disasm, rel):
    with open(os.path.join(disasm, rel), "rb") as f:
        return f.read()


def load_level(disasm, spec):
    tiles = bytearray()
    for rel, dest in spec["tiles"]:
        data = kosinski_moduled(read(disasm, rel))
        dest *= 32
        if len(tiles) < dest + len(data):
            tiles += bytes(dest + len(data) - len(tiles))
        tiles[dest:dest + len(data)] = data
    blocks = bytearray()
    for rel, dest in spec["blocks"]:
        data, _ = kosinski(read(disasm, rel))
        if len(blocks) < dest + len(data):
            blocks += bytes(dest + len(data) - len(blocks))
        blocks[dest:dest + len(data)] = data
    chunks, _ = kosinski(read(disasm, spec["chunks"]))
    # (archivo, bytes que copia el juego), igual que palptr en "Levels/Misc/Palette pointers.asm"
    pal = b"".join(read(disasm, p)[:n] for p, n in spec["palettes"])[:128]

    lay = read(disasm, spec["layout"])
    fgw, bgw, fgh, bgh = struct.unpack_from(">4H", lay, 0)

    def rows(first, w, h):
        out = []
        for r in range(h):
            ptr = struct.unpack_from(">H", lay, 8 + (r * 2 + first) * 2)[0] - 0x8000
            out.append(bytes(lay[ptr:ptr + w]))
        return out

    start = struct.unpack_from(">2H", read(disasm, spec["start"]), 0)
    # Colision de S3 (AIZ esta en los datos de S3): no intercalada, un byte util en cada palabra
    # (SolidIndexes usa Solid_AIZ1+1). Primaria en +0, secundaria en +$600; un indice por bloque de 16x16.
    col = read(disasm, spec["collision"])
    primary, secondary = col[1:0x600:2], col[0x601:0xC00:2]
    # anillos: pares x, y ordenados por x (el primero, 0,0, es un centinela); objetos: x, y, id, subtipo hasta $FFFF
    rd = read(disasm, spec["rings"])
    rings = [struct.unpack_from(">2H", rd, i) for i in range(4, len(rd) - 3, 4) if struct.unpack_from(">H", rd, i)[0] != 0xFFFF]
    od = read(disasm, spec["objects"])
    objects = []
    for i in range(0, len(od) - 5, 6):
        x, y, oid, sub = struct.unpack_from(">HHBB", od, i)
        if x == 0xFFFF:
            break
        objects.append((x, y, oid, sub))
    # El fondo del original no se repite por si solo: cada fila del layout solo trae su parte unica (el cielo son 4
    # chunks, la selva 30) y el resto es relleno. Se repite cada fila con su propio periodo hasta un ancho comun.
    BG_WIDE = 120  # multiplo de 4 y de 30
    bgrows = []
    for r in rows(1, bgw, bgh):
        last = max([i for i in range(min(32, len(r))) if r[i]] + [-1])
        p = last + 1
        bgrows.append(bytes(r[i % p] for i in range(BG_WIDE)) if p else bytes(BG_WIDE))
    bgw = BG_WIDE
    return dict(rings=rings, objects=objects, water=((read(disasm, spec["water"][0]), spec["water"][1]) if spec.get("water") else None), start=start, camera=spec["camera"], primary=primary, secondary=secondary, tiles=bytes(tiles), blocks=bytes(blocks), chunks=chunks, pal=pal,
                fg=rows(0, fgw, fgh), bg=bgrows, fgw=fgw, fgh=fgh, bgw=bgw, bgh=bgh)


def md_color_to_rgb(c):
    # Mega Drive: ----BBB-GGG-RRR-  -> 0..255
    r, g, b = (c >> 1) & 7, (c >> 5) & 7, (c >> 9) & 7
    return (r * 255 // 7, g * 255 // 7, b * 255 // 7)


def md_color_to_ds(c):
    r, g, b = (c >> 1) & 7, (c >> 5) & 7, (c >> 9) & 7
    s = lambda v: (v * 31 + 3) // 7
    return s(r) | (s(g) << 5) | (s(b) << 10)


def md_pattern_to_ds(p):
    tile = p & 0x7FF
    if tile > 0x3FF:
        raise ValueError("tile %03X fuera del rango de la DS (1024 tiles por fondo)" % tile)
    hflip, vflip, pal, prio = (p >> 11) & 1, (p >> 12) & 1, (p >> 13) & 3, (p >> 15) & 1
    return tile | (hflip << 10) | (vflip << 11) | (pal << 12) | (prio << 15)


def remap_tiles(lv):
    """Un fondo de la DS solo direcciona 1024 tiles ($000-$3FF) y la Mega Drive hasta 2048.
    Los tiles < $400 se quedan en su lugar (asi la animacion de tiles escribe en el mismo indice que el original);
    los que usan los bloques y estan en $400 o mas se mueven a huecos libres, empezando desde $3FF hacia abajo.
    Devuelve (tiles DS de 1024 entradas, bloques remapeados, tabla {tile MD: tile DS})."""
    tiles = lv["tiles"]
    loaded = len(tiles) // 32
    blk = list(struct.unpack(">%dH" % (len(lv["blocks"]) // 2), lv["blocks"]))
    used = set(p & 0x7FF for p in blk)
    occupied = set(t for t in range(min(loaded, 0x400)) if any(tiles[t * 32:t * 32 + 32])) | {t for t in used if t < 0x400}
    free = [t for t in range(0x3FF, 0, -1) if t not in occupied]
    remap = {}
    for t in sorted(u for u in used if u >= 0x400):
        if not free:
            raise ValueError("no caben los tiles del nivel en 1024 tiles")
        remap[t] = free.pop(0)
    out = bytearray(tiles[:0x400 * 32].ljust(0x400 * 32, b"\0"))
    for md, ds in remap.items():
        out[ds * 32:ds * 32 + 32] = tiles[md * 32:md * 32 + 32].ljust(32, b"\0")
    blk = [(p & ~0x7FF) | remap.get(p & 0x7FF, p & 0x7FF) for p in blk]
    return bytes(out), blk, remap


def export_anim(disasm, out_dir, name, label):
    """AniPLC_<zona>: tiles animados. .ani: <H n; por script <HBBB dest, entradas, tiles por cuadro, pad;
    entradas <HB (tile del arte, duracion); <I tamano del arte + el arte (orden DS)."""
    import re
    src = open(os.path.join(disasm, "s3.asm"), encoding="latin-1").read().splitlines()
    i = next(k for k, l in enumerate(src) if l.startswith(label + ":"))
    scripts = []
    k = i + 1
    while not src[k].strip().startswith("zoneanimend"):
        m = re.match(r"\s*zoneanimdecl\s+(-?\d+),\s*(\w+),\s*(\$?[0-9A-Fa-f]+),\s*(\$?[0-9A-Fa-f]+),\s*(\$?[0-9A-Fa-f]+)", src[k])
        if m:
            num = lambda t: int(t[1:], 16) if t.startswith("$") else int(t)
            dur, art, dest, n, nt = int(m.group(1)), m.group(2), num(m.group(3)), num(m.group(4)), num(m.group(5))
            entries = []
            k += 1
            while not src[k].strip().startswith("even"):
                bs = [num(x.strip()) for x in src[k].split("dc.b")[1].split(";")[0].split(",")]
                if dur >= 0:
                    entries += [(b, dur) for b in bs]
                else:
                    entries += [(bs[j], bs[j + 1]) for j in range(0, len(bs), 2)]
                k += 1
            assert len(entries) == n, (art, len(entries), n)
            scripts.append((art, dest, nt, entries))
        k += 1
    out = struct.pack("<H", len(scripts))
    for art, dest, nt, entries in scripts:
        j = next(q for q, l in enumerate(src) if l.startswith(art + ":"))
        path = re.search(r'"([^"]+)"', src[j + 1]).group(1)
        data = read(disasm, path)
        data = bytes(((b & 0x0F) << 4) | (b >> 4) for b in data)
        out += struct.pack("<HBBB", dest, len(entries), nt, 0)
        out += b"".join(struct.pack("<HB", e[0], e[1]) for e in entries)
        out += bytes(-len(out) % 4)  # el arte debe quedar alineado para el DMA
        out += struct.pack("<I", len(data)) + data
    open(os.path.join(out_dir, name + ".ani"), "wb").write(out)


def export_ds(lv, out_dir, name):
    os.makedirs(out_dir, exist_ok=True)
    w = lambda ext, data: open(os.path.join(out_dir, name + ext), "wb").write(data)
    pal = struct.unpack(">%dH" % (len(lv["pal"]) // 2), lv["pal"])
    w(".pal", struct.pack("<%dH" % len(pal), *(md_color_to_ds(c) for c in pal)))
    if lv.get("water"):
        wpal, wlevel = lv["water"]
        wc = struct.unpack(">64H", wpal[:128].ljust(128, b"\0"))
        w(".wat", struct.pack("<H", wlevel) + struct.pack("<64H", *(md_color_to_ds(c) for c in wc)))
    # los nibbles de cada byte van al reves en la DS
    tiles, blk, remap = remap_tiles(lv)
    last = max(t for t in range(0x400) if any(tiles[t * 32:t * 32 + 32])) + 1
    w(".til", bytes(((b & 0x0F) << 4) | (b >> 4) for b in tiles[:last * 32]))
    w(".blk", struct.pack("<%dH" % len(blk), *(md_pattern_to_ds(p) for p in blk)))
    chk = struct.unpack(">%dH" % (len(lv["chunks"]) // 2), lv["chunks"])
    w(".chk", struct.pack("<%dH" % len(chk), *chk))
    w(".sta", struct.pack("<6H", *lv["start"], *lv["camera"]))
    w(".rng", struct.pack("<H", len(lv["rings"])) + b"".join(struct.pack("<2H", *r) for r in lv["rings"]))
    w(".obj", struct.pack("<H", len(lv["objects"])) + b"".join(struct.pack("<2H2B", *o) for o in lv["objects"]))
    w(".col", lv["primary"] + lv["secondary"])
    w(".lay", struct.pack("<4H", lv["fgw"], lv["fgh"], lv["bgw"], lv["bgh"]) + b"".join(lv["fg"]) + b"".join(lv["bg"]))
    print("%s: %d tiles en DS (%d movidos desde $400+), %d bloques, %d chunks, FG %dx%d, BG %dx%d chunks" % (
        name, last, len(remap), len(lv["blocks"]) // 8, len(lv["chunks"]) // 128,
        lv["fgw"], lv["fgh"], lv["bgw"], lv["bgh"]))


def export_common(disasm, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    sine = read(disasm, "Levels/Misc/sine.bin")
    sine = struct.pack("<%dh" % (len(sine) // 2), *struct.unpack(">%dh" % (len(sine) // 2), sine))
    files = {"sine.bin": sine, "atan.bin": read(disasm, "Levels/Misc/arctan.bin"),
             "angles.bin": read(disasm, "Levels/Misc/angles.bin"), "height.bin": read(disasm, "Levels/Misc/Height Maps.bin"),
             "heightrot.bin": read(disasm, "Levels/Misc/Height Maps Rotated.bin")}
    for name, data in files.items():
        open(os.path.join(out_dir, name), "wb").write(data)


def render_png(lv, path, which="fg", scale_down=1):
    """Dibuja la capa completa a un PNG para verificar la conversion contra el juego."""
    from PIL import Image
    rows = lv[which]
    w, h = len(rows[0]) * 128, len(rows) * 128
    pal = [md_color_to_rgb(c) for c in struct.unpack(">64H", lv["pal"].ljust(128, b"\0"))]
    img = Image.new("RGB", (w, h), pal[0])
    px = img.load()
    tiles, blocks, chunks = lv["tiles"], lv["blocks"], lv["chunks"]

    def draw_tile(p, x0, y0, flip_h, flip_v):
        t = p & 0x7FF
        hf = ((p >> 11) & 1) ^ flip_h
        vf = ((p >> 12) & 1) ^ flip_v
        pl = ((p >> 13) & 3) * 16
        base = t * 32
        if base + 32 > len(tiles):
            return
        for y in range(8):
            for x in range(8):
                b = tiles[base + y * 4 + x // 2]
                c = (b >> 4) if x % 2 == 0 else (b & 15)
                if c:
                    px[x0 + (7 - x if hf else x), y0 + (7 - y if vf else y)] = pal[pl + c]

    for cy, row in enumerate(rows):
        for cx, chunk_id in enumerate(row):
            if chunk_id == 0:
                continue
            for by in range(8):
                for bx in range(8):
                    e = struct.unpack_from(">H", chunks, chunk_id * 128 + (by * 8 + bx) * 2)[0]
                    blk = e & 0x3FF
                    bh, bv = (e >> 10) & 1, (e >> 11) & 1
                    if blk * 8 + 8 > len(blocks):
                        continue
                    for i in range(4):
                        p = struct.unpack_from(">H", blocks, blk * 8 + i * 2)[0]
                        tx, ty = i & 1, i >> 1
                        if bh:
                            tx ^= 1
                        if bv:
                            ty ^= 1
                        draw_tile(p, cx * 128 + bx * 16 + tx * 8, cy * 128 + by * 16 + ty * 8, bh, bv)
    if scale_down > 1:
        img = img.resize((w // scale_down, h // scale_down), Image.NEAREST)
    img.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--disasm", default=os.path.join(os.path.dirname(__file__), "..", ".."))
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "nitrofs", "levels"))
    ap.add_argument("--level", default="aiz1", choices=sorted(LEVELS))
    ap.add_argument("--png", help="ademas, dibujar la capa FG completa a este PNG")
    ap.add_argument("--png-bg", help="ademas, dibujar la capa BG completa a este PNG")
    a = ap.parse_args()
    lv = load_level(a.disasm, LEVELS[a.level])
    export_ds(lv, a.out, a.level)
    if LEVELS[a.level].get("anim"):
        export_anim(a.disasm, a.out, a.level, LEVELS[a.level]["anim"])
    export_common(a.disasm, os.path.join(a.out, "..", "common"))
    if a.png:
        render_png(lv, a.png, "fg")
    if a.png_bg:
        render_png(lv, a.png_bg, "bg")


if __name__ == "__main__":
    main()
