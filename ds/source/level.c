#include "level.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 256
#define SCREEN_H 192

static void *readFile(const char *dir, const char *name, const char *ext, size_t *size, char *err, size_t errSize)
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

// Los archivos son little-endian, igual que el ARM de la DS y que una PC x86/ARM, asi que se leen directo.
bool levelLoad(Level *lv, const char *dir, const char *name, char *err, size_t errSize)
{
    memset(lv, 0, sizeof(*lv));
    size_t n;
    uint8_t *lay = readFile(dir, name, "lay", &n, err, errSize);
    if (!lay)
        return false;
    uint16_t hdr[4];
    memcpy(hdr, lay, sizeof(hdr));
    lv->w[LAYER_FG] = hdr[0];
    lv->h[LAYER_FG] = hdr[1];
    lv->w[LAYER_BG] = hdr[2];
    lv->h[LAYER_BG] = hdr[3];
    size_t fgSize = (size_t)hdr[0] * hdr[1], bgSize = (size_t)hdr[2] * hdr[3];
    if (n != 8 + fgSize + bgSize) {
        snprintf(err, errSize, "%s.lay: tamano %u, esperado %u", name, (unsigned)n, (unsigned)(8 + fgSize + bgSize));
        free(lay);
        return false;
    }
    // un solo bloque de memoria: el layout empieza en lay+8
    lv->layout[LAYER_FG] = lay + 8;
    lv->layout[LAYER_BG] = lay + 8 + fgSize;

    lv->chunks = readFile(dir, name, "chk", &n, err, errSize);
    if (!lv->chunks)
        goto fail;
    lv->numChunks = n / 128;
    lv->blocks = readFile(dir, name, "blk", &n, err, errSize);
    if (!lv->blocks)
        goto fail;
    lv->numBlocks = n / 8;
    lv->tiles = readFile(dir, name, "til", &lv->tilesSize, err, errSize);
    if (!lv->tiles)
        goto fail;
    uint16_t *pal = readFile(dir, name, "pal", &n, err, errSize);
    if (!pal)
        goto fail;
    memcpy(lv->palette, pal, n < sizeof(lv->palette) ? n : sizeof(lv->palette));
    free(pal);
    uint16_t *sta = readFile(dir, name, "sta", &n, err, errSize);
    if (!sta)
        goto fail;
    if (n < 12) {
        snprintf(err, errSize, "%s.sta: archivo viejo, vuelve a correr tools/s3k_level.py", name);
        free(sta);
        goto fail;
    }
    lv->startX = sta[0];
    lv->startY = sta[1];
    lv->camMinX = sta[2];
    lv->camMaxX = sta[3];
    lv->camMinY = sta[4];
    lv->camMaxY = sta[5];
    free(sta);
    uint8_t *col = readFile(dir, name, "col", &n, err, errSize);
    if (!col)
        goto fail;
    if (n != sizeof(lv->colPrimary) * 2) {
        snprintf(err, errSize, "%s.col: tamano %u", name, (unsigned)n);
        free(col);
        goto fail;
    }
    memcpy(lv->colPrimary, col, sizeof(lv->colPrimary));
    memcpy(lv->colSecondary, col + sizeof(lv->colPrimary), sizeof(lv->colSecondary));
    free(col);
    return true;

fail:
    levelFree(lv);
    return false;
}

void levelFree(Level *lv)
{
    if (lv->layout[LAYER_FG])
        free(lv->layout[LAYER_FG] - 8);
    free(lv->chunks);
    free(lv->blocks);
    free(lv->tiles);
    memset(lv, 0, sizeof(*lv));
}

uint16_t levelTile(const Level *lv, int layer, int tx, int ty)
{
    // 1 chunk = 128 px = 16 tiles
    int cx = tx >> 4, cy = ty >> 4;
    int w = lv->w[layer], h = lv->h[layer];
    if (layer == LAYER_BG) {
        cx %= w;
        if (cx < 0)
            cx += w;
    }
    if (tx < 0 || ty < 0 || cx >= w || cy >= h)
        return 0;
    unsigned chunk = lv->layout[layer][cy * w + cx];
    if (chunk >= lv->numChunks)
        return 0;
    // 1 bloque = 16 px = 2 tiles; 8x8 bloques por chunk
    uint16_t e = lv->chunks[chunk * 64 + ((ty & 15) >> 1) * 8 + ((tx & 15) >> 1)];
    unsigned blk = e & 0x3FF;
    if (blk >= lv->numBlocks)
        return 0;
    unsigned hf = (e >> 10) & 1, vf = (e >> 11) & 1;
    unsigned sx = (tx & 1) ^ hf, sy = (ty & 1) ^ vf;
    uint16_t p = lv->blocks[blk * 4 + sy * 2 + sx];
    p ^= (uint16_t)((hf << 10) | (vf << 11)); // voltear el bloque tambien voltea cada tile
    return p & 0x7FFF;
}

void levelDrawWindow(const Level *lv, int layer, uint16_t *map64, int camX, int camY)
{
    int tx0 = (camX >> 3) - 1, ty0 = (camY >> 3) - 1;
    int tx1 = ((camX + SCREEN_W) >> 3) + 1, ty1 = ((camY + SCREEN_H) >> 3) + 1;
    for (int ty = ty0; ty <= ty1; ty++) {
        int my = ty & 63;
        for (int tx = tx0; tx <= tx1; tx++) {
            int mx = tx & 63;
            // 64x64 en la DS = 4 bloques de 32x32: [0] arriba-izq, [1] arriba-der, [2] abajo-izq, [3] abajo-der
            int idx = ((mx >> 5) + (my >> 5) * 2) * 1024 + (my & 31) * 32 + (mx & 31);
            map64[idx] = levelTile(lv, layer, tx, ty);
        }
    }
}
