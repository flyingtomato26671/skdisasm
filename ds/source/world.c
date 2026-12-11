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

void worldStep(World *w, Game *g)
{
    const Level *lv = w->lv;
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
