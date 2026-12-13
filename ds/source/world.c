#include "world.h"

#include <string.h>

#include "collision.h"

void worldInit(World *w, const Level *lv)
{
    memset(w, 0, sizeof(*w));
    w->lv = lv;
    w->lives = 3;
    static const uint16_t kOscInit[16][2] = {{0x80, 0}, {0x80, 0}, {0x80, 0}, {0x80, 0}, {0x80, 0}, {0x80, 0}, {0x80, 0},
                                             {0x80, 0}, {0x80, 0}, {0x3848, 0xEE}, {0x2080, 0xB4}, {0x3080, 0x10E},
                                             {0x5080, 0x1C2}, {0x7080, 0x276}, {0x80, 0}, {0x4000, 0xFE}};
    w->oscBits = 0x7D;
    for (int i = 0; i < 16; i++) {
        w->oscVal[i] = kOscInit[i][0];
        w->oscVel[i] = kOscInit[i][1];
    }
}

// OscillateNumDo: (aceleracion, limite) de Osc_Data2
static void oscillate(World *w)
{
    static const uint8_t kOsc[16][2] = {{2, 0x10}, {2, 0x18}, {2, 0x20}, {2, 0x30}, {4, 0x20}, {8, 8}, {8, 0x40}, {4, 0x40},
                                        {2, 0x38}, {2, 0x38}, {2, 0x20}, {3, 0x30}, {5, 0x50}, {7, 0x70}, {2, 0x40}, {2, 0x40}};
    uint16_t bits = w->oscBits;
    for (int j = 0; j < 16; j++) {
        int bit = 15 - j;
        uint8_t d4 = kOsc[j][1];
        if (!((bits >> bit) & 1)) {
            w->oscVel[j] = (uint16_t)(w->oscVel[j] + kOsc[j][0]);
            w->oscVal[j] = (uint16_t)(w->oscVal[j] + w->oscVel[j]);
            if (!(d4 > (w->oscVal[j] >> 8)))
                bits |= (uint16_t)(1 << bit);
        } else {
            w->oscVel[j] = (uint16_t)(w->oscVel[j] - kOsc[j][0]);
            w->oscVal[j] = (uint16_t)(w->oscVal[j] + w->oscVel[j]);
            if (d4 > (w->oscVal[j] >> 8))
                bits &= (uint16_t)~(1 << bit);
        }
    }
    w->oscBits = bits;
}

static void giveRing(World *w)
{
    if (w->ringCount >= 999)
        return;
    w->ringCount++;
    // vida extra a los 100 y 200 anillos (Extra_life_flags, una sola vez cada una)
    if (w->ringCount >= 100 && !(w->extraFlags & 2)) {
        w->extraFlags |= 2;
        w->lives++;
    } else if (w->ringCount >= 200 && !(w->extraFlags & 4)) {
        w->extraFlags |= 4;
        w->lives++;
    }
}

// Ids de objeto de AIZ1 ("Object pointers - SK Set 1.asm")
enum { OBJ_MONITOR = 1, OBJ_PATHSWAP = 2, OBJ_GVINE = 0xC, OBJ_COLLAPSE = 4, OBJ_SPRING = 7, OBJ_SPIKES = 8, OBJ_TWISTED = 0xE, OBJ_ROCK = 5, OBJ_CORK = 0x2A, OBJ_INVISIBLE = 0x28, OBJ_STARPOST = 0x34, OBJ_PLANT = 0x35,
       OBJ_PLATFORM = 0x51 };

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

// ---- colision solida con objetos (SolidObject_cont, SolidObjectTop, MvSonicOnPtfm, RideObject_SetRide) ----------------

typedef struct {
    int d4;       // 0 nada, 1 empuje lateral, -1 aterrizo encima, -2 golpe por debajo
    bool side, bottom, top;
} SolidRes;

static void rideSetRide(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    if ((p->status & STATUS_ONOBJ) && p->ridingObj)
        w->objs[p->ridingObj - 1].standing = 0;
    p->ridingObj = (uint8_t)(1 + (o - w->objs));
    p->angle = 0;
    p->yVel = 0;
    p->groundVel = p->xVel;
    p->status |= STATUS_ONOBJ;
    o->standing = 1;
    if (p->status & STATUS_INAIR) {
        p->status &= (uint8_t)~STATUS_INAIR;
        playerTouchFloor(g);
    }
}

static void clearPush(Obj *o, Player *p)
{
    o->pushing = 0;
    p->status &= (uint8_t)~STATUS_PUSH;
}

static void setPlayerX(Player *p, int v) { p->xPos = (int32_t)(((uint32_t)(uint16_t)v << 16) | (p->xPos & 0xFFFF)); }
static void setPlayerY(Player *p, int v) { p->yPos = (int32_t)(((uint32_t)(uint16_t)v << 16) | (p->yPos & 0xFFFF)); }

// MvSonicOnPtfm: lleva a Sonic con el objeto. d3 = altura, oldX = X del objeto antes de moverse
static void mvSonicOnPtfm(Obj *o, Player *p, int d3, int oldX)
{
    int d0 = (int16_t)(o->y - d3) - p->yRadius;
    setPlayerY(p, d0);
    setPlayerX(p, (int16_t)(playerX(p) - (int16_t)(oldX - o->x)));
}

// Sonic estaba encima: ¿sigue encima? Si no, se cae. Devuelve true si sigue.
static bool stillStanding(Obj *o, Player *p, int d1)
{
    int d0 = (int16_t)(playerX(p) - o->x + d1);
    if ((p->status & STATUS_INAIR) || d0 < 0 || d0 >= d1 * 2) {
        p->status &= (uint8_t)~STATUS_ONOBJ;
        p->status |= STATUS_INAIR;
        o->standing = 0;
        return false;
    }
    return true;
}

// SolidObject_cont. d1 = semiancho (+ radio), d2 = semialto en el aire, d3 = semialto en el suelo
static SolidRes solidCont(World *w, Obj *o, Game *g, int d1, int d2, int d3in)
{
    Player *p = &g->sonic;
    SolidRes r = {0, false, false, false};
    (void)d3in;
    if (p->routine >= PR_DEAD) { // muerto: ya no hay colision con objetos (el original sale si routine >= 6)
        o->standing = 0;
        o->pushing = 0;
        return r;
    }
    int d0 = (int16_t)(playerX(p) - o->x + d1);
    int d3w = d1 * 2;
    int d4, d3;
    if ((uint16_t)d0 > (uint16_t)d3w)
        goto noContact;
    d4 = (int8_t)p->defaultYRadius + d2;
    d3 = (int8_t)p->yRadius;
    d2 += d3;
    d3 = ((int16_t)(playerY(p) - o->y) + 4 + d2) & 0xFFF;
    d4 += d2;
    if ((unsigned)d3 >= (unsigned)d4)
        goto noContact;
    {
        int d5 = d0, dd1 = d1;
        if (!((uint16_t)dd1 >= (uint16_t)d0)) {
            d0 = (int16_t)(d0 - dd1 * 2);
            d5 = (int16_t)-d0;
        }
        dd1 = d3;
        if (!((uint16_t)d2 >= (uint16_t)d3)) {
            d3 = (int16_t)(d3 - 4 - d4);
            dd1 = (int16_t)-d3;
        }
        if ((uint16_t)d5 > (uint16_t)dd1 || (uint16_t)dd1 <= 4)
            goto vertical;
    horizontal:
        if (d0 != 0) {
            bool away = d0 < 0 ? (p->xVel >= 0) : (p->xVel < 0);
            if (!away) {
                p->groundVel = 0;
                p->xVel = 0;
            }
        }
        setPlayerX(p, playerX(p) - d0);
        r.d4 = 1;
        r.side = true;
        if (!(p->status & STATUS_INAIR)) {
            o->pushing = 1;
            p->status |= STATUS_PUSH;
        } else {
            clearPush(o, p);
        }
        return r;
    vertical:
        if (d3 < 0) {
            if (p->status & STATUS_INAIR) {
                p->groundVel = 0;
                goto bump;
            }
            if (p->yVel == 0) {
                int ad = d0 < 0 ? -d0 : d0;
                if (ad < 0x10)
                    goto horizontal;
                playerKill(g); // Kill_Character: aplastado
                r.bottom = true;
                r.d4 = -2;
                return r;
            }
            if (p->yVel > 0)
                goto bumpFlag;
            if (d3 >= 0)
                goto bumpFlag;
        bump:
            setPlayerY(p, playerY(p) - d3);
            p->yVel = 0;
        bumpFlag:
            r.bottom = true;
            r.d4 = -2;
            return r;
        }
        if (d3 < 0x10) {
            // loc_1E154: aterrizar encima
            d3 -= 4;
            int wd = o->widthPx, w2 = wd * 2;
            int rel = (int16_t)(wd + playerX(p) - o->x);
            if (rel < 0 || rel >= w2)
                return r;
            setPlayerY(p, playerY(p) - 1 - d3);
            if (p->yVel < 0)
                return r;
            rideSetRide(w, o, g);
            r.top = true;
            r.d4 = -1;
            return r;
        }
    }
noContact:
    if (o->pushing) {
        if (p->anim != 2 && p->anim != 9) {
            p->anim = 0;
            p->prevAnim = 1;
        }
        clearPush(o, p);
    }
    return r;
}

