#include "world.h"

#include <string.h>

void worldInit(World *w, const Level *lv)
{
    memset(w, 0, sizeof(*w));
    w->lv = lv;
    w->lives = 3;
}

static void giveRing(World *w)
{
    if (w->ringCount >= 999)
        return;
    w->ringCount++;
    if (w->ringCount == 100 || w->ringCount == 200)
        w->lives++; // vida extra a los 100 y 200 anillos
}

// Ids de objeto de AIZ1 ("Object pointers - SK Set 1.asm")
enum { OBJ_PATHSWAP = 2 };

// ---- PathSwap (Obj_PathSwap): al cruzar la linea cambia la capa de colisión de Sonic -------------------------------

static const uint16_t kPathSwapSize[4] = {0x20, 0x40, 0x80, 0x100};

static void pathSwapInit(Obj *o, const Player *p)
{
    // el lado inicial depende de donde esta Sonic al cargarse el objeto
    if (o->sub & 4)
        o->side[0] = (uint16_t)o->y < (uint16_t)playerY(p);
    else
        o->side[0] = (uint16_t)o->x < (uint16_t)playerX(p);
}

static void pathSwapCheck(Obj *o, Player *p)
{
    bool vert = (o->sub & 4) != 0;               // cruce horizontal (sub bit 2 = 1) o vertical
    uint16_t line = vert ? (uint16_t)o->y : (uint16_t)o->x;
    uint16_t pos = vert ? (uint16_t)playerY(p) : (uint16_t)playerX(p);
    uint16_t cross = vert ? (uint16_t)playerX(p) : (uint16_t)playerY(p); // eje a lo largo de la linea
    uint16_t center = vert ? (uint16_t)o->x : (uint16_t)o->y;
    uint16_t half = kPathSwapSize[o->sub & 3];
    bool wasPast = o->side[0] != 0;
    if (!wasPast) {
        if (line > pos)
            return; // todavia no la cruza
        o->side[0] = 1;
    } else {
        if (line <= pos)
            return;
        o->side[0] = 0;
    }
    if ((int16_t)cross < (int16_t)(center - half) || (int16_t)cross >= (int16_t)(center + half))
        return;
    if ((o->sub & 0x80) && (p->status & STATUS_INAIR))
        return;
    int d = (int16_t)(pos - line);
    if (d < 0)
        d = -d;
    if (d >= 0x40)
        return;
    // cruzando "hacia adelante" (0->1) se usan los bits 3 y 5; hacia atras, 4 y 6
    int bitSolid = wasPast ? 4 : 3, bitPrio = wasPast ? 6 : 5;
    if (!(o->flags & 1)) {
        p->topSolidBit = 0xC;
        p->lrbSolidBit = 0xD;
        if (o->sub & (1 << bitSolid)) {
            p->topSolidBit = 0xE;
            p->lrbSolidBit = 0xF;
        }
    }
    p->highPriority = (o->sub & (1 << bitPrio)) != 0;
}

// ---- administrador de objetos --------------------------------------------------------------------------------------

static void objectsLoad(World *w, const Game *g)
{
    const Level *lv = w->lv;
    uint16_t camX = (uint16_t)(g->cam.x - 32), camY = (uint16_t)(g->cam.y - 16);
    uint16_t base = (uint16_t)((camX - 0x80) & 0xFF80), yc = (uint16_t)(camY & 0xFF80);
    // Delete_Sprite_If_Not_In_Range
    for (int i = 0; i < MAX_OBJECTS; i++) {
        Obj *o = &w->objs[i];
        if (!o->used)
            continue;
        if ((uint16_t)(((uint16_t)o->x & 0xFF80) - base) > 0x280) {
            o->used = false;
            w->objLoaded[o->layoutIdx] = 0;
        }
    }
    // Load_Sprites: objetos en la ventana de la camara que aun no estan cargados
    for (int i = 0; i < lv->numObjs && i < 1024; i++) {
        const LevelObj *lo = &lv->objs[i];
        if (w->objLoaded[i] || w->objDestroyed[i])
            continue;
        uint16_t x = lo->x;
        if ((uint16_t)((x & 0xFF80) - base) > 0x280)
            continue;
        uint16_t y = lo->y & 0xFFF;
        if (!(lo->y & 0x8000) && !((int16_t)(y - (yc - 0x80)) >= 0 && (int16_t)(y - (yc + 0x200)) <= 0))
            continue;
        int slot = -1;
        for (int k = 0; k < MAX_OBJECTS; k++)
            if (!w->objs[k].used) { slot = k; break; }
        if (slot < 0)
            return;
        Obj *o = &w->objs[slot];
        memset(o, 0, sizeof(*o));
        o->used = true;
        o->layoutIdx = (uint16_t)i;
        o->type = lo->id;
        o->sub = lo->sub;
        o->x = (int16_t)x;
        o->y = (int16_t)y;
        o->flags = (uint8_t)((lo->y >> 13) & 3);
        w->objLoaded[i] = 1;
        if (o->type == OBJ_PATHSWAP)
            pathSwapInit(o, &g->sonic);
    }
}

