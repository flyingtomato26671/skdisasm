#include "collision.h"

#include <stdio.h>
#include <string.h>

Tables g_tables;
ColState g_col;

static bool readExact(const char *dir, const char *name, void *dst, size_t size, char *err, int errSize)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, (size_t)errSize, "no se pudo abrir %s", path);
        return false;
    }
    size_t n = fread(dst, 1, size, f);
    fclose(f);
    if (n != size) {
        snprintf(err, (size_t)errSize, "%s: tamano incorrecto", path);
        return false;
    }
    return true;
}

bool tablesLoad(const char *dir, char *err, int errSize)
{
    return readExact(dir, "sine.bin", g_tables.sine, sizeof(g_tables.sine), err, errSize) &&
           readExact(dir, "atan.bin", g_tables.arcTan, sizeof(g_tables.arcTan), err, errSize) &&
           readExact(dir, "angles.bin", g_tables.angles, sizeof(g_tables.angles), err, errSize) &&
           readExact(dir, "height.bin", g_tables.heightMaps, sizeof(g_tables.heightMaps), err, errSize) &&
           readExact(dir, "heightrot.bin", g_tables.heightMapsRot, sizeof(g_tables.heightMapsRot), err, errSize);
}

void getSineCosine(uint8_t angle, int16_t *sin, int16_t *cos)
{
    *cos = g_tables.sine[angle + 0x40];
    *sin = g_tables.sine[angle];
}

uint8_t getArcTan(int16_t x, int16_t y)
{
    if (x == 0 && y == 0)
        return 0x40; // GetArcTan_Zero
    uint32_t ax = (uint16_t)(x < 0 ? -x : x), ay = (uint16_t)(y < 0 ? -y : y);
    int d0;
    if (ay < ax) {
        d0 = g_tables.arcTan[(uint16_t)((ay << 8) / ax)];
    } else {
        d0 = 0x40 - g_tables.arcTan[(uint16_t)((ax << 8) / ay)];
    }
    if (x < 0)
        d0 = -d0 + 0x80;
    if (y < 0)
        d0 = -d0 + 0x100;
    return (uint8_t)d0;
}

uint16_t findTileFG(uint16_t x, uint16_t y)
{
    const Level *lv = g_col.level;
    unsigned row = y >> 7, col = x >> 7;
    if (row >= lv->h[LAYER_FG] || col >= lv->w[LAYER_FG])
        return 0;
    unsigned chunk = lv->layout[LAYER_FG][row * lv->w[LAYER_FG] + col];
    if (chunk >= lv->numChunks)
        return 0;
    return lv->chunks[chunk * 64 + ((y >> 4) & 7) * 8 + ((x >> 4) & 7)];
}

// Angulo del bloque segun su volteo (comun a piso y pared)
static uint8_t flipAngleV(uint8_t a) { return (uint8_t)(-(uint8_t)(a + 0x40) - 0x40); }

// ---- FindFloor -------------------------------------------------------------------------------------------------

// sub_F30C: segundo bloque, cuando el primero estaba vacio o lleno
static int16_t findFloor2(uint16_t y, uint16_t x, uint16_t flipMask, int solidBit, uint8_t *angleOut)
{
    uint16_t d4 = findTileFG(x, y);
    uint16_t blk = d4 & 0x3FF;
    if (blk && ((d4 >> solidBit) & 1)) {
        uint8_t idx = g_col.collisionAddr[blk];
        if (idx) {
            *angleOut = g_tables.angles[idx];
            uint16_t d1 = x;
            if (d4 & 0x400) {
                d1 = (uint16_t)~d1;
                *angleOut = (uint8_t)-*angleOut;
            }
            if (d4 & 0x800)
                *angleOut = flipAngleV(*angleOut);
            int16_t h = g_tables.heightMaps[idx * 16 + (d1 & 0xF)];
            if ((d4 ^ flipMask) & 0x800)
                h = (int16_t)-h;
            if (h > 0)
                return (int16_t)(0xF - ((y & 0xF) + h));
            if (h < 0 && (int16_t)((y & 0xF) + h) < 0)
                return (int16_t)~(y & 0xF); // loc_F394
        }
    }
    return (int16_t)(0xF - (y & 0xF)); // loc_F31C
}