// SolidObjectFull2_1P
static SolidRes solidFull2(World *w, Obj *o, Game *g, int d1, int d2, int d3)
{
    if (o->standing)
        d2 = d1 * 2; // el original sobrescribe d2 aqui y sigue de largo
    return solidCont(w, o, g, d1, d2, d3);
}

// SolidObjectFull_1P (con el caso "ya estaba encima")
static SolidRes solidFull(World *w, Obj *o, Game *g, int d1, int d2, int d3)
{
    Player *p = &g->sonic;
    if (o->standing) {
        if (stillStanding(o, p, d1))
            mvSonicOnPtfm(o, p, d3, o->xPrev);
        return (SolidRes){0, false, false, false};
    }
    return solidCont(w, o, g, d1, d2, d3);
}

// SolidObjectTop_1P: plataforma que solo se pisa por arriba
static void solidTop(World *w, Obj *o, Game *g, int d1, int d3)
{
    Player *p = &g->sonic;
    if (o->standing) {
        if (stillStanding(o, p, d1))
            mvSonicOnPtfm(o, p, d3, o->xPrev);
        return;
    }
    if (p->yVel < 0 || p->routine >= PR_DEAD)
        return;
    int d0 = (int16_t)(playerX(p) - o->x + d1);
    if (d0 < 0 || d0 >= d1 * 2)
        return;
    int top = (int16_t)(o->y - d3);
    int d2 = playerY(p);
    int dd1 = d2 + (int8_t)p->yRadius + 4;
    int16_t dist = (int16_t)(top - dd1);
    if (dist > 0 || dist < -0x10)
        return;
    setPlayerY(p, d2 + dist + 3);
    rideSetRide(w, o, g);
}

// SolidObjectTopSloped2: parte de arriba con perfil (un byte de altura cada 2 px)
static void solidTopSloped2(World *w, Obj *o, Game *g, int d1, const uint8_t *hm, bool flip)
{
    Player *p = &g->sonic;
    if (o->standing) {
        if (!stillStanding(o, p, d1))
            return;
        if (p->status & STATUS_ONOBJ) { // SolidObjSloped2: sigue el perfil
            int d0 = ((int16_t)(playerX(p) - o->x + d1)) >> 1;
            if (flip)
                d0 = d1 - 1 - d0;
            setPlayerY(p, (int16_t)(o->y - (int8_t)hm[d0]) - p->yRadius);
        }
        return;
    }
    if (p->yVel < 0 || p->routine >= PR_DEAD)
        return;
    int d0 = (int16_t)(playerX(p) - o->x + d1);
    if (d0 < 0 || d0 >= d1 * 2)
        return;
    int hi = flip ? (d1 * 2 - 1 - d0) >> 1 : d0 >> 1;
    int top = (int16_t)(o->y - (int8_t)hm[hi]);
    int d2 = playerY(p);
    int16_t dist = (int16_t)(top - (d2 + (int8_t)p->yRadius + 4));
    if (dist > 0 || dist < -0x10)
        return;
    setPlayerY(p, d2 + dist + 3);
    rideSetRide(w, o, g);
}

// ---- resortes (Obj_Spring_Up / Obj_Spring_Horizontal) -------------------------------------------------------------

enum { SPR_UP, SPR_HORIZ };

static void springSetPath(Player *p, int sub)
{
    int d0 = sub & 0xC;
    if (d0 == 4) { p->topSolidBit = 0xC; p->lrbSolidBit = 0xD; }
    if (d0 == 8) { p->topSolidBit = 0xE; p->lrbSolidBit = 0xF; }
}

static void springLaunchUp(Obj *o, Game *g)
{
    Player *p = &g->sonic;
    o->anim = 1;
    o->prevAnim = 0;
    setPlayerY(p, playerY(p) + 8);
    p->yVel = o->vel;
    p->status |= STATUS_INAIR;
    p->status &= (uint8_t)~STATUS_ONOBJ;
    o->standing = 0;
    p->ridingObj = 0;
    p->jumping = 0;
    p->spinDashFlag = 0;
    p->anim = 0x10;
    if (o->sub & 0x80)
        p->xVel = 0;
    if (o->sub & 1) {
        p->groundVel = 1;
        p->flipAngle = 1;
        p->anim = 0;
        p->flipsRemaining = 0;
        p->flipSpeed = 4;
        if (!(o->sub & 2))
            p->flipsRemaining = 1;
        if (p->status & STATUS_FACING) {
            p->flipAngle = (uint8_t)-p->flipAngle;
            p->groundVel = (int16_t)-p->groundVel;
        }
    }
    springSetPath(p, o->sub);
}

static void springLaunchSide(Obj *o, Game *g)
{
    Player *p = &g->sonic;
    o->anim = 3;
    o->prevAnim = 0;
    p->xVel = o->vel;
    setPlayerX(p, playerX(p) + 8);
    p->status |= STATUS_FACING;
    if (!(o->flags & 1)) {
        p->status &= (uint8_t)~STATUS_FACING;
        setPlayerX(p, playerX(p) - 16);
        p->xVel = (int16_t)-p->xVel;
    }
    p->moveLock = 0xF;
    p->groundVel = p->xVel;
    if (!(p->status & STATUS_ROLL))
        p->anim = 0;
    if (o->sub & 0x80)
        p->yVel = 0;
    if (o->sub & 1) {
        p->groundVel = 1;
        p->flipAngle = 1;
        p->anim = 0;
        p->flipsRemaining = 1;
        p->flipSpeed = 8;
        if (!(o->sub & 2))
            p->flipsRemaining = 3;
        if (p->status & STATUS_FACING) {
            p->flipAngle = (uint8_t)-p->flipAngle;
            p->groundVel = (int16_t)-p->groundVel;
        }
    }
    springSetPath(p, o->sub);
    o->pushing = 0;
    // Sonic sale disparado: ya no esta apoyado en el resorte (si no, la colision con el terreno se ignora)
    if (o->standing)
        p->status |= STATUS_INAIR; // estaba encima: cae como en stillStanding
    o->standing = 0;
    p->ridingObj = 0;
    p->status &= (uint8_t)~(STATUS_PUSH | STATUS_ONOBJ);
    p->doubleJumpFlag = 0;
}