static void objectsRun(World *w, Game *g)
{
    for (int i = 0; i < MAX_OBJECTS; i++) {
        Obj *o = &w->objs[i];
        if (!o->used)
            continue;
        switch (o->type) {
        case OBJ_PATHSWAP: pathSwapCheck(o, &g->sonic); break;
        default: break;
        }
    }
}

void worldHook(Game *g, void *ctx)
{
    worldStep((World *)ctx, g);
}

void worldStep(World *w, Game *g)
{
    const Level *lv = w->lv;
    objectsLoad(w, g);
    objectsRun(w, g);
    // ChangeRingFrame: el cuadro de giro cambia cada 8 cuadros
    if ((int8_t)(--w->ringsTimer) < 0) {
        w->ringsTimer = 7;
        w->ringsFrame = (w->ringsFrame + 1) & 3;
    }
    // sub_E994: avance del destello de los anillos recogidos
    int n = lv->numRings < MAX_RINGS ? lv->numRings : MAX_RINGS;
    for (int i = 0; i < n; i++) {
        uint16_t st = w->ringState[i];
        if (st == 0 || st == 0xFFFF)
            continue;
        uint8_t timer = (uint8_t)(st >> 8), frame = (uint8_t)st;
        if (--timer == 0) {
            timer = 6;
            frame++;
            if (frame == 8) {
                w->ringState[i] = 0xFFFF;
                continue;
            }
        }
        w->ringState[i] = (uint16_t)((timer << 8) | frame);
    }
    // Test_Ring_Collisions (sin escudo de rayo): caja de 14 px en X y radio+3 en Y
    const Player *p = &g->sonic;
    int sx = playerX(p), sy = playerY(p), ry = p->yRadius + 3;
    for (int i = 0; i < n; i++) {
        if (w->ringState[i] != 0)
            continue;
        int dx = (int)lv->rings[i][0] - sx, dy = (int)lv->rings[i][1] - sy;
        if (dx >= -14 && dx <= 14 && dy >= -ry && dy <= ry) {
            w->ringState[i] = 0x0604;
            giveRing(w);
        }
    }
}

// CMap_Ring: los 4 cuadros de giro y 4 de destello son las piezas 0..7 del mapeo del anillo
int worldDraw(const World *w, int camX, int camY, DrawCmd *out, int max)
{
    const Level *lv = w->lv;
    int n = 0, cnt = lv->numRings < MAX_RINGS ? lv->numRings : MAX_RINGS;
    for (int i = 0; i < cnt && n < max; i++) {
        int x = lv->rings[i][0], y = lv->rings[i][1];
        if (x < camX - 16)
            continue;
        if (x > camX + 256 + 16)
            break; // ordenados por x
        if (y < camY - 16 || y > camY + 192 + 16 || w->ringState[i] == 0xFFFF)
            continue;
        uint8_t fr = (uint8_t)w->ringState[i];
        out[n++] = (DrawCmd){(int16_t)x, (int16_t)y, SET_RING, fr ? fr : w->ringsFrame, 1, 0, 0};
    }
    return n;
}
