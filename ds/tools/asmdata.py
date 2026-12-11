"""Lector minimo de archivos de datos del disasm (mapeos, DPLC, animaciones).

Entiende etiquetas, dc.b / dc.w / dc.l y 'even'. Los valores pueden ser numeros ($hex, decimales, negativos) o
restas de etiquetas (word_146A0E-Map_Sonic_). Devuelve los bytes big-endian tal como los ensamblaria AS, junto con
el offset de cada etiqueta, asi el resto del codigo lee los datos igual que el juego.
"""
import re

_SIZES = {"b": 1, "w": 2, "l": 4}
_LINE = re.compile(r"^\s*(?:([A-Za-z_.][\w.]*):)?\s*(?:(dc)\.([bwl])\s+(.*)|(even))?\s*$")


def _strip_comment(line):
    out, quote = [], False
    for ch in line:
        if ch in "'\"":
            quote = not quote
        if ch == ";" and not quote:
            break
        out.append(ch)
    return "".join(out)


def _split_args(s):
    return [a.strip() for a in s.split(",") if a.strip()]


def _eval(expr, labels):
    def repl_label(m):
        name = m.group(0)
        if name in labels:
            return str(labels[name])
        raise KeyError("etiqueta desconocida: %s" % name)

    e = re.sub(r"\$([0-9A-Fa-f]+)", lambda m: str(int(m.group(1), 16)), expr)
    e = re.sub(r"[A-Za-z_.][\w.]*", repl_label, e)
    if not re.fullmatch(r"[\d\s+\-*/()]+", e):
        raise ValueError("expresion no soportada: %s" % expr)
    return int(eval(e))  # solo digitos y operadores, ya validado


def parse(path):
    """Devuelve (bytes, {etiqueta: offset})."""
    with open(path, encoding="latin-1") as f:
        lines = [_strip_comment(l) for l in f]
    # pasada 1: offsets de las etiquetas (el tamano no depende de los valores)
    labels, items, pos = {}, [], 0
    for n, line in enumerate(lines, 1):
        if not line.strip():
            continue
        m = _LINE.match(line)
        if not m:
            raise ValueError("%s:%d: linea no soportada: %s" % (path, n, line.strip()))
        label, dc, size, args, even = m.groups()
        if label:
            labels[label] = pos
        if even and pos & 1:
            items.append((None, 1, "0"))
            pos += 1
        if dc:
            for a in _split_args(args):
                items.append((n, _SIZES[size], a))
                pos += _SIZES[size]
    # pasada 2: valores
    out = bytearray()
    for n, size, expr in items:
        v = _eval(expr, labels) & ((1 << (size * 8)) - 1)
        out += v.to_bytes(size, "big")
    return bytes(out), labels


def offset_table(data, labels, base, count=None):
    """Lee una tabla de offsets de 16 bits relativos a 'base' (como Map_Sonic_). Si no se da count, la tabla
    termina en la siguiente etiqueta o donde empiezan los primeros datos a los que apunta."""
    import struct
    start = labels[base]
    end = min([v for v in labels.values() if v > start] + [len(data)])
    out, i = [], 0
    while True:
        if count is not None and i >= count:
            break
        p = start + i * 2
        if count is None and (p >= end or (out and p >= min(out))):
            break
        off = struct.unpack_from(">h", data, p)[0]
        out.append(start + off)
        i += 1
    return out