// Ani_Spring: guion de cada animacion (retardo, cuadros..., destino)
static void springAnimate(Obj *o, bool horiz)
{
    static const uint8_t kAniV[2][12] = {{0xF, 0, 0xFF}, {0, 1, 0, 0, 2, 2, 2, 2, 2, 2, 0xFD, 0}};
    static const uint8_t kAniH[2][12] = {{0xF, 3, 0xFF}, {0, 4, 3, 3, 5, 5, 5, 5, 5, 5, 0xFD, 2}};
    int base = horiz ? 2 : 0;
    if (o->anim != o->prevAnim) {
        o->prevAnim = o->anim;
        o->animFrame = 0;
        o->animTimer = 0;
    }
    const uint8_t *s = (horiz ? kAniH : kAniV)[(o->anim - base) & 1];
    if (o->animTimer-- != 0)
        return;
    o->animTimer = s[0];
    uint8_t f = s[1 + o->animFrame];
    if (f == 0xFF) { // repetir desde el principio
        o->animFrame = 0;
        f = s[1];
    } else if (f == 0xFD) { // pasar a otra animacion
        o->anim = s[2 + o->animFrame];
        o->prevAnim = o->anim;
        o->animFrame = 0;
        o->animTimer = 0;
        return;
    }
    o->frame = f;
    o->animFrame++;
}

static void springRun(World *w, Obj *o, Game *g, int kind)
{
    Player *p = &g->sonic;
    if (kind == SPR_UP) {
        SolidRes r = solidFull2(w, o, g, 0x1B, 8, 0x10);
        (void)r;
        if (o->standing)
            springLaunchUp(o, g);
        springAnimate(o, false);
    } else {
        SolidRes r = solidFull2(w, o, g, 0x13, 0xE, 0xF);
        if (r.side) {
            int flip = o->flags & 1;
            if (o->x >= playerX(p))
                flip ^= 1; // jugador a la izquierda
            if (!(flip & 1))
                springLaunchSide(o, g);
        }
        // sub_2326C: correr hacia el resorte tambien lo activa
        if (o->anim != 3) {
            int x0 = o->x, x1 = o->x + 0x28;
            if (o->flags & 1) {
                x1 = o->x;
                x0 = o->x - 0x28;
            }
            int gv = p->groundVel;
            if (o->flags & 1)
                gv = -gv;
            if (!(p->status & STATUS_INAIR) && gv >= 0 && playerX(p) >= x0 && playerX(p) < x1 &&
                playerY(p) >= o->y - 0x18 && playerY(p) < o->y + 0x18)
                springLaunchSide(o, g);
        }
        springAnimate(o, true);
    }
}

static void hurtPlayer(World *w, Game *g, int srcX);

// ---- bloque invisible (Obj_InvisibleBlock) y roca rompible (Obj_AIZLRZEMZRock) -------------------------------

static void invisibleRun(World *w, Obj *o, Game *g)
{
    int d2 = o->heightPx;
    solidFull2(w, o, g, o->widthPx + 0xB, d2, d2 + 1);
}

static const int8_t kRockPos[3][8][2] = {
    {{-8, -0x18}, {0xB, -0x1C}, {-4, -0xC}, {0xC, -4}, {-0xC, 4}, {4, 0xC}, {-0xC, 0x1C}, {0xC, 0x1C}},
    {{-4, -0xC}, {0xB, -0xC}, {-4, -4}, {-0xC, 0xC}, {0xC, 0xC}},
    {{-4, -4}, {0xC, -4}, {-0xC, 4}, {0xC, 4}}};
static const uint8_t kRockCount[3] = {8, 5, 4};
static const int16_t kRockVelL[8][2] = {{-0x300, -0x300}, {-0x2C0, -0x280}, {-0x2C0, -0x280}, {-0x280, -0x200},
                                        {-0x280, -0x180}, {-0x240, -0x180}, {-0x240, -0x100}, {-0x200, -0x100}};
static const int16_t kRockVelR[8][2] = {{0x2C0, -0x280}, {0x300, -0x300}, {0x280, -0x200}, {0x2C0, -0x280},
                                        {0x240, -0x180}, {0x280, -0x180}, {0x200, -0x100}, {0x240, -0x100}};
static const int16_t kRockVelUp[3][8][2] = { // off_202E4: salida hacia arriba al romperse desde encima
    {{-0x300, -0x300}, {-0x2C0, -0x280}, {-0x2C0, -0x280}, {-0x280, -0x200}, {-0x280, -0x180}, {-0x240, -0x180}, {-0x240, -0x100}, {-0x200, -0x100}},
    {{-0x200, -0x200}, {0x200, -0x200}, {-0x100, -0x1E0}, {-0x1B0, -0x1C0}, {0x1C0, -0x1C0}},
    {{-0x100, -0x200}, {0x100, -0x1E0}, {-0x1B0, -0x1C0}, {0x1C0, -0x1C0}}};

// sub_2013A: trozos con sus velocidades; la roca desaparece y no vuelve
static void rockBreak(World *w, Obj *o, const int16_t (*vel)[2])
{
    int fr = o->frame > 2 ? 2 : o->frame;
    int d6 = 3;
    for (int i = 0, k = 0; i < kRockCount[fr]; i++) {
        while (k < MAX_DEBRIS && w->debris[k].used)
            k++;
        if (k >= MAX_DEBRIS)
            break;
        Debris *d = &w->debris[k];
        d->used = true;
        d->x = (int32_t)((uint32_t)(uint16_t)(o->x + kRockPos[fr][i][0]) << 16);
        d->y = (int32_t)((uint32_t)(uint16_t)(o->y + kRockPos[fr][i][1]) << 16);
        d->xVel = vel[i][0];
        d->yVel = vel[i][1];
        d->frame = (uint8_t)d6;
        d->timer = 0;
        d->set = SET_ROCK;
        d->pal = 1;
        d->spin = true;
        if (++d6 >= 7)
            d6 = 3;
    }
    o->used = false;
    w->objLoaded[o->layoutIdx] = 0;
    w->objDestroyed[o->layoutIdx] = 1;
}

static void rockRun(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    int16_t xv = p->xVel;
    uint8_t anim = p->anim;
    solidFull(w, o, g, o->widthPx + 0xB, o->heightPx, o->heightPx + 1);
    if (o->sub & 4) { // se rompe de lado: Sonic empujandola rodando a buena velocidad
        if (o->pushing && anim == 2 && (xv >= 0x480 || xv <= -0x480)) {
            o->pushing = 0;
            p->status &= (uint8_t)~STATUS_PUSH;
            if (o->standing) {
                p->status |= STATUS_INAIR;
                p->status &= (uint8_t)~STATUS_ONOBJ;
            }
            p->xVel = xv;
            setPlayerX(p, playerX(p) + 4);
            const int16_t(*vel)[2] = kRockVelL;
            if (o->x >= playerX(p)) {
                setPlayerX(p, playerX(p) - 8);
                vel = kRockVelR;
            }
            p->groundVel = p->xVel;
            p->status &= (uint8_t)~STATUS_PUSH;
            rockBreak(w, o, vel);
        }
    } else if ((o->sub & 1) && o->standing && anim == 2) {
        // se rompe al caer sobre ella rodando: Sonic rebota hacia arriba
        p->status |= STATUS_ROLL | STATUS_INAIR;
        p->status &= (uint8_t)~STATUS_ONOBJ;
        p->yRadius = 0xE;
        p->xRadius = 7;
        p->anim = 2;
        p->yVel = -0x300;
        p->ridingObj = 0;
        o->standing = 0;
        rockBreak(w, o, kRockVelUp[o->frame > 2 ? 2 : o->frame]);
    }
}

