#!/usr/bin/env python3
"""Convierte los sprites de un personaje de S3K (arte sin comprimir + mapeos + DPLC + animaciones) al formato de la DS.

Uso:
    python3 s3k_sprite.py                      # escribe nitrofs/sprites/sonic.spr y sonic.ani
    python3 s3k_sprite.py --png hoja.png       # ademas dibuja todos los cuadros a una hoja de revision

En la Mega Drive cada cuadro se arma con piezas de 8..32 px (multiplos de 8) cuyos tiles van por columnas, y el DPLC
dice que tiles del arte se copian a VRAM para ese cuadro. En la DS los sprites solo miden 8, 16, 32 o 64 px por lado
y sus tiles van por filas. El convertidor ya resuelve todo eso por cuadro: cada cuadro trae sus piezas en formato DS
y sus tiles ordenados, listos para copiar con DMA al cambiar de cuadro (lo mismo que hace el DPLC en el original).

Formato .spr (little-endian):
    u16 numCuadros, u16 maxTiles (el mas grande de todos los cuadros)
    u32 offset[numCuadros] (desde el inicio del archivo)
    por cuadro (alineado a 4 bytes):
        u16 numPiezas, u16 numTiles
        numPiezas x 8 bytes: s16 x, s16 y, u8 ancho, u8 alto (px reales, para voltear),
                             u8 forma (bits 0-1 tamano DS, bits 2-3 forma DS: 0 cuadrada, 1 ancha, 2 alta),
                             u8 banderas (bit 0 flip H, bit 1 flip V, bits 2-3 paleta, bit 7 prioridad MD)
                             ... seguido de u16 primerTile (relativo al cuadro); son 10 bytes en total por pieza
        numTiles x 32 bytes de tiles 4bpp en orden DS
Formato .ani: u16 numAnimaciones, u16 offset[num] (desde el inicio del archivo), luego los scripts tal cual el original.
"""
import argparse
import os
import struct

import asmdata
import compression

CHARACTERS = {
    "sonic": dict(
        art=["General/Sprites/Sonic/Art/Sonic.unc", "General/Sprites/Sonic/Art/Sonic Extra.unc"],
        extra_from=0xDA,  # Sonic_Load_PLC2: los cuadros >= $DA leen el arte de ArtUnc_Sonic_Extra
        maps=("General/Sprites/Sonic/Map - Sonic.asm", "Map_Sonic_"),
        dplc=("General/Sprites/Sonic/DPLC - Sonic.asm", "PLC_Sonic_"),
        anim=("General/Sprites/Sonic/Anim - Sonic.asm", "AniSonic_"),
        palette=("General/Sprites/Sonic/Palettes/SonicAndTails.bin", 0x20),
    ),
}

# Objetos con arte fijo (sin DPLC): todo el arte esta en VRAM y los mapeos apuntan a tiles absolutos.
# art_tile del original: la paleta y la prioridad de las piezas se suman en el juego, no aqui.
def _static(art, maps, off=0):
    return dict(art=art if isinstance(art, list) else [art], maps=maps, tile_offset=off)


_LM = "General/Sprites/Level Misc/"
_SPRING = [(_LM + "Map - Spring.asm", "Map_Spring_"), (_LM + "Map - Spring.asm", "Map_Spring2_")]
# Resortes: el arte es SpikesSprings.nem; el vertical empieza en el tile $10 y el horizontal en el $20
# "keep": solo estos cuadros llevan piezas (el resto queda vacio) para no gastar VRAM de sprites (limite de 1024 tiles)
CHARACTERS["spring_v"] = _static(_LM + "SpikesSprings.nem", _SPRING, 0x10)
CHARACTERS["spring_v"]["keep"] = [0, 1, 2, 11, 12, 13]
CHARACTERS["spring_h"] = _static(_LM + "SpikesSprings.nem", _SPRING, 0x20)
CHARACTERS["spring_h"]["keep"] = [3, 4, 5, 14, 15, 16]
_SPIKES = (_LM + "Map - Spikes.asm", "Map_Spikes_")
CHARACTERS["spikes_v"] = _static(_LM + "SpikesSprings.nem", _SPIKES, 0x8)   # cuadros 0-3, pinchos verticales
CHARACTERS["spikes_h"] = _static(_LM + "SpikesSprings.nem", _SPIKES, 0x0)   # cuadros 4-7, pinchos de lado
# AIZ1 solo usa los pinchos verticales de los cuadros 0 y 2 (subtipos 0, 1 y $20); el resto no se carga
CHARACTERS["spikes_v"]["keep"] = [0, 2]
CHARACTERS["spikes_h"]["keep"] = []
CHARACTERS["ring"] = dict(art=["General/Sprites/Ring/Ring.nem"], maps=("General/Sprites/Ring/Map - Ring.asm", "Map_Ring_"))