int16_t findFloor(uint16_t y, uint16_t x, int16_t dir, uint16_t flipMask, int solidBit, uint8_t *angleOut)
{
    // sub_F264 (Background_collision_flag no se usa en AIZ)
    uint16_t d4 = findTileFG(x, y);
    uint16_t blk = d4 & 0x3FF;
    if (blk && ((d4 >> solidBit) & 1)) {
        uint8_t idx = g_col.collisionAddr[blk];
        if (idx) {
            *angleOut = g_tables.angles[idx];
            uint16_t d1 = x;
            if (d4 & 0x400) {
                d1 = (uint16_t)~d1;
                *angleOut = (uint8_t)-*angleOut;
            }
            if (d4 & 0x800)
                *angleOut = flipAngleV(*angleOut);
            int16_t h = g_tables.heightMaps[idx * 16 + (d1 & 0xF)];
            if ((d4 ^ flipMask) & 0x800)
                h = (int16_t)-h;
            if (h != 0) {
                bool full;
                if (h < 0)
                    full = (int16_t)((y & 0xF) + h) < 0;
                else
                    full = (h == 0x10);
                if (full) { // loc_F2FE: el bloque esta lleno, revisar el de antes
                    return (int16_t)(findFloor2((uint16_t)(y - dir), x, flipMask, solidBit, angleOut) - 0x10);
                }
                if (h > 0)
                    return (int16_t)(0xF - ((y & 0xF) + h));
            }
        }
    }
    // loc_F274: bloque vacio, revisar el siguiente
    return (int16_t)(findFloor2((uint16_t)(y + dir), x, flipMask, solidBit, angleOut) + 0x10);
}

// ---- FindWall --------------------------------------------------------------------------------------------------

// sub_F584
static int16_t findWall2(uint16_t y, uint16_t x, uint16_t flipMask, int solidBit, uint8_t *angleOut)
{
    uint16_t d4 = findTileFG(x, y);
    uint16_t blk = d4 & 0x3FF;
    if (blk && ((d4 >> solidBit) & 1)) {
        uint8_t idx = g_col.collisionAddr[blk];
        if (idx) {
            *angleOut = g_tables.angles[idx];
            uint16_t d1 = y;
            if (d4 & 0x800) {
                d1 = (uint16_t)~d1;
                *angleOut = flipAngleV(*angleOut);
            }
            if (d4 & 0x400)
                *angleOut = (uint8_t)-*angleOut;
            int16_t h = g_tables.heightMapsRot[idx * 16 + (d1 & 0xF)];
            if ((d4 ^ flipMask) & 0x400)
                h = (int16_t)-h;
            if (h > 0)
                return (int16_t)(0xF - ((x & 0xF) + h));
            if (h < 0 && (int16_t)((x & 0xF) + h) < 0)
                return (int16_t)~(x & 0xF); // loc_F60C
        }
    }
    return (int16_t)(0xF - (x & 0xF)); // loc_F594
}

int16_t findWall(uint16_t y, uint16_t x, int16_t dir, uint16_t flipMask, int solidBit, uint8_t *angleOut)
{
    // sub_F4DC
    uint16_t d4 = findTileFG(x, y);
    uint16_t blk = d4 & 0x3FF;
    if (blk && ((d4 >> solidBit) & 1)) {
        uint8_t idx = g_col.collisionAddr[blk];
        if (idx) {
            *angleOut = g_tables.angles[idx];
            uint16_t d1 = y;
            if (d4 & 0x800) {
                d1 = (uint16_t)~d1;
                *angleOut = flipAngleV(*angleOut);
            }
            if (d4 & 0x400)
                *angleOut = (uint8_t)-*angleOut;
            int16_t h = g_tables.heightMapsRot[idx * 16 + (d1 & 0xF)];
            if ((d4 ^ flipMask) & 0x400)
                h = (int16_t)-h;
            if (h != 0) {
                bool full;
                if (h < 0)
                    full = (int16_t)((x & 0xF) + h) < 0;
                else
                    full = (h == 0x10);
                if (full) // loc_F576
                    return (int16_t)(findWall2(y, (uint16_t)(x - dir), flipMask, solidBit, angleOut) - 0x10);
                if (h > 0)
                    return (int16_t)(0xF - ((x & 0xF) + h));
            }
        }
    }
    // loc_F4EC
    return (int16_t)(findWall2(y, (uint16_t)(x + dir), flipMask, solidBit, angleOut) + 0x10);
}