// ---- suelo de corcho (Obj_CorkFloor, subtipo != 0): se rompe al caer rodando encima ------------------------------

static const int16_t kCorkVel[12][2] = {{-0x100, -0x200}, {0x100, -0x200}, {-0xE0, -0x1C0}, {0xE0, -0x1C0}, {-0xC0, -0x180}, {0xC0, -0x180},
                                        {-0xA0, -0x140}, {0xA0, -0x140}, {-0x80, -0x100}, {0x80, -0x100}, {-0x60, -0xC0}, {0x60, -0xC0}};

static void corkRun(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    uint8_t anim = p->anim;
    solidFull(w, o, g, o->widthPx + 0xB, o->heightPx, o->heightPx + 1);
    if (!o->standing || anim != 2)
        return;
    p->status |= STATUS_ROLL | STATUS_INAIR;
    p->status &= (uint8_t)~STATUS_ONOBJ;
    p->yRadius = 0xE;
    p->xRadius = 7;
    p->anim = 2;
    p->yVel = -0x300;
    p->ridingObj = 0;
    o->standing = 0;
    // BreakObjectToPieces: una pieza por cada trozo del cuadro roto (cuadros 2..13 del set)
    for (int i = 0, k = 0; i < 12; i++) {
        while (k < MAX_DEBRIS && w->debris[k].used)
            k++;
        if (k >= MAX_DEBRIS)
            break;
        Debris *d = &w->debris[k];
        *d = (Debris){true, (int32_t)((uint32_t)(uint16_t)o->x << 16), (int32_t)((uint32_t)(uint16_t)o->y << 16),
                      kCorkVel[i][0], kCorkVel[i][1], (uint8_t)(2 + i), 0, SET_CORK, 2, false};
    }
    o->used = false;
    w->objLoaded[o->layoutIdx] = 0;
    w->objDestroyed[o->layoutIdx] = 1;
}

// ---- rampa retorcida (Obj_TwistedRamp): lanza a Sonic si pasa corriendo rapido ------------------------------------

static void twistedRun(Obj *o, Game *g)
{
    Player *p = &g->sonic;
    if (p->status & STATUS_INAIR)
        return;
    int d0 = playerX(p) + 0x10 - o->x;
    if (d0 < 0 || d0 >= 0x20)
        return;
    int dy = playerY(p) - o->y;
    if (dy < -0x14 || dy > 0x20 || p->routine != PR_NORMAL)
        return;
    if (!(o->flags & 1)) {
        if (p->xVel < 0x400)
            return;
        p->xVel = (int16_t)(p->xVel + 0x400);
    } else {
        if (p->xVel > -0x400)
            return;
        p->xVel = (int16_t)(p->xVel - 0x400);
    }
    p->yVel = -0x700;
    p->status |= STATUS_INAIR;
    p->groundVel = 1;
    p->flipAngle = 1;
    p->anim = 0;
    p->flipsRemaining = 0;
    p->flipSpeed = 4;
    p->flipType = 5;
}

static void debrisStep(World *w, const Game *g)
{
    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris *d = &w->debris[i];
        if (!d->used)
            continue;
        if (d->spin && d->timer-- == 0) {
            d->timer = 2;
            if (++d->frame >= 7)
                d->frame = 3;
        }
        d->x += (int32_t)d->xVel << 8;
        d->y += (int32_t)d->yVel << 8;
        d->yVel += 0x18;
        int y = (int16_t)(d->y >> 16), x = (int16_t)(d->x >> 16);
        if (y > g->cam.y + 192 + 32 || x < g->cam.x - 64 || x > g->cam.x + 320)
            d->used = false;
    }
}

// ---- monitores (Obj_Monitor) ---------------------------------------------------------------------------------------

static void monitorBreak(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    p->yVel = (int16_t)-p->yVel;
    if (o->standing || o->pushing) { // Obj_MonitorBreak: que Sonic no camine en el aire
        p->status &= (uint8_t)~(STATUS_ONOBJ | STATUS_PUSH);
        p->status |= STATUS_INAIR;
        p->ridingObj = 0;
    }
    o->standing = o->pushing = 0;
    o->routine = 2;
    o->animFrame = 0;
    o->animTimer = 0;
    w->objBroken[o->layoutIdx] = 1;
    for (int i = 0; i < MAX_ICONS; i++)
        if (!w->icon[i].used) {
            w->icon[i] = (Icon){true, false, o->sub, 0, o->x, (int32_t)((uint32_t)(uint16_t)o->y << 16), -0x300};
            break;
        }
}

static void monitorRun(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    if (o->routine == 2) { // rota: cuadros 0, 1, $B
        static const uint8_t kBroken[3] = {0, 1, 0xB};
        if (o->animFrame < 2 && o->animTimer-- == 0) {
            o->animTimer = 2;
            o->animFrame++;
        }
        o->frame = kBroken[o->animFrame];
        return;
    }
    if (o->standing || p->anim != 2)
        solidFull(w, o, g, 0x19, 0x10, 0x11);
    // animacion (Ani_Monitor): 0, icono, icono, 1, icono, icono; el tipo 0 solo parpadea 0, 1
    if (o->animTimer-- == 0) {
        o->animTimer = 1;
        o->animFrame = (uint8_t)((o->animFrame + 1) % 6);
    }
    int n = o->sub;
    if (n == 0) {
        o->frame = (uint8_t)(o->animFrame & 1);
    } else {
        int k = o->animFrame % 6;
        o->frame = (uint8_t)(k == 0 ? 0 : (k == 3 ? 1 : n + 1));
    }
    // Touch_Monitor: se rompe si Sonic lo toca rodando (o saltando)
    if (p->routine == PR_NORMAL && p->anim == 2) {
        int dx = playerX(p) - o->x, dy = playerY(p) - o->y, h = (int)p->yRadius - 3;
        if (dx >= -24 && dx <= 24 && dy >= -(h + 16) && dy <= h + 16)
            monitorBreak(w, o, g);
    }
}

// Premios de Monitor_Give_*
static void iconGive(World *w, Game *g, int kind)
{
    Player *p = &g->sonic;
    switch (kind) {
    case 1: w->lives++; break;
    case 3: // 10 anillos
        for (int i = 0; i < 10; i++)
            giveRing(w);
        break;
    case 4: // zapatillas
        w->shoesTimer = 20 * 60;
        p->maxSpeed = 0xC00;
        p->acceleration = 0x18;
        p->deceleration = 0x80;
        break;
    case 5: case 6: case 7: w->shield = (uint8_t)(kind - 4); break;
    case 8: w->invTimer = 20 * 60; break;
    case 9: // Super Sonic: sin esmeraldas solo da los 50 anillos
        for (int i = 0; i < 50; i++)
            giveRing(w);
        break;
    default: // Eggman (0 y 2)
        p->yPos -= (int32_t)p->yVel << 8;
        hurtPlayer(w, g, playerX(p));
        break;
    }
}

static void iconsStep(World *w, Game *g)
{
    for (int i = 0; i < MAX_ICONS; i++) {
        Icon *ic = &w->icon[i];
        if (!ic->used)
            continue;
        if (!ic->given) {
            if (ic->yVel < 0) {
                ic->y += (int32_t)ic->yVel << 8;
                ic->yVel += 0x18;
            } else {
                ic->given = true;
                ic->timer = 29;
                iconGive(w, g, ic->kind);
            }
        } else if (ic->timer-- == 0) {
            ic->used = false;
        }
    }
}

// ---- plataforma flotante (Obj_FloatingPlatform) ---------------------------------------------------------------------