_AIZ = "Levels/AIZ/"
_AIZMO = _AIZ + "Misc Object Data/"
# Plantas de primer plano (ArtTile_AIZMisc1), plataforma flotante (ArtTile_AIZFloatingPlatform), poste de control
# (ArtTile_StarPost+8) y plataforma que se rompe (usa tiles del propio nivel desde el $001; se parte en piezas sueltas)
CHARACTERS["plant"] = dict(art=[_AIZ + "Nemesis Art/Misc Art 1.nem"], maps=(_AIZMO + "Map - Foreground Plant.asm", "Map_AIZForegroundPlant_"))
CHARACTERS["platform"] = dict(art=[_AIZ + "Nemesis Art/Cork Floor 1.nem"], maps=(_AIZMO + "Map - Floating Platform.asm", "Map_AIZFloatingPlatform_"))
CHARACTERS["starpost"] = _static("General/Sprites/Enemy Misc/EnemyPtsStarpost.nem",
                                 ("General/Sprites/Starpost/Map - Starpost.asm", "Map_StarPost_"), 8)
# Monitor: cuadros 0..$B (caja con icono). Los iconos sueltos (primera pieza de los cuadros 1..10) quedan en 12..21
CHARACTERS["monitor"] = dict(art=["General/Sprites/Monitors/Monitors.nem"],
                             maps=("General/Sprites/Monitors/Map - Monitor.asm", "Map_Monitor_"), first=list(range(1, 11)), keep=[0, 11] + list(range(12, 22)))
# Roca rompible (Map_AIZRock, acto 1): cuadros 0..2 la roca y 3..4 los trozos (5 y 6 son los mismos espejados)
CHARACTERS["rock"] = dict(art=[_AIZ + "Nemesis Art/Misc Art 1.nem"], maps=(_AIZMO + "Map - Rock.asm", "Map_AIZRock_"), keep=[0, 1, 2, 3, 4])
# Enredadera (Map_AIZRideVine_, ArtTile_AIZSwingVine): 32 cuadros de segmento segun el angulo, $20 = asa y $21 = base
CHARACTERS["vine"] = dict(art=[_AIZ + "Nemesis Art/Swing Vine.nem"], maps=(_AIZMO + "Map - (&MHZ) Ride Vine.asm", "Map_AIZRideVine_"))
# Suelo de corcho (Map_AIZCorkFloor): tiles del nivel; el cuadro 1 se parte en piezas (cuadros 2..13)
CHARACTERS["cork"] = dict(level="aiz1", art=[], split=[1], maps=(_AIZMO + "Map - Cork Floor.asm", "Map_AIZCorkFloor_"),
                          tile_offset=1, keep=list(range(2, 14)))
CHARACTERS["collapse"] = dict(level="aiz1", art=[], split=[2],
                              maps=(_AIZMO + "Map - Collapsing Platform.asm", "Map_AIZCollapsingPlatform_"), tile_offset=1, keep=list(range(4, 28)))

DS_PAD = {8: 8, 16: 16, 24: 32, 32: 32}
# (ancho, alto) DS -> (forma, tamano)
DS_SHAPES = {
    (8, 8): (0, 0), (16, 16): (0, 1), (32, 32): (0, 2),
    (16, 8): (1, 0), (32, 8): (1, 1), (32, 16): (1, 2),
    (8, 16): (2, 0), (8, 32): (2, 1), (16, 32): (2, 2),
}


