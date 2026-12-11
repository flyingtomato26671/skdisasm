#include "sprite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 256
#define SCREEN_H 192
#define SPEED_DEPENDENT_DELAY 4

static const uint8_t kDsW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t kDsH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

static void *readAll(const char *dir, const char *name, const char *ext, size_t *size, char *err, size_t errSize)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.%s", dir, name, ext);
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errSize, "no se pudo abrir %s", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *buf = malloc(n > 0 ? (size_t)n : 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        snprintf(err, errSize, "%s: %s", path, buf ? "lectura incompleta" : "sin memoria");
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

bool spriteLoad(SpriteSet *s, const char *dir, const char *name, char *err, size_t errSize)
{
    memset(s, 0, sizeof(*s));
    s->data = readAll(dir, name, "spr", &s->size, err, errSize);
    if (!s->data)
        return false;
    s->numFrames = rd16(s->data);
    s->maxTiles = rd16(s->data + 2);
    if (s->size < 4u + 4u * s->numFrames) {
        snprintf(err, errSize, "%s.spr: archivo corto", name);
        goto fail;
    }
    s->anims = readAll(dir, name, "ani", &s->animsSize, err, errSize);
    if (!s->anims)
        goto fail;
    s->numAnims = rd16(s->anims);
    return true;
fail:
    spriteFree(s);
    return false;
}

void spriteFree(SpriteSet *s)
{
    free(s->data);
    free(s->anims);
    free(s->frameBase);
    memset(s, 0, sizeof(*s));
}

static const uint8_t *frameData(const SpriteSet *s, int frame)
{
    if (frame < 0 || frame >= s->numFrames)
        return NULL;
    uint32_t off = rd32(s->data + 4 + frame * 4);
    return off + 4 <= s->size ? s->data + off : NULL;
}

const uint8_t *spriteFrameTiles(const SpriteSet *s, int frame, int *numTiles)
{
    const uint8_t *f = frameData(s, frame);
    if (!f)
        return NULL;
    int np = rd16(f);
    *numTiles = rd16(f + 2);
    size_t head = 4 + (size_t)np * 10;
    head += (4 - head % 4) % 4; // los tiles empiezan alineados a 4 bytes
    return f + head;
}

int spriteBuild(const SpriteSet *s, int frame, int sx, int sy, bool mirror, bool vflip, uint16_t tileBase, HwSprite *out,
                int max)
{
    const uint8_t *f = frameData(s, frame);
    if (!f)
        return 0;
    int np = rd16(f), n = 0;
    for (int i = 0; i < np && n < max; i++) {
        const uint8_t *p = f + 4 + i * 10;
        int x = (int16_t)rd16(p), y = (int16_t)rd16(p + 2);
        int w = p[4], h = p[5], shape = (p[6] >> 2) & 3, size = p[6] & 3, flags = p[7];
        int hf = flags & 1, vf = (flags >> 1) & 1;
        if (shape > 2)
            continue;
        int W = kDsW[shape][size], H = kDsH[shape][size];
        if (mirror) {
            x = -x - w; // reflejar la pieza alrededor del centro del objeto
            hf ^= 1;
        }
        if (vflip) {
            y = -y - h;
            vf ^= 1;
        }
        // las piezas de 24 px se rellenaron a 32 por la derecha/abajo; al voltear, el relleno queda del otro lado
        if (hf)
            x -= W - w;
        if (vf)
            y -= H - h;
        int px = sx + x, py = sy + y;
        if (px >= SCREEN_W || py >= SCREEN_H || px + W <= 0 || py + H <= 0)
            continue;
        HwSprite *o = &out[n++];
        o->x = (int16_t)px;
        o->y = (int16_t)py;
        o->shape = (uint8_t)shape;
        o->size = (uint8_t)size;
        o->hflip = (uint8_t)hf;
        o->vflip = (uint8_t)vf;
        o->palette = (flags >> 2) & 3;
        o->mdPriority = (flags >> 7) & 1;
        o->tile = (uint16_t)(tileBase + rd16(p + 8));
    }
    return n;
}

const uint8_t *spriteAnimScript(const SpriteSet *s, int anim, size_t *len)
{
    if (anim < 0 || anim >= s->numAnims)
        return NULL;
    size_t start = rd16(s->anims + 2 + anim * 2);
    size_t end = anim + 1 < s->numAnims ? rd16(s->anims + 2 + (anim + 1) * 2) : s->animsSize;
    if (start >= s->animsSize || end > s->animsSize || end <= start)
        return NULL;
    *len = end - start;
    return s->anims + start;
}

void animStart(Animator *a, const SpriteSet *s, int anim)
{
    a->anim = (uint8_t)anim;
    a->index = 0;
    a->timer = 0;
    size_t len;
    const uint8_t *sc = spriteAnimScript(s, anim, &len);
    a->frame = (sc && len > 1 && sc[1] < 0xFC) ? sc[1] : 0;
}

// Misma logica que Animate_Sprite: al acabarse el tiempo se lee el siguiente byte del script; los bytes $FC+ son
// comandos ($FF repetir, $FE retroceder n, $FD cambiar a la animacion n).
void animStep(Animator *a, const SpriteSet *s)
{
    size_t len;
    const uint8_t *sc = spriteAnimScript(s, a->anim, &len);
    if (!sc)
        return;
    if (--a->timer >= 0)
        return;
    a->timer = sc[0] >= 0xFD ? SPEED_DEPENDENT_DELAY : sc[0];
    for (int guard = 0; guard < 4; guard++) {
        size_t i = 1 + (size_t)a->index;
        if (i >= len)
            return;
        uint8_t b = sc[i];
        if (b < 0xFC) {
            a->frame = b;
            a->index++;
            return;
        }
        if (b == 0xFF) {
            a->index = 0;
        } else if (b == 0xFE && i + 1 < len) {
            a->index = (uint8_t)(a->index - sc[i + 1]);
        } else if (b == 0xFD && i + 1 < len) {
            animStart(a, s, sc[i + 1]);
            return;
        } else {
            return; // $FC y demas comandos: se quedan en el cuadro actual por ahora
        }
    }
}

uint16_t spriteLayoutResident(SpriteSet *s, uint16_t baseTile)
{
    free(s->frameBase);
    s->frameBase = calloc(s->numFrames + 1u, sizeof(uint16_t));
    for (int f = 0; f < s->numFrames; f++) {
        int nt = 0;
        spriteFrameTiles(s, f, &nt);
        s->frameBase[f] = baseTile;
        baseTile = (uint16_t)(baseTile + nt);
    }
    return baseTile;
}