static void platformRun(World *w, Obj *o, Game *g)
{
    int old = o->x;
    int idx = o->sub & 0xF;
    int d0, d1;
    switch (idx) {
    case 1: case 2: case 3: case 4: {
        bool horiz = idx <= 2;
        bool big = (idx == 2 || idx == 4);
        d1 = big ? 128 : 64;
        d0 = (w->oscVal[big ? 7 : 2] >> 8) & 0xFF;
        if (o->flags & 1)
            d0 = d1 - d0;
        if (horiz)
            o->x = (int16_t)(o->bx + d0);
        else
            o->y = (int16_t)(o->by - d0);
        break;
    }
    default: { // estacionaria: se hunde un poco al pisarla
        if (o->standing) {
            if (o->aux[0] != 0x40)
                o->aux[0] += 4;
        } else if (o->aux[0]) {
            o->aux[0] -= 4;
        }
        int16_t s, cc;
        getSineCosine(o->aux[0], &s, &cc);
        o->y = (int16_t)(o->by + (s >> 6));
        break;
    }
    }
    o->xPrev = (int16_t)old;
    int cx = g->cam.x - 32;
    if (o->x > cx - 0x30 && o->x < cx + 320 + 0x30) // en pantalla (render_flags bit 7)
        solidTop(w, o, g, o->widthPx, o->heightPx + 1);
    else if (o->standing)
        o->standing = 0;
}

// ---- plataforma que se rompe (Obj_CollapsingPlatform, AIZ) ---------------------------------------------------------

static const uint8_t kCollapseTimers[30] = {0x30, 0x2C, 0x28, 0x24, 0x20, 0x1C, 0x2E, 0x2A, 0x26, 0x22, 0x1E, 0x1A, 0x2C, 0x28, 0x24,
                                            0x20, 0x1C, 0x18, 0x2A, 0x26, 0x22, 0x1E, 0x1A, 0x16, 0x28, 0x24, 0x20, 0x1C, 0x18, 0x14};
static const uint8_t kCollapseHeights[64] = {
    0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F,
    0x1F, 0x1F, 0x1E, 0x1E, 0x1D, 0x1D, 0x1C, 0x1C, 0x1B, 0x1B, 0x1A, 0x1A, 0x19, 0x19, 0x18, 0x18, 0x17, 0x17, 0x16, 0x16,
    0x15, 0x15, 0x14, 0x14, 0x13, 0x13, 0x12, 0x12, 0x11, 0x11, 0x10, 0x10, 0x0F, 0x0F, 0x0E, 0x0E, 0x0E, 0x0E, 0x0E, 0x0E,
    0x0E, 0x0E, 0x0E, 0x0E};
#define COLLAPSE_PIECES 24
#define COLLAPSE_FRAG_FRAME 4 // primer cuadro de fragmentos en el set

static void collapseRun(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    if (o->routine == 0) {
        if (o->aux[0]) { // loc_20594
            if (o->wait == 0) { // ObjPlatformCollapse_CreateFragments
                for (int i = 0, k = 0; i < COLLAPSE_PIECES; i++) {
                    while (k < MAX_FRAGS && w->frag[k].used)
                        k++;
                    if (k >= MAX_FRAGS)
                        break;
                    Frag *f = &w->frag[k];
                    memset(f, 0, sizeof(*f));
                    f->used = true;
                    f->flip = (uint8_t)(o->flags & 1);
                    f->x = o->x;
                    f->y = (int32_t)((uint32_t)(uint16_t)o->y << 16);
                    f->piece = (uint8_t)i;
                    f->timer = kCollapseTimers[i];
                }
                o->routine = 2;
                o->wait = kCollapseTimers[0];
            } else {
                o->wait--;
            }
        }
        if (o->routine == 0 && o->standing)
            o->aux[0] = 1;
    }
    solidTopSloped2(w, o, g, o->widthPx, kCollapseHeights, o->flags & 1);
    if (o->routine == 2 && --o->wait == 0) { // sub_205FC: suelta a Sonic y se acaba
        if (o->standing) {
            p->status &= (uint8_t)~(STATUS_ONOBJ | STATUS_PUSH);
            p->status |= STATUS_INAIR;
            p->prevAnim = 1;
            p->ridingObj = 0;
        }
        o->used = false;
        w->objLoaded[o->layoutIdx] = 0;
        w->objDestroyed[o->layoutIdx] = 1; // no vuelve a aparecer
    }
}

static void fragsStep(World *w, const Game *g)
{
    for (int i = 0; i < MAX_FRAGS; i++) {
        Frag *f = &w->frag[i];
        if (!f->used)
            continue;
        if (!f->falling) {
            if (--f->timer == 0)
                f->falling = true;
        } else {
            f->y += (int32_t)f->yVel << 8;
            f->yVel += 0x38;
            if ((int16_t)(f->y >> 16) > g->cam.y + 192 + 48)
                f->used = false;
        }
        int dx = f->x - g->cam.x;
        if (dx < -400 || dx > 656)
            f->used = false;
    }
}

// ---- poste de control (Obj_StarPost) ----------------------------------------------------------------------------

static void starpostRun(World *w, Obj *o, Game *g)
{
    const Player *p = &g->sonic;
    int sub = o->sub & 0x7F, last = w->cp.lastPost & 0x7F;
    if (o->routine == 0) { // init: ya activado antes -> destellos
        o->routine = 2;
        if (last >= sub && w->cp.lastPost)
            o->anim = 2;
    }
    if (o->routine == 2) {
        if (last >= sub && w->cp.lastPost) {
            if (o->anim == 0)
                o->anim = 2;
        } else if (p->routine == PR_NORMAL || p->routine == PR_HURT) {
            int dx = (int16_t)(playerX(p) - o->x + 8), dy = (int16_t)(playerY(p) - o->y + 0x40);
            if ((uint16_t)dx < 0x10 && (uint16_t)dy < 0x68) {
                for (int k = 0; k < 2; k++)
                    if (!w->ball[k].used) {
                        w->ball[k] = (StarBall){true, o->x, (int16_t)(o->y - 0x14), 0, 0x20, o->layoutIdx};
                        break;
                    }
                o->anim = 1;
                o->routine = 4;
                w->cp = (Checkpoint){(uint8_t)o->sub, o->x, o->y, g->cam.x, g->cam.y, g->cam.resizeRoutine};
            }
        }
    }
    // Ani_Starpost
    switch (o->anim) {
    case 0: o->frame = 0; break;
    case 1: o->frame = 1; break;
    default:
        if (o->animTimer-- == 0) {
            o->animTimer = 3;
            o->animFrame ^= 1;
        }
        o->frame = o->animFrame ? 4 : 0;
        break;
    }
}

static void ballsStep(World *w)
{
    for (int k = 0; k < 2; k++) {
        StarBall *b = &w->ball[k];
        if (!b->used)
            continue;
        if (--b->timer < 0) {
            b->used = false;
            for (int i = 0; i < MAX_OBJECTS; i++)
                if (w->objs[i].used && w->objs[i].type == OBJ_STARPOST && w->objs[i].layoutIdx == b->layoutIdx) {
                    w->objs[i].anim = 2;
                    w->objs[i].frame = 0;
                }
            continue;
        }
        b->angle = (uint8_t)(b->angle - 0x10);
    }
}

void worldRestoreCheckpoint(World *w, Game *g, const Checkpoint *cp)
{
    w->cp = *cp;
    if (cp->lastPost)
        gameRestoreCheckpoint(g, cp->x, cp->y, cp->camX, cp->camY, cp->resize);
}

// ---- golpes ------------------------------------------------------------------------------------------------------