def load(disasm, spec):
    rd = lambda rel: open(os.path.join(disasm, rel), "rb").read()
    arts = [compression.nemesis(rd(a))[0] if a.endswith(".nem") else rd(a) for a in spec["art"]]
    if "level" in spec:  # arte = tiles 8x8 del nivel
        import s3k_level
        arts = [s3k_level.load_level(disasm, s3k_level.LEVELS[spec["level"]])["tiles"]]
    # uno o varios mapeos (el segundo, por ejemplo, es la version con otra paleta); sus cuadros se numeran seguidos
    mapspecs = spec["maps"] if isinstance(spec["maps"], list) else [spec["maps"]]
    mlist = []  # (datos, offset del cuadro)
    for mfile, mlabel in mapspecs:
        md, ml = asmdata.parse(os.path.join(disasm, mfile))
        mlist += [(md, o) for o in asmdata.offset_table(md, ml, mlabel)]
    mtab = mlist
    tile_off = spec.get("tile_offset", 0)
    dtab = ddata = None
    if "dplc" in spec:
        ddata, dlab = asmdata.parse(os.path.join(disasm, spec["dplc"][0]))
        dtab = asmdata.offset_table(ddata, dlab, spec["dplc"][1])
        if len(dtab) != len(mtab):
            raise ValueError("el mapeo tiene %d cuadros y el DPLC %d" % (len(mtab), len(dtab)))
    adata, atab = b"", []
    if "anim" in spec:
        adata, alab = asmdata.parse(os.path.join(disasm, spec["anim"][0]))
        atab = asmdata.offset_table(adata, alab, spec["anim"][1])
    frames = []
    for f in range(len(mtab)):
        # tiles que el DPLC copia a VRAM para este cuadro, en orden
        vram = bytearray()
        if dtab is None:
            vram += arts[0]
        else:
            art = arts[1] if f >= spec["extra_from"] else arts[0]
            p = dtab[f]
            n = struct.unpack_from(">H", ddata, p)[0]
            for i in range(n):
                e = struct.unpack_from(">H", ddata, p + 2 + i * 2)[0]
                cnt, first = (e >> 12) + 1, e & 0xFFF
                vram += art[first * 32:(first + cnt) * 32]
        # piezas del mapeo: y (s8), tamano, patron (u16), x (s16)
        mdata, p = mtab[f]
        n = struct.unpack_from(">H", mdata, p)[0]
        pieces = []
        for i in range(n):
            y, size, pat, x = struct.unpack_from(">bBHh", mdata, p + 2 + i * 6)
            pieces.append(dict(x=x, y=y, w=((size >> 2) & 3) * 8 + 8, h=(size & 3) * 8 + 8,
                               tile=(pat & 0x7FF) + (tile_off if dtab is None else 0), hflip=(pat >> 11) & 1, vflip=(pat >> 12) & 1,
                               pal=(pat >> 13) & 3, prio=(pat >> 15) & 1))
        frames.append(dict(vram=bytes(vram), pieces=pieces))
    # animaciones: hasta el siguiente script (o el final de la tabla de datos usados)
    starts = sorted(set(atab))
    anims = []
    for a in atab:
        nxt = [s for s in starts if s > a]
        end = nxt[0] if nxt else len(adata)
        anims.append(adata[a:end])
    # cuadros partidos: una pieza por cuadro nuevo (fragmentos que caen), al final de la lista
    for sf in spec.get("split", []):
        for pc in list(frames[sf]["pieces"]):
            frames.append(dict(vram=frames[sf]["vram"], pieces=[dict(pc)]))
    for sf in spec.get("first", []):
        frames.append(dict(vram=frames[sf]["vram"], pieces=[dict(frames[sf]["pieces"][0])]))
    if "keep" in spec:
        for i, fr in enumerate(frames):
            if i not in spec["keep"]:
                fr["pieces"] = []
    pal = rd(spec["palette"][0])[:spec["palette"][1]] if "palette" in spec else bytes(32)
    return frames, anims, pal