// Obj_Bouncing_Ring (init): hasta 32 anillos salen en circulos de angulo creciente, en pares simetricos
static void spillRings(World *w, const Game *g)
{
    const Player *p = &g->sonic;
    int n = w->ringCount > MAX_SPILL ? MAX_SPILL : w->ringCount;
    uint16_t d4 = 0x288;
    int16_t d2 = 0, d3 = 0;
    memset(w->spill, 0, sizeof(w->spill));
    for (int i = 0; i < n; i++) {
        if ((int16_t)d4 >= 0) {
            int16_t s, c;
            getSineCosine((uint8_t)d4, &s, &c);
            int sh = d4 >> 8;
            d2 = (int16_t)((uint16_t)s << sh);
            d3 = (int16_t)((uint16_t)c << sh);
            uint16_t lo = (uint16_t)((d4 & 0xFF) + 0x10);
            d4 = (uint16_t)((d4 & 0xFF00) | (lo & 0xFF));
            if (lo > 0xFF) {
                bool borrow = d4 < 0x80;
                d4 = (uint16_t)(d4 - 0x80);
                if (borrow)
                    d4 = 0x288;
            }
        }
        SpillRing *r = &w->spill[i];
        r->used = true;
        r->routine = 2;
        r->x = (int32_t)((uint32_t)(uint16_t)playerX(p) << 16);
        r->y = (int32_t)((uint32_t)(uint16_t)playerY(p) << 16);
        r->xVel = d2;
        r->yVel = d3;
        d2 = (int16_t)-d2;
        d4 = (uint16_t)-(int16_t)d4;
    }
    w->spillCounter = 0xFF;
}

// Un cuadro de un anillo disparado (loc_1A75C)
static void spillRingStep(World *w, SpillRing *r, int idx, Game *g)
{
    if (r->routine == 6) { // Ani_RingSparkle: 5, 4,5,6,7, fin
        if (r->timer-- == 0) {
            r->timer = 5;
            if (++r->sparkle > 3) {
                r->used = false;
                return;
            }
            r->frame = (uint8_t)(4 + r->sparkle);
        }
        return;
    }
    r->frame = w->spillFrame;
    r->x += (int32_t)r->xVel << 8;
    r->y += (int32_t)r->yVel << 8;
    r->yVel += 0x18;
    int ry = (int16_t)(r->y >> 16), rx = (int16_t)(r->x >> 16);
    const Camera *cam = &g->cam;
    if (r->yVel >= 0) {
        if (((w->tick + idx) & 7) == 0) {
            if (rx >= cam->x - 32 && rx < cam->x + 288 && ry >= cam->y - 16 && ry < cam->y + 208) { // en pantalla (MD)
                g_col.collisionAddr = g_col.level->colPrimary;
                int16_t d1 = findFloor((uint16_t)(ry + 8), (uint16_t)rx, 0x10, 0, 0xC, &g_col.primaryAngle);
                if (d1 < 0) {
                    r->y += (int32_t)d1 << 16;
                    r->yVel = (int16_t)-(r->yVel - (r->yVel >> 2));
                }
            }
            if (w->spillCounter == 0 || ry > cam->mdMaxY + 0xE0) {
                r->used = false;
                return;
            }
        }
    }
    // Touch_Process: caja de 6 px contra la de Sonic (solo si esta en control normal)
    const Player *p = &g->sonic;
    if (p->routine == PR_NORMAL) {
        int h = (int)p->yRadius - 3;
        int dx = rx - playerX(p), dy = ry - playerY(p);
        if (dx >= -14 && dx <= 14 && dy >= -(h + 6) && dy <= h + 6) {
            r->routine = 6;
            r->timer = 0;
            r->sparkle = 0;
            r->frame = 4;
            r->timer = 5;
            giveRing(w);
        }
    }
}

// HurtCharacter: con anillos los pierde y rebota; sin ellos muere
static void hurtPlayer(World *w, Game *g, int srcX)
{
    Player *p = &g->sonic;
    if (p->invuln || p->routine != PR_NORMAL || w->invTimer)
        return;
    if (w->shield) { // el escudo absorbe el golpe
        w->shield = 0;
        playerHurt(g, srcX);
    } else if (w->ringCount > 0) {
        spillRings(w, g);
        w->ringCount = 0;
        w->extraFlags = 0;
        playerHurt(g, srcX);
    } else {
        playerKill(g);
    }
}

// sub_24280: pinchos
static void spikeHurt(World *w, Obj *o, Game *g)
{
    Player *p = &g->sonic;
    if (p->invuln || p->routine != PR_NORMAL || w->invTimer)
        return;
    p->yPos -= (int32_t)p->yVel << 8; // deshace el ultimo movimiento vertical
    hurtPlayer(w, g, o->x);
}

// Obj_Spikes. sub: tipo de movimiento ((subtipo & F) * 2). aux[1]: 0 arriba, 1 abajo, 2 de lado
static void spikesRun(World *w, Obj *o, Game *g)
{
    o->xPrev = o->x;
    if (o->sub == 2 || o->sub == 4) { // sub_242F6: salen y entran con una pausa de 60 cuadros
        if (o->wait) {
            o->wait--;
        } else if (o->retract) {
            if (o->off < 0x800) {
                o->off = 0;
                o->retract = 0;
                o->wait = 60;
            } else {
                o->off -= 0x800;
            }
        } else {
            o->off += 0x800;
            if (o->off >= 0x2000) {
                o->off = 0x2000;
                o->retract = 1;
                o->wait = 60;
            }
        }
        if (o->sub == 2)
            o->y = (int16_t)(o->by + (o->off >> 8));
        else
            o->x = (int16_t)(o->bx + (o->off >> 8));
    }
    int d1 = o->widthPx + 0xB, d2 = o->heightPx, d3 = o->heightPx + 1;
    SolidRes r = solidFull(w, o, g, d1, d2, d3);
    bool hit;
    if (o->aux[1] == 0)
        hit = o->standing;     // hacia arriba: Sonic encima
    else if (o->aux[1] == 1)
        hit = r.bottom;        // hacia abajo: golpe por debajo
    else
        hit = r.side;          // de lado
    if (hit)
        spikeHurt(w, o, g);
    if (o->aux[1] == 2)
        o->pushing = 0;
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
        o->xPrev = o->x;
        if (o->type == OBJ_PATHSWAP)
            pathSwapInit(o, &g->sonic);
        if (o->type == OBJ_SPIKES) {
            static const uint8_t kSize[8][2] = {{0x10, 0x10}, {0x20, 0x10}, {0x30, 0x10}, {0x40, 0x10},
                                                {0x10, 0x10}, {0x10, 0x20}, {0x10, 0x30}, {0x10, 0x40}};
            int idx = (o->sub >> 4) & 7;
            o->widthPx = kSize[idx][0];
            o->heightPx = kSize[idx][1];
            o->frame = (uint8_t)idx;
            o->aux[1] = idx >= 4 ? 2 : ((o->flags & 2) ? 1 : 0);
            o->bx = o->x;
            o->by = o->y;
            o->sub = (uint8_t)((o->sub & 0xF) * 2);
        }
        if (o->type == OBJ_MONITOR && w->objBroken[i]) {
            o->routine = 2;
            o->animFrame = 2;
        }
        if (o->type == OBJ_INVISIBLE) {
            o->widthPx = (uint8_t)(((o->sub & 0xF0) + 0x10) >> 1);
            o->heightPx = (uint8_t)(((o->sub & 0xF) + 1) * 8);
        }
        if (o->type == OBJ_CORK) {
            o->widthPx = 0x10;
            o->heightPx = 0x28;
        }
        if (o->type == OBJ_ROCK) {
            static const uint8_t kDim[6][2] = {{0x18, 0x27}, {0x18, 0x17}, {0x18, 0xF}, {0xE, 0xF}, {0x10, 0x28}, {0x28, 0x10}};
            int fr = (o->sub >> 4) & 7;
            o->frame = (uint8_t)(fr > 2 ? 2 : fr);
            o->widthPx = kDim[fr > 5 ? 5 : fr][0];
            o->heightPx = kDim[fr > 5 ? 5 : fr][1];
        }
        if (o->type == OBJ_GVINE) {
            int n = o->sub & 0xF;
            o->hx = o->bx = o->x; // $42/$44: posicion anterior del asa (se usa al soltarse)
            o->hy = o->by = (int16_t)(o->y + 0x10 * n);
        }
        if (o->type == OBJ_PLATFORM) {
            o->widthPx = 0x20; // byte_254FA: AIZ solo usa esta fila
            o->heightPx = 0x14;
            o->bx = o->x;
            o->by = o->y;
        }
        if (o->type == OBJ_COLLAPSE) {
            o->widthPx = 0x3C;
            o->wait = 7;
            o->frame = (uint8_t)(o->sub & 1);
        }
        if (o->type == OBJ_PLANT) {
            o->bx = o->x;
            o->by = o->y;
            o->frame = (uint8_t)(o->sub & 0xF);
        }
        if (o->type == OBJ_SPRING) {
            o->vel = (o->sub & 2) ? -0xA00 : -0x1000;
            if (((o->sub >> 3) & 0xE) == 2) { // horizontal
                o->aux[0] = 1;
                o->widthPx = 8;
                o->anim = 2;
                o->frame = 3;
            } else {
                o->widthPx = 0x10;
            }
        }
    }
}

// ---- enredadera gigante (Obj_AIZGiantRideVine): base, un segmento que se balancea y una cadena que termina en el asa ----

typedef struct {
    int16_t x, y;
    uint16_t ang;   // angle del segmento (word); el byte alto es el angulo real
} VineSeg;

// calcula todos los segmentos (0 = el que se balancea en la base, n = el asa); devuelve n
static int vineChain(const World *w, const Obj *o, VineSeg *s)
{
    int n = o->sub & 0xF;
    int16_t sn, cs;
    getSineCosine((uint8_t)((w->vineAngle >> 8) + (o->sub & 0xF0)), &sn, &cs);
    int16_t a = (int16_t)(sn * 0x2C);
    int16_t step = (int16_t)(a >> 3);
    s[0] = (VineSeg){o->x, o->y, (uint16_t)a};
    for (int k = 1; k <= n; k++) {
        getSineCosine((uint8_t)(((s[k - 1].ang >> 8) + 4) & 0xF8), &sn, &cs);
        s[k].x = (int16_t)(s[k - 1].x + ((8 - sn) >> 4));
        s[k].y = (int16_t)(s[k - 1].y + ((cs + 8) >> 4));
        s[k].ang = (uint16_t)(s[k - 1].ang + step);
    }
    return n;
}