def md_tile(vram, t):
    """Tile 8x8 de la Mega Drive como lista de 64 indices de color (o ceros si no se cargo)."""
    b = vram[t * 32:t * 32 + 32].ljust(32, b"\0")
    return [(b[i // 2] >> 4) if i % 2 == 0 else (b[i // 2] & 15) for i in range(64)]


def piece_pixels(vram, pc):
    """Pixeles de una pieza sin voltear, w*h indices de color. En la Mega Drive los tiles van por columnas."""
    w, h = pc["w"], pc["h"]
    out = [0] * (w * h)
    cols, rows = w // 8, h // 8
    for tx in range(cols):
        for ty in range(rows):
            t = md_tile(vram, pc["tile"] + tx * rows + ty)
            for y in range(8):
                for x in range(8):
                    out[(ty * 8 + y) * w + tx * 8 + x] = t[y * 8 + x]
    return out


def ds_tiles(pixels, w, h, W, H):
    """Rellena la pieza a WxH y la parte en tiles DS por filas (nibble bajo = pixel izquierdo)."""
    out = bytearray()
    for ty in range(H // 8):
        for tx in range(W // 8):
            for y in range(8):
                for x in range(0, 8, 2):
                    px = [0, 0]
                    for k in range(2):
                        X, Y = tx * 8 + x + k, ty * 8 + y
                        px[k] = pixels[Y * w + X] if X < w and Y < h else 0
                    out.append(px[0] | (px[1] << 4))
    return bytes(out)


def export(frames, anims, out_dir, name):
    os.makedirs(out_dir, exist_ok=True)
    blobs, max_tiles = [], 0
    for fr in frames:
        head, tiles = bytearray(), bytearray()
        for pc in fr["pieces"]:
            W, H = DS_PAD[pc["w"]], DS_PAD[pc["h"]]
            shape, size = DS_SHAPES[(W, H)]
            first = len(tiles) // 32
            tiles += ds_tiles(piece_pixels(fr["vram"], pc), pc["w"], pc["h"], W, H)
            flags = pc["hflip"] | (pc["vflip"] << 1) | (pc["pal"] << 2) | (pc["prio"] << 7)
            head += struct.pack("<hhBBBBH", pc["x"], pc["y"], pc["w"], pc["h"], size | (shape << 2), flags, first)
        ntiles = len(tiles) // 32
        max_tiles = max(max_tiles, ntiles)
        blob = struct.pack("<HH", len(fr["pieces"]), ntiles) + head
        blob += bytes(-len(blob) % 4) + tiles
        blobs.append(blob)
    hdr = 4 + 4 * len(blobs)
    offs, pos = [], hdr
    for b in blobs:
        pos += -pos % 4
        offs.append(pos)
        pos += len(b)
    data = bytearray(struct.pack("<HH", len(blobs), max_tiles) + struct.pack("<%dI" % len(offs), *offs))
    for o, b in zip(offs, blobs):
        data += bytes(o - len(data)) + b
    open(os.path.join(out_dir, name + ".spr"), "wb").write(data)

    ahdr = 2 + 2 * len(anims)
    aoffs, pos = [], ahdr
    for a in anims:
        aoffs.append(pos)
        pos += len(a)
    open(os.path.join(out_dir, name + ".ani"), "wb").write(
        struct.pack("<H%dH" % len(anims), len(anims), *aoffs) + b"".join(anims))
    print("%s: %d cuadros, %d animaciones, maximo %d tiles por cuadro (%d bytes de VRAM)" % (
        name, len(frames), len(anims), max_tiles, max_tiles * 32))
    return max_tiles


def render_sheet(frames, pal, path, cols=16, cell=64):
    """Hoja de revision dibujada directo desde los datos de la Mega Drive (no desde la salida DS)."""
    from PIL import Image, ImageDraw
    colors = [((c >> 1 & 7) * 36, (c >> 5 & 7) * 36, (c >> 9 & 7) * 36) for c in struct.unpack(">16H", pal)]
    rows = (len(frames) + cols - 1) // cols
    img = Image.new("RGB", (cols * cell, rows * cell), (40, 40, 60))
    px = img.load()
    d = ImageDraw.Draw(img)
    for f, fr in enumerate(frames):
        ox, oy = (f % cols) * cell + cell // 2, (f // cols) * cell + cell // 2 + 8
        d.text(((f % cols) * cell + 2, (f // cols) * cell + 1), "%02X" % f, fill=(160, 160, 160))
        for pc in reversed(fr["pieces"]):  # la primera pieza va encima
            pix = piece_pixels(fr["vram"], pc)
            for y in range(pc["h"]):
                for x in range(pc["w"]):
                    c = pix[y * pc["w"] + x]
                    if not c:
                        continue
                    X = pc["w"] - 1 - x if pc["hflip"] else x
                    Y = pc["h"] - 1 - y if pc["vflip"] else y
                    sx, sy = ox + pc["x"] + X, oy + pc["y"] + Y
                    if 0 <= sx < img.width and 0 <= sy < img.height:
                        px[sx, sy] = colors[c]
    img.save(path)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument("--disasm", default=os.path.join(here, "..", ".."))
    ap.add_argument("--out", default=os.path.join(here, "..", "nitrofs", "sprites"))
    ap.add_argument("--character", help="solo este (por defecto: todos)", choices=sorted(CHARACTERS))
    ap.add_argument("--png", help="ademas, dibujar todos los cuadros a esta hoja (con --character)")
    a = ap.parse_args()
    for name in [a.character] if a.character else sorted(CHARACTERS):
        frames, anims, pal = load(a.disasm, CHARACTERS[name])
        export(frames, anims, a.out, name)
        if a.png:
            render_sheet(frames, pal, a.png)


if __name__ == "__main__":
    main()