static void vineRun(Obj *o, Game *g, const World *w)
{
    static const uint8_t kHang[16] = {0x91, 0x91, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x92, 0x92, 0x92, 0x92, 0x92, 0x92, 0x91, 0x91};
    VineSeg s[16];
    int n = vineChain(w, o, s);
    if (n < 1)
        return;
    Player *p = &g->sonic;
    int16_t ox = o->hx, oy = o->hy;
    int16_t hx = s[n].x, hy = s[n].y;
    o->hx = hx;
    o->hy = hy;
    if (hx != ox) o->bx = ox;
    if (hy != oy) o->by = oy;
    // aux[0]: Sonic esta agarrado ($32), aux[1]: cuadros de espera despues de soltarse ($34)
    if (o->aux[0]) {
        if (p->routine != PR_NORMAL) { // herido o muerto: lo suelta sin impulso
            p->objectControl = 0;
            o->aux[0] = 0;
            o->aux[1] = 0x3C;
            return;
        }
        if (g->held & BTN_ABC) { // salto desde la enredadera: lleva la velocidad del asa
            p->objectControl = 0;
            o->aux[0] = 0;
            p->xVel = (int16_t)((int16_t)(hx - o->bx) * 128);
            p->yVel = (int16_t)((int16_t)(hy - o->by) * 128);
            o->aux[1] = 0x3C;
            if (g->held & BTN_LEFT) p->xVel = -0x200;
            if (g->held & BTN_RIGHT) p->xVel = 0x200;
            p->yVel = (int16_t)(p->yVel - 0x380);
            p->status |= STATUS_INAIR | STATUS_ROLL;
            p->jumping = 1;
            p->yRadius = 0xE;
            p->xRadius = 7;
            p->anim = 2;
            return;
        }
        // Sonic cuelga del asa; el cuadro depende del angulo del segmento anterior
        uint8_t d0 = (uint8_t)(s[n - 1].ang >> 8);
        if (p->status & STATUS_FACING)
            d0 = (uint8_t)-d0;
        d0 = (uint8_t)(d0 + 8);
        p->mappingFrame = kHang[d0 >> 4];
        p->xPos = (int32_t)hx << 16 | (p->xPos & 0xFFFF);
        p->yPos = (int32_t)(hy + 0x14) << 16 | (p->yPos & 0xFFFF);
        p->renderFlags = (uint8_t)((p->renderFlags & 0xFC) | (p->status & 1));
        return;
    }
    if (o->aux[1] && --o->aux[1] != 0)
        return;
    uint16_t dx = (uint16_t)(playerX(p) - hx + 0x10), dy = (uint16_t)(playerY(p) - hy);
    if (dx < 0x20 && dy < 0x18 && p->objectControl == 0 && p->routine == PR_NORMAL) {
        p->xVel = p->yVel = p->groundVel = 0;
        p->xPos = (int32_t)hx << 16;
        p->yPos = (int32_t)(hy + 0x14) << 16;
        p->anim = 0x14;
        p->spinDashFlag = 0;
        p->objectControl = 3;
        p->renderFlags &= (uint8_t)~2;
        o->aux[0] = 1;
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
        case OBJ_SPIKES: spikesRun(w, o, g); break;
        case OBJ_SPRING: springRun(w, o, g, o->aux[0] ? SPR_HORIZ : SPR_UP); break;
        case OBJ_MONITOR: monitorRun(w, o, g); break;
        case OBJ_INVISIBLE: invisibleRun(w, o, g); break;
        case OBJ_ROCK: rockRun(w, o, g); break;
        case OBJ_TWISTED: twistedRun(o, g); break;
        case OBJ_GVINE: vineRun(o, g, w); break;
        case OBJ_CORK: if (o->sub) corkRun(w, o, g); break;
        case OBJ_PLATFORM: platformRun(w, o, g); break;
        case OBJ_COLLAPSE: collapseRun(w, o, g); break;
        case OBJ_STARPOST: starpostRun(w, o, g); break;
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
    w->tick++;
    if (g->sonic.routine < PR_DEAD) {
        oscillate(w);
        w->vineAngle = (uint16_t)(w->vineAngle + 0x180);
    }
    fragsStep(w, g);
    ballsStep(w);
    iconsStep(w, g);
    debrisStep(w, g);
    if (w->shoesTimer && --w->shoesTimer == 0) { // se acabaron las zapatillas
        g->sonic.maxSpeed = 0x600;
        g->sonic.acceleration = 0xC;
        g->sonic.deceleration = 0x80;
    }
    if (w->invTimer)
        w->invTimer--;
    // ChangeRingFrame: el cuadro de giro cambia cada 8 cuadros
    if ((int8_t)(--w->ringsTimer) < 0) {
        w->ringsTimer = 7;
        w->ringsFrame = (w->ringsFrame + 1) & 3;
    }
    if (w->spillCounter) { // giro de los anillos disparados
        w->spillAccum = (uint16_t)(w->spillAccum + w->spillCounter);
        w->spillFrame = (uint8_t)(((w->spillAccum << 7) | (w->spillAccum >> 9)) & 3);
        w->spillCounter--;
    }
    for (int i = 0; i < MAX_SPILL; i++)
        if (w->spill[i].used)
            spillRingStep(w, &w->spill[i], i, g);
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

// dibujo de los objetos cargados
static int objectsDraw(const World *w, int camX, int camY, DrawCmd *out, int max)
{
    int n = 0;
    for (int i = 0; i < MAX_OBJECTS && n < max; i++) {
        const Obj *o = &w->objs[i];
        if (!o->used)
            continue;
        if (o->type != OBJ_PLANT && o->type != OBJ_GVINE && (o->x < camX - 64 || o->x > camX + 256 + 64 || o->y < camY - 64 || o->y > camY + 192 + 64))
            continue;
        DrawCmd c = {o->x, o->y, 0, o->frame, 0, (uint8_t)(o->flags & 1), (uint8_t)((o->flags >> 1) & 1), 0};
        switch (o->type) {
        case OBJ_SPRING:
            c.set = o->aux[0] ? SET_SPRING_H : SET_SPRING_V;
            c.frame = (uint8_t)(o->frame + ((o->sub & 2) ? 11 : 0));
            break;
        case OBJ_SPIKES:
            c.set = o->frame >= 4 ? SET_SPIKES_H : SET_SPIKES_V;
            break;
        case OBJ_PLATFORM:
            c.set = SET_PLATFORM;
            c.frame = 0;
            c.pal = 2;
            break;
        case OBJ_COLLAPSE:
            if (o->routine != 0)
                continue; // los fragmentos se dibujan aparte
            // la plataforma entera se dibuja con las mismas 24 piezas que luego caen (ahorra VRAM de sprites)
            for (int k = 0; k < COLLAPSE_PIECES && n < max; k++)
                out[n++] = (DrawCmd){o->x, o->y, SET_COLLAPSE, (uint8_t)(COLLAPSE_FRAG_FRAME + k), 2, (uint8_t)(o->flags & 1), 0, 0};
            continue;
        case OBJ_GVINE: {
            VineSeg s[16];
            int cnt = vineChain(w, o, s);
            out[n++] = (DrawCmd){o->x, o->y, SET_VINE, 0x21, 0, 0, 0, 0};
            for (int k = 0; k <= cnt && n < max; k++) {
                if (s[k].x < camX - 32 || s[k].x > camX + 256 + 32 || s[k].y < camY - 32 || s[k].y > camY + 192 + 32)
                    continue;
                uint8_t fr = k == cnt ? 0x20 : (uint8_t)(((s[k].ang >> 8) + 4) & 0xFF) >> 3;
                out[n++] = (DrawCmd){s[k].x, s[k].y, SET_VINE, fr, 0, 0, 0, 0};
            }
            continue;
        }
        case OBJ_STARPOST:
            c.set = SET_STARPOST;
            break;
        case OBJ_ROCK:
            c.set = SET_ROCK;
            c.pal = 1;
            break;
        case OBJ_CORK:
            for (int k = 0; k < 12 && n < max; k++)
                out[n++] = (DrawCmd){o->x, o->y, SET_CORK, (uint8_t)(2 + k), 2, 0, 0, 0};
            continue;
        case OBJ_MONITOR: {
            // caja (cuadro 0, o el $B roto) y encima el icono suelto del cuadro actual
            c.set = SET_MONITOR;
            if (o->frame >= 1 && o->frame <= 10 && o->routine == 0) {
                out[n++] = (DrawCmd){o->x, o->y, SET_MONITOR, (uint8_t)(12 + o->frame - 1), 0, 0, 0, 0};
                if (n >= max)
                    return n;
            }
            c.frame = o->frame == 0xB ? 11 : 0;
            break;
        }
        case OBJ_PLANT: {
            // Parallax del primer plano (loc_2C270..): la posicion se desplaza respecto a la camara de la Mega Drive
            int t = (o->sub >> 4) & 0xF;
            int dx = o->bx - 160 - (camX - 32), dy = o->by - 112 - (camY - 16);
            int sh = t == 1 ? 4 : t == 2 ? 3 : t == 3 ? 2 : t == 4 ? 1 : -1;
            if (t == 0 || t > 6) {
                c.x = o->bx, c.y = o->by;
            } else if (sh > 0) {
                c.x = (int16_t)(o->bx + (dx >> sh));
                c.y = (int16_t)(o->by + (dy >> sh));
            } else {
                int m = t == 6 ? 2 : 1;
                c.x = (int16_t)(o->bx + dx * m);
                c.y = (int16_t)(o->by + dy * m);
            }
            c.set = SET_PLANT;
            c.pal = 2;
            c.front = 1;
            break;
        }
        default: continue;
        }
        out[n++] = c;
    }
    return n;
}

// CMap_Ring: los 4 cuadros de giro y 4 de destello son las piezas 0..7 del mapeo del anillo
int worldDraw(const World *w, int camX, int camY, DrawCmd *out, int max)
{
    const Level *lv = w->lv;
    int n = objectsDraw(w, camX, camY, out, max);
    for (int i = 0; i < MAX_DEBRIS && n < max; i++) {
        const Debris *d = &w->debris[i];
        if (!d->used)
            continue;
        uint8_t fr = d->frame, fl = 0;
        if (d->set == SET_CORK) {
            out[n++] = (DrawCmd){(int16_t)(d->x >> 16), (int16_t)(d->y >> 16), SET_CORK, fr, 2, 0, 0, 1};
            continue;
        }
        if (fr >= 5) { // 5 y 6 son 3 y 4 espejados
            fr = (uint8_t)(fr - 2);
            fl = 1;
        }
        out[n++] = (DrawCmd){(int16_t)(d->x >> 16), (int16_t)(d->y >> 16), SET_ROCK, fr, 1, fl, 0, 1};
    }
    for (int i = 0; i < MAX_ICONS && n < max; i++)
        if (w->icon[i].used)
            out[n++] = (DrawCmd){w->icon[i].x, (int16_t)(w->icon[i].y >> 16), SET_MONITOR, (uint8_t)(12 + w->icon[i].kind), 0, 0, 0, 0};
    for (int i = 0; i < MAX_FRAGS && n < max; i++) {
        const Frag *f = &w->frag[i];
        if (f->used)
            out[n++] = (DrawCmd){f->x, (int16_t)(f->y >> 16), SET_COLLAPSE, (uint8_t)(COLLAPSE_FRAG_FRAME + f->piece), 2, f->flip, 0, 0};
    }
    for (int k = 0; k < 2 && n < max; k++) {
        const StarBall *b = &w->ball[k];
        if (!b->used)
            continue;
        int16_t s, cc;
        getSineCosine((uint8_t)(b->angle - 0x40), &s, &cc);
        out[n++] = (DrawCmd){(int16_t)(b->x0 + ((cc * 0xC00) >> 16)), (int16_t)(b->y0 + ((s * 0xC00) >> 16)), SET_STARPOST, 2, 0, 0, 0, 0};
    }
    for (int i = 0; i < MAX_SPILL && n < max; i++) {
        const SpillRing *r = &w->spill[i];
        if (!r->used)
            continue;
        int x = (int16_t)(r->x >> 16), y = (int16_t)(r->y >> 16);
        if (x < camX - 16 || x > camX + 256 + 16 || y < camY - 16 || y > camY + 192 + 16)
            continue;
        out[n++] = (DrawCmd){(int16_t)x, (int16_t)y, SET_RING, r->frame, 1, 0, 0};
    }
    int cnt = lv->numRings < MAX_RINGS ? lv->numRings : MAX_RINGS;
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
