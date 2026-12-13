// Traduccion de Sonic_Control y sus rutinas (sonic3k.asm). Cada funcion lleva el nombre de su etiqueta original.
// Convenciones: d0..d6 del 68000 se vuelven variables locales; .w = int16_t/uint16_t, .b = uint8_t/int8_t.
// Lo que no aplica todavia (objetos, agua, escudos, Super Sonic, gravedad invertida, 2 jugadores) se omite.
#include "player.h"

#include <string.h>

#include "collision.h"

// La pantalla de la DS mide 256x192 y la de la Mega Drive 320x224. La camara se ajusta para que Sonic quede en
// el mismo lugar relativo al centro de la pantalla.
#define DS_W 256
#define DS_H 192
#define MD_W 320
#define MD_H 224
#define CAM_X_OFFSET ((MD_W - DS_W) / 2) // 32
#define CAM_Y_OFFSET ((MD_H - DS_H) / 2) // 16

static Game *s_g;   // juego actual (equivale a la RAM global del original)
static Player *a0;  // objeto actual, como el registro a0

#define X_POS ((int16_t)(a0->xPos >> 16))
#define Y_POS ((int16_t)(a0->yPos >> 16))
static void setX(int16_t v) { a0->xPos = (int32_t)(((uint32_t)(uint16_t)v << 16) | (a0->xPos & 0xFFFF)); }
static void setY(int16_t v) { a0->yPos = (int32_t)(((uint32_t)(uint16_t)v << 16) | (a0->yPos & 0xFFFF)); }
static void addX(int v) { setX((int16_t)(X_POS + v)); }
static void addY(int v) { setY((int16_t)(Y_POS + v)); }
static int8_t hiByte(int16_t w) { return (int8_t)((uint16_t)w >> 8); } // move.b x_vel(a0): byte alto
static uint8_t absByte(int8_t b) { return (uint8_t)(b < 0 ? -b : b); }

// Cuadrante de un angulo con el redondeo del original (Player_AnglePos y CalcRoomInFront)
static uint8_t angleQuadrant(uint8_t a)
{
    uint8_t d0;
    if ((int8_t)(uint8_t)(a + 0x20) < 0) {
        d0 = a;
        if ((int8_t)d0 < 0)
            d0--;
        d0 += 0x20;
    } else {
        d0 = a;
        if ((int8_t)d0 < 0)
            d0++;
        d0 += 0x1F;
    }
    return d0 & 0xC0;
}

static void setCollisionAddr(void)
{
    g_col.collisionAddr = (a0->topSolidBit == 0xC) ? g_col.level->colPrimary : g_col.level->colSecondary;
}

// ---- Sensores ----------------------------------------------------------------------------------------------------

// loc_F7E2: d1 = la distancia menor; d3 = angulo de ese sensor, o defAngle si no tenia angulo valido
static int16_t pickClosest(int16_t d0, int16_t d1, uint8_t defAngle, uint8_t *d3out)
{
    uint8_t d3 = g_col.secondaryAngle;
    if (d1 > d0) {
        d3 = g_col.primaryAngle;
        int16_t t = d0;
        d0 = d1;
        d1 = t;
    }
    if (d3 & 1)
        d3 = defAngle;
    *d3out = d3;
    return d1;
}

// loc_F81A
static int16_t primaryOnly(int16_t d1, uint8_t defAngle, uint8_t *d3out)
{
    uint8_t d3 = g_col.primaryAngle;
    if (d3 & 1)
        d3 = defAngle;
    *d3out = d3;
    return d1;
}

// Sonic_CheckFloor: dos sensores hacia abajo. Devuelve d1 (menor), *other = d0, *ang = d3
static int16_t Sonic_CheckFloor(int16_t *other, uint8_t *ang)
{
    setCollisionAddr();
    int d5 = a0->topSolidBit;
    int16_t yr = (int8_t)a0->yRadius, xr = (int8_t)a0->xRadius;
    int16_t r = findFloor((uint16_t)(Y_POS + yr), (uint16_t)(X_POS + xr), 0x10, 0, d5, &g_col.primaryAngle);
    int16_t l = findFloor((uint16_t)(Y_POS + yr), (uint16_t)(X_POS - xr), 0x10, 0, d5, &g_col.secondaryAngle);
    int16_t d1 = pickClosest(r, l, 0, ang);
    *other = (d1 == l) ? r : l;
    if (l == r)
        *other = r;
    return d1;
}

// Sonic_CheckCeiling (usa el bit de solidez que este activo, igual que el original con d5)
static int16_t Sonic_CheckCeiling(int d5, uint8_t *ang)
{
    int16_t yr = (int8_t)a0->yRadius, xr = (int8_t)a0->xRadius;
    uint16_t y = (uint16_t)((Y_POS - yr) ^ 0xF);
    int16_t r = findFloor(y, (uint16_t)(X_POS + xr), -0x10, 0x800, d5, &g_col.primaryAngle);
    int16_t l = findFloor(y, (uint16_t)(X_POS - xr), -0x10, 0x800, d5, &g_col.secondaryAngle);
    return pickClosest(r, l, 0x80, ang);
}

// CheckLeftCeilingDist / CheckRightCeilingDist (para CalcRoomOverHead)
static int16_t CheckLeftCeilingDist(int d5, uint8_t *ang)
{
    int16_t yr = (int8_t)a0->yRadius, xr = (int8_t)a0->xRadius;
    uint16_t x = (uint16_t)((X_POS - yr) ^ 0xF);
    int16_t a = findWall((uint16_t)(Y_POS - xr), x, -0x10, 0x400, d5, &g_col.primaryAngle);
    int16_t b = findWall((uint16_t)(Y_POS + xr), x, -0x10, 0x400, d5, &g_col.secondaryAngle);
    return pickClosest(a, b, 0x40, ang);
}

static int16_t CheckRightCeilingDist(int d5, uint8_t *ang)
{
    int16_t yr = (int8_t)a0->yRadius, xr = (int8_t)a0->xRadius;
    uint16_t x = (uint16_t)(X_POS + yr);
    int16_t a = findWall((uint16_t)(Y_POS - xr), x, 0x10, 0, d5, &g_col.primaryAngle);
    int16_t b = findWall((uint16_t)(Y_POS + xr), x, 0x10, 0, d5, &g_col.secondaryAngle);
    return pickClosest(a, b, 0xC0, ang);
}

// CheckLeftWallDist / CheckRightWallDist (un solo sensor a 10 px del centro)
static int16_t CheckLeftWallDist(int d5)
{
    uint8_t ang;
    uint16_t x = (uint16_t)((X_POS - 0xA) ^ 0xF);
    int16_t d1 = findWall((uint16_t)Y_POS, x, -0x10, 0x400, d5, &g_col.primaryAngle);
    return primaryOnly(d1, 0x40, &ang);
}

static int16_t CheckRightWallDist(int d5)
{
    uint8_t ang;
    int16_t d1 = findWall((uint16_t)Y_POS, (uint16_t)(X_POS + 0xA), 0x10, 0, d5, &g_col.primaryAngle);
    return primaryOnly(d1, 0xC0, &ang);
}

// CalcRoomOverHead: espacio libre en la direccion d0 (para saber si se puede saltar)
static int16_t CalcRoomOverHead(uint8_t d0)
{
    setCollisionAddr();
    int d5 = a0->lrbSolidBit;
    g_col.primaryAngle = g_col.secondaryAngle = d0;
    uint8_t ang;
    switch ((uint8_t)(d0 + 0x20) & 0xC0) {
    case 0x40: return CheckLeftCeilingDist(d5, &ang);
    case 0x80: return Sonic_CheckCeiling(d5, &ang);
    case 0xC0: return CheckRightCeilingDist(d5, &ang);
    default: {
        int16_t other;
        return Sonic_CheckFloor(&other, &ang);
    }
    }
}

// sub_F61C (CalcRoomInFront): distancia a una pared en la direccion d0, usando la posicion del siguiente cuadro
static int16_t CalcRoomInFront(uint8_t d0)
{
    setCollisionAddr();
    int d5 = a0->lrbSolidBit;
    int16_t d3 = (int16_t)((a0->xPos + ((int32_t)a0->xVel << 8)) >> 16);
    int16_t d2 = (int16_t)((a0->yPos + ((int32_t)a0->yVel << 8)) >> 16);
    g_col.primaryAngle = g_col.secondaryAngle = d0;
    uint8_t d1 = d0;
    uint8_t q = angleQuadrant(d0);
    uint8_t ang;
    if (q == 0) { // CheckFloorDist_Part2
        int16_t r = findFloor((uint16_t)(d2 + 0xA), (uint16_t)d3, 0x10, 0, d5, &g_col.primaryAngle);
        return primaryOnly(r, 0, &ang);
    }
    if (q == 0x80) { // CheckCeilingDist_Part2
        int16_t r = findFloor((uint16_t)((d2 - 0xA) ^ 0xF), (uint16_t)d3, -0x10, 0x800, d5, &g_col.primaryAngle);
        return primaryOnly(r, 0x80, &ang);
    }
    if ((d1 & 0x38) == 0)
        d2 += 8;
    if (q == 0x40) { // loc_FDA8
        int16_t r = findWall((uint16_t)d2, (uint16_t)((d3 - 0xA) ^ 0xF), -0x10, 0x400, d5, &g_col.primaryAngle);
        return primaryOnly(r, 0x40, &ang);
    }
    // loc_FA88
    int16_t r = findWall((uint16_t)d2, (uint16_t)(d3 + 0xA), 0x10, 0, d5, &g_col.primaryAngle);
    return primaryOnly(r, 0xC0, &ang);
}

// ChkFloorEdge_Part2: un sensor hacia abajo en x = d3 (para el balanceo en orillas)
static int16_t ChkFloorEdge_Part2(int16_t d3)
{
    setCollisionAddr();
    g_col.primaryAngle = 0;
    int16_t d2 = (int16_t)(Y_POS + (int8_t)a0->yRadius);
    return findFloor((uint16_t)d2, (uint16_t)d3, 0x10, 0, a0->topSolidBit, &g_col.primaryAngle);
}

// ---- Player_AnglePos: pegarse al terreno al caminar ----------------------------------------------------------------

// Player_Angle: d0 = sensor A, d1 = sensor B. Ajusta angle y devuelve la distancia menor.
static int16_t Player_Angle(int16_t d0, int16_t d1)
{
    uint8_t d2 = g_col.secondaryAngle;
    if (d1 > d0) {
        d2 = g_col.primaryAngle;
        d1 = d0;
    }
    if (!(d2 & 1)) {
        uint8_t diff = (uint8_t)(d2 - a0->angle);
        if ((int8_t)diff < 0)
            diff = (uint8_t)-diff;
        if (diff < 0x20) {
            a0->angle = d2;
            return d1;
        }
    }
    a0->angle = (uint8_t)((a0->angle + 0x20) & 0xC0);
    return d1;
}

static void becomeAirborne(void)
{
    a0->status |= STATUS_INAIR;
    a0->status &= (uint8_t)~STATUS_PUSH;
    a0->prevAnim = 1;
}

// Limite para despegarse del terreno: |byte alto de la velocidad| + 4, maximo 14
static bool tooFarFromGround(int16_t d1, int16_t vel)
{
    if (a0->stickToConvex)
        return false;
    uint8_t d0 = (uint8_t)(absByte(hiByte(vel)) + 4);
    if (d0 >= 0xE)
        d0 = 0xE;
    return (int8_t)d1 > (int8_t)d0;
}

static void Player_AnglePos(void)
{
    setCollisionAddr();
    int d5 = a0->topSolidBit;
    if (a0->status & STATUS_ONOBJ) {
        g_col.primaryAngle = g_col.secondaryAngle = 0;
        return;
    }
    g_col.primaryAngle = g_col.secondaryAngle = 3;
    int16_t yr = (int8_t)a0->yRadius, xr = (int8_t)a0->xRadius;
    switch (angleQuadrant(a0->angle)) {
    case 0x00: { // piso
        int16_t a = findFloor((uint16_t)(Y_POS + yr), (uint16_t)(X_POS + xr), 0x10, 0, d5, &g_col.primaryAngle);
        int16_t b = findFloor((uint16_t)(Y_POS + yr), (uint16_t)(X_POS - xr), 0x10, 0, d5, &g_col.secondaryAngle);
        int16_t d1 = Player_Angle(a, b);
        if (d1 == 0)
            return;
        if (d1 < 0) {
            if (d1 >= -0xE)
                addY(d1);
            return;
        }
        if (tooFarFromGround(d1, a0->xVel))
            becomeAirborne();
        else
            addY(d1);
        return;
    }
    case 0x40: { // Player_WalkVertL: pared a la izquierda
        uint16_t x = (uint16_t)((X_POS - yr) ^ 0xF);
        int16_t a = findWall((uint16_t)(Y_POS - xr), x, -0x10, 0x400, d5, &g_col.primaryAngle);
        int16_t b = findWall((uint16_t)(Y_POS + xr), x, -0x10, 0x400, d5, &g_col.secondaryAngle);
        int16_t d1 = Player_Angle(a, b);
        if (d1 == 0)
            return;
        if (d1 < 0) {
            if (d1 >= -0xE)
                addX(-d1);
            return;
        }
        if (tooFarFromGround(d1, a0->yVel))
            becomeAirborne();
        else
            addX(-d1);
        return;
    }
    case 0x80: { // Player_WalkCeiling: techo
        uint16_t y = (uint16_t)((Y_POS - yr) ^ 0xF);
        int16_t a = findFloor(y, (uint16_t)(X_POS + xr), -0x10, 0x800, d5, &g_col.primaryAngle);
        int16_t b = findFloor(y, (uint16_t)(X_POS - xr), -0x10, 0x800, d5, &g_col.secondaryAngle);
        int16_t d1 = Player_Angle(a, b);
        if (d1 == 0)
            return;
        if (d1 < 0) {
            if (d1 >= -0xE)
                addY(-d1);
            return;
        }
        if (tooFarFromGround(d1, a0->xVel))
            becomeAirborne();
        else
            addY(-d1);
        return;
    }
    default: { // 0xC0, Player_WalkVertR: pared a la derecha
        uint16_t x = (uint16_t)(X_POS + yr);
        int16_t a = findWall((uint16_t)(Y_POS - xr), x, 0x10, 0, d5, &g_col.primaryAngle);
        int16_t b = findWall((uint16_t)(Y_POS + xr), x, 0x10, 0, d5, &g_col.secondaryAngle);
        int16_t d1 = Player_Angle(a, b);
        if (d1 == 0)
            return;
        if (d1 < 0) {
            if (d1 < -0xE) {
                // loc_EE0E: solo en AIZ1 (Current_zone_and_act = 0), que es el unico nivel del port por ahora
                a0->angle = 0xC0;
                a0->aiz1WallTimer = 3;
                return;
            }
            if (a0->aiz1WallTimer) {
                a0->aiz1WallTimer--;
                a0->angle = 0xC0;
                return;
            }
            addX(d1);
            return;
        }
        if (tooFarFromGround(d1, a0->yVel))
            becomeAirborne();
        else
            addX(d1);
        return;
    }
    }
}

// ---- Movimiento ------------------------------------------------------------------------------------------------

static void cameraBiasRecover(void) // loc_112F0 y equivalentes
{
    uint16_t *a5 = &s_g->cam.distanceFromTop;
    if (*a5 == 0x60)
        return;
    if (*a5 < 0x60)
        *a5 += 4;
    *a5 -= 2;
}

// sub_113F6: izquierda apretada en el suelo
static void Sonic_MoveLeft(int16_t d4, int16_t d5, int16_t d6)
{
    int16_t d0 = a0->groundVel;
    if (d0 > 0) { // loc_11430: frenar
        uint16_t u = (uint16_t)d0;
        if (u < (uint16_t)d4)
            d0 = -0x80;
        else
            d0 = (int16_t)(u - (uint16_t)d4);
        a0->groundVel = d0;
        // El original reusa d0 para el angulo (FixBugs): solo se reemplaza el byte bajo
        uint16_t chk = (uint16_t)((d0 & 0xFF00) | ((a0->angle + 0x20) & 0xC0));
        if (chk & 0xFF)
            return;
        if ((int16_t)chk < 0x400)
            return;
        if ((int8_t)a0->flipType < 0)
            return;
        a0->anim = 0xD; // derrapar
        a0->status &= (uint8_t)~STATUS_FACING;
        return;
    }
    if (!(a0->status & STATUS_FACING)) {
        a0->status |= STATUS_FACING;
        a0->status &= (uint8_t)~STATUS_PUSH;
        a0->prevAnim = 1;
    }
    d0 = (int16_t)(d0 - d5);
    int16_t d1 = (int16_t)-d6;
    if (d0 <= d1) {
        d0 = (int16_t)(d0 + d5);
        if (d0 > d1)
            d0 = d1;
    }
    a0->groundVel = d0;
    a0->anim = 0;
}

// sub_11482: derecha apretada en el suelo
static void Sonic_MoveRight(int16_t d4, int16_t d5, int16_t d6)
{
    int16_t d0 = a0->groundVel;
    if (d0 < 0) { // loc_114B6
        uint32_t s = (uint32_t)(uint16_t)d0 + (uint16_t)d4;
        d0 = (s > 0xFFFF) ? 0x80 : (int16_t)s;
        a0->groundVel = d0;
        uint16_t chk = (uint16_t)((d0 & 0xFF00) | ((a0->angle + 0x20) & 0xC0));
        if (chk & 0xFF)
            return;
        if ((int16_t)chk > -0x400)
            return;
        if ((int8_t)a0->flipType < 0)
            return;
        a0->anim = 0xD;
        a0->status |= STATUS_FACING;
        return;
    }
    if (a0->status & STATUS_FACING) {
        a0->status &= (uint8_t)~STATUS_FACING;
        a0->status &= (uint8_t)~STATUS_PUSH;
        a0->prevAnim = 1;
    }
    d0 = (int16_t)(d0 + d5);
    if (d0 >= d6) {
        d0 = (int16_t)(d0 - d5);
        if (d0 < d6)
            d0 = d6;
    }
    a0->groundVel = d0;
    a0->anim = 0;
}

// loc_11350: si hay una pared enfrente, detenerse (o empujar)
static void Sonic_CheckWallInFront(void)
{
    if ((a0->angle & 0x3F) != 0 && (int8_t)(uint8_t)(a0->angle + 0x40) < 0)
        return;
    if (a0->groundVel == 0)
        return;
    uint8_t d1b = (a0->groundVel < 0) ? 0x40 : 0xC0;
    uint8_t d0 = (uint8_t)(a0->angle + d1b);
    int16_t d1 = CalcRoomInFront(d0);
    if (d1 >= 0)
        return;
    d1 = (int16_t)(d1 << 8);
    switch ((uint8_t)(d0 + 0x20) & 0xC0) {
    case 0x00:
        a0->yVel = (int16_t)(a0->yVel + d1);
        break;
    case 0x40:
        a0->xVel = (int16_t)(a0->xVel - d1);
        a0->groundVel = 0;
        if (a0->status & STATUS_FACING)
            a0->status |= STATUS_PUSH;
        break;
    case 0x80:
        a0->yVel = (int16_t)(a0->yVel - d1);
        break;
    default:
        a0->xVel = (int16_t)(a0->xVel + d1);
        a0->groundVel = 0;
        if (!(a0->status & STATUS_FACING))
            a0->status |= STATUS_PUSH;
        break;
    }
}

static void setVelocityFromGround(void)
{
    int16_t sin, cos;
    getSineCosine(a0->angle, &sin, &cos);
    a0->xVel = (int16_t)(((int32_t)cos * a0->groundVel) >> 8);
    a0->yVel = (int16_t)(((int32_t)sin * a0->groundVel) >> 8);
}

// Sonic_Balance + loc_11276: parado en la orilla o mirando arriba/abajo. Devuelve true si se salta a loc_112EA.
static void Sonic_Standing(void)
{
    uint16_t *a5 = &s_g->cam.distanceFromTop;
    a0->status &= (uint8_t)~STATUS_PUSH;
    a0->anim = 5;
    // Sonic_Balance
    if (ChkFloorEdge_Part2(X_POS) >= 0xC) {
        if (a0->nextTilt == 3) {
            a0->status &= (uint8_t)~STATUS_FACING;
            a0->anim = 6;
            if (ChkFloorEdge_Part2((int16_t)(X_POS - 6)) >= 0xC)
                a0->anim = 0xC;
            a0->scrollDelayCounter = 0;
            cameraBiasRecover();
            return;
        }
        if (a0->tilt == 3) {
            a0->status |= STATUS_FACING;
            a0->anim = 6;
            if (ChkFloorEdge_Part2((int16_t)(X_POS + 6)) >= 0xC)
                a0->anim = 0xC;
            a0->scrollDelayCounter = 0;
            cameraBiasRecover();
            return;
        }
    }
    // loc_11276: agacharse o mirar arriba (mueve la camara despues de 2 segundos)
    if (s_g->held & BTN_DOWN) {
        a0->anim = 8;
        if (++a0->scrollDelayCounter < 120) {
            cameraBiasRecover();
            return;
        }
        a0->scrollDelayCounter = 120;
        if (*a5 != 8)
            *a5 -= 2;
        return;
    }
    if (s_g->held & BTN_UP) {
        a0->anim = 7;
        if (++a0->scrollDelayCounter < 120) {
            cameraBiasRecover();
            return;
        }
        a0->scrollDelayCounter = 120;
        if (*a5 != 0xC8)
            *a5 += 2;
        return;
    }
    a0->scrollDelayCounter = 0;
    cameraBiasRecover();
}

static void Sonic_Move(void)
{
    int16_t d6 = (int16_t)a0->maxSpeed, d5 = (int16_t)a0->acceleration, d4 = (int16_t)a0->deceleration;
    if (a0->moveLock == 0) {
        if (s_g->held & BTN_LEFT)
            Sonic_MoveLeft(d4, d5, d6);
        if (s_g->held & BTN_RIGHT)
            Sonic_MoveRight(d4, d5, d6);
        if (((uint8_t)(a0->angle + 0x20) & 0xC0) == 0 && a0->groundVel == 0) {
            Sonic_Standing();
        } else {
            a0->scrollDelayCounter = 0;
            cameraBiasRecover();
        }
    } else {
        a0->scrollDelayCounter = 0;
        cameraBiasRecover();
    }
    // loc_112FC: friccion si no se aprieta izquierda ni derecha
    if (!(s_g->held & (BTN_LEFT | BTN_RIGHT)) && a0->groundVel != 0) {
        int16_t d0 = a0->groundVel;
        if (d0 > 0)
            d0 = (int16_t)(d0 - d5) < 0 ? 0 : (int16_t)(d0 - d5);
        else
            d0 = (int16_t)(d0 + d5) >= 0 ? 0 : (int16_t)(d0 + d5);
        a0->groundVel = d0;
    }
    setVelocityFromGround();
    Sonic_CheckWallInFront();
}

static void Sonic_RollSpeed(void)
{
    int16_t d5 = (int16_t)(a0->acceleration >> 1), d4 = 0x20;
    if ((int8_t)a0->spinDashFlag >= 0) {
        if (a0->moveLock == 0) {
            if (s_g->held & BTN_LEFT) { // sub_11608
                int16_t d0 = a0->groundVel;
                if (d0 <= 0) {
                    a0->status |= STATUS_FACING;
                    a0->anim = 2;
                } else {
                    a0->groundVel = ((uint16_t)d0 < (uint16_t)d4) ? -0x80 : (int16_t)(d0 - d4);
                }
            }
            if (s_g->held & BTN_RIGHT) { // sub_1162C
                int16_t d0 = a0->groundVel;
                if (d0 >= 0) {
                    a0->status &= (uint8_t)~STATUS_FACING;
                    a0->anim = 2;
                } else {
                    uint32_t s = (uint32_t)(uint16_t)d0 + (uint16_t)d4;
                    a0->groundVel = (s > 0xFFFF) ? 0x80 : (int16_t)s;
                }
            }
        }
        int16_t d0 = a0->groundVel;
        if (d0 > 0)
            a0->groundVel = (int16_t)(d0 - d5) < 0 ? 0 : (int16_t)(d0 - d5);
        else if (d0 < 0)
            a0->groundVel = (int16_t)(d0 + d5) >= 0 ? 0 : (int16_t)(d0 + d5);
        d0 = a0->groundVel;
        if ((d0 < 0 ? -d0 : d0) < 0x80) {
            if (!a0->spinDashFlag) { // dejar de rodar
                a0->status &= (uint8_t)~STATUS_ROLL;
                int8_t old = (int8_t)a0->yRadius;
                a0->yRadius = a0->defaultYRadius;
                a0->xRadius = a0->defaultXRadius;
                a0->anim = 5;
                addY(old - (int8_t)a0->defaultYRadius);
            } else {
                a0->groundVel = (a0->status & STATUS_FACING) ? -0x400 : 0x400;
            }
        }
    }
    cameraBiasRecover();
    int16_t sin, cos;
    getSineCosine(a0->angle, &sin, &cos);
    a0->yVel = (int16_t)(((int32_t)sin * a0->groundVel) >> 8);
    int32_t xv = ((int32_t)cos * a0->groundVel) >> 8;
    if (xv > 0x1000)
        xv = 0x1000;
    if (xv < -0x1000)
        xv = -0x1000;
    a0->xVel = (int16_t)xv;
    Sonic_CheckWallInFront();
}

static void Sonic_ChgJumpDir(void)
{
    int16_t d6 = (int16_t)a0->maxSpeed, d5 = (int16_t)(a0->acceleration << 1);
    if (!(a0->status & STATUS_ROLLJUMP)) {
        int16_t d0 = a0->xVel;
        if (s_g->held & BTN_LEFT) {
            a0->status |= STATUS_FACING;
            d0 = (int16_t)(d0 - d5);
            int16_t d1 = (int16_t)-d6;
            if (d0 <= d1) {
                d0 = (int16_t)(d0 + d5);
                if (d0 > d1)
                    d0 = d1;
            }
        }
        if (s_g->held & BTN_RIGHT) {
            a0->status &= (uint8_t)~STATUS_FACING;
            d0 = (int16_t)(d0 + d5);
            if (d0 >= d6) {
                d0 = (int16_t)(d0 - d5);
                if (d0 < d6)
                    d0 = d6;
            }
        }
        a0->xVel = d0;
    }
    cameraBiasRecover(); // Sonic_Jump_ResetScr
    // Sonic_JumpPeakDecelerate: resistencia del aire cerca del punto mas alto del salto
    if ((uint16_t)a0->yVel < 0xFC00)
        return;
    int16_t d0 = a0->xVel, d1 = (int16_t)(d0 >> 5);
    if (d1 == 0)
        return;
    if (d1 > 0) {
        a0->xVel = ((uint16_t)d0 < (uint16_t)d1) ? 0 : (int16_t)(d0 - d1);
    } else {
        a0->xVel = ((uint16_t)d0 < (uint16_t)d1) ? (int16_t)(d0 - d1) : 0;
    }
}

static void respawn(void);
void playerKill(Game *g);

static void Player_LevelBound(void)
{
    const Camera *c = &s_g->cam;
    uint16_t d1 = (uint16_t)((a0->xPos + ((int32_t)a0->xVel << 8)) >> 16);
    uint16_t left = (uint16_t)(c->mdMinX + 0x10), right = (uint16_t)(c->mdMaxX + 0x128);
    uint16_t d0 = 0;
    bool side = false;
    if (left > d1) {
        d0 = left;
        side = true;
    } else if (right < d1) {
        d0 = right;
        side = true;
    }
    if (side) { // Player_Boundary_Sides
        a0->xPos = (int32_t)((uint32_t)d0 << 16);
        a0->xVel = 0;
        a0->groundVel = 0;
    }
    // Player_Boundary_CheckBottom
    if ((int16_t)(c->mdMaxY + 0xE0) < Y_POS)
        playerKill(s_g);
}

static void SonicKnux_Roll(void)
{
    if (s_g->held & (BTN_LEFT | BTN_RIGHT))
        return;
    if (!(s_g->held & BTN_DOWN)) { // Player_ChkWalk
        if (a0->anim == 8)
            a0->anim = 0;
        return;
    }
    int16_t d0 = a0->groundVel;
    if (d0 < 0)
        d0 = (int16_t)-d0;
    if ((uint16_t)d0 < 0x100) {
        if (!(a0->status & STATUS_ONOBJ))
            a0->anim = 8;
        return;
    }
    if (a0->status & STATUS_ROLL)
        return;
    // Player_DoRoll
    a0->status |= STATUS_ROLL;
    a0->yRadius = 0xE;
    a0->xRadius = 7;
    a0->anim = 2;
    addY(5);
    if (a0->groundVel == 0)
        a0->groundVel = 0x200;
}

// Sonic_Jump: devuelve true si salto (el original saca la direccion de regreso de la pila: addq.l #4,sp)
static bool Sonic_Jump(void)
{
    if (!(s_g->pressed & BTN_ABC))
        return false;
    if (CalcRoomOverHead((uint8_t)(a0->angle + 0x80)) < 6)
        return false;
    int16_t d2 = 0x680;
    if (a0->status & STATUS_UNDERWATER)
        d2 = 0x380;
    int16_t sin, cos;
    getSineCosine((uint8_t)(a0->angle - 0x40), &sin, &cos);
    a0->xVel = (int16_t)(a0->xVel + (((int32_t)cos * d2) >> 8));
    a0->yVel = (int16_t)(a0->yVel + (((int32_t)sin * d2) >> 8));
    a0->status |= STATUS_INAIR;
    a0->status &= (uint8_t)~STATUS_PUSH;
    a0->jumping = 1;
    a0->stickToConvex = 0;
    a0->yRadius = a0->defaultYRadius;
    a0->xRadius = a0->defaultXRadius;
    if (a0->status & STATUS_ROLL) {
        a0->status |= STATUS_ROLLJUMP; // Sonic_RollJump: saltar rodando bloquea el control en el aire
        return true;
    }
    a0->yRadius = 0xE;
    a0->xRadius = 7;
    a0->anim = 2;
    a0->status |= STATUS_ROLL;
    addY(-((int8_t)a0->yRadius - (int8_t)a0->defaultYRadius));
    return true;
}

static void Sonic_JumpHeight(void)
{
    if (a0->jumping) {
        int16_t d1 = -0x400;
        if (a0->status & STATUS_UNDERWATER)
            d1 = -0x200;
        if (d1 <= a0->yVel)
            return; // Sonic_ShieldMoves (insta-shield y escudos: pendiente)
        if (!(s_g->held & BTN_ABC))
            a0->yVel = d1; // soltar el boton corta el salto
        return;
    }
    // Sonic_UpVelCap
    if (!a0->spinDashFlag && a0->yVel < -0xFC0)
        a0->yVel = -0xFC0;
}

static void Player_SlopeResist(void)
{
    if ((uint8_t)(a0->angle + 0x60) >= 0xC0)
        return;
    int16_t sin, cos;
    getSineCosine(a0->angle, &sin, &cos);
    int16_t d0 = (int16_t)(((int32_t)sin * 0x20) >> 8);
    if (a0->groundVel == 0) {
        if ((d0 < 0 ? -d0 : d0) >= 0xD)
            a0->groundVel = (int16_t)(a0->groundVel + d0);
        return;
    }
    if (a0->groundVel > 0 && d0 == 0)
        return;
    a0->groundVel = (int16_t)(a0->groundVel + d0);
}

static void Player_RollRepel(void)
{
    if ((uint8_t)(a0->angle + 0x60) >= 0xC0)
        return;
    int16_t sin, cos;
    getSineCosine(a0->angle, &sin, &cos);
    int32_t d0 = ((int32_t)sin * 0x50) >> 8;
    if (a0->groundVel >= 0) {
        if (d0 < 0)
            d0 >>= 2;
    } else {
        if (d0 >= 0)
            d0 >>= 2;
    }
    a0->groundVel = (int16_t)(a0->groundVel + (int16_t)d0);
}

static void Player_SlopeRepel(void)
{
    if (a0->stickToConvex)
        return;
    if (a0->moveLock) {
        a0->moveLock--;
        return;
    }
    if ((uint8_t)(a0->angle + 0x18) < 0x30)
        return;
    int16_t gv = a0->groundVel;
    if ((uint16_t)(gv < 0 ? -gv : gv) >= 0x280)
        return;
    a0->moveLock = 30;
    uint8_t d0 = (uint8_t)(a0->angle + 0x30);
    if (d0 >= 0x60) {
        a0->status |= STATUS_INAIR; // demasiado inclinado: caerse
        return;
    }
    if (d0 >= 0x30)
        a0->groundVel = (int16_t)(a0->groundVel + 0x80);
    else
        a0->groundVel = (int16_t)(a0->groundVel - 0x80);
}

static void Player_JumpAngle(void)
{
    uint8_t d0 = a0->angle;
    if (d0 != 0) {
        if ((int8_t)d0 >= 0)
            d0 = (d0 < 2) ? 0 : (uint8_t)(d0 - 2);
        else
            d0 = ((unsigned)d0 + 2 > 0xFF) ? 0 : (uint8_t)(d0 + 2);
        a0->angle = d0;
    }
    // Player_JumpFlip: volteretas (resortes y otros objetos)
    uint8_t fa = a0->flipAngle;
    if (!fa)
        return;
    bool right = a0->groundVel >= 0;
    if (!right && (int8_t)a0->flipType < 0)
        right = true;
    if (right) {
        unsigned sum = (unsigned)fa + a0->flipSpeed;
        fa = (uint8_t)sum;
        if (sum > 0xFF) {
            if (a0->flipsRemaining-- == 0) { // subq.b #1 con carry: se acaban las vueltas
                a0->flipsRemaining = 0;
                fa = 0;
            }
        }
    } else {
        if (fa < a0->flipSpeed) {
            fa = (uint8_t)(fa - a0->flipSpeed);
            if (a0->flipsRemaining-- == 0) {
                a0->flipsRemaining = 0;
                fa = 0;
            }
        } else {
            fa = (uint8_t)(fa - a0->flipSpeed);
        }
    }
    a0->flipAngle = fa;
}

static void Player_TouchFloor(void)
{
    int8_t old = (int8_t)a0->yRadius;
    a0->yRadius = a0->defaultYRadius;
    a0->xRadius = a0->defaultXRadius;
    if (a0->status & STATUS_ROLL) {
        a0->status &= (uint8_t)~STATUS_ROLL;
        a0->anim = 0;
        int16_t d0 = (int16_t)(old - (int8_t)a0->defaultYRadius);
        if ((int8_t)(uint8_t)(a0->angle + 0x40) < 0)
            d0 = (int16_t)-d0;
        addY(d0);
    }
    a0->status &= (uint8_t)~(STATUS_INAIR | STATUS_PUSH | STATUS_ROLLJUMP);
    a0->jumping = 0;
    a0->flipAngle = 0;
    a0->flipType = 0;
    a0->flipsRemaining = 0;
    a0->scrollDelayCounter = 0;
    a0->doubleJumpFlag = 0;
}

static void Player_TouchFloor_Check_Spindash(void)
{
    if (a0->spinDashFlag) {
        // loc_121D8: solo limpia los bits de estado
        a0->status &= (uint8_t)~(STATUS_INAIR | STATUS_PUSH | STATUS_ROLLJUMP);
        a0->jumping = 0;
        a0->flipAngle = a0->flipType = a0->flipsRemaining = 0;
        a0->scrollDelayCounter = 0;
        a0->doubleJumpFlag = 0;
        return;
    }
    a0->anim = 0;
    Player_TouchFloor();
}

// Aterrizar con el angulo d3 (ramas comunes de SonicKnux_DoLevelCollision)
static void landSteep(uint8_t d3)
{
    Player_TouchFloor_Check_Spindash();
    a0->groundVel = a0->yVel;
    if ((int8_t)d3 < 0)
        a0->groundVel = (int16_t)-a0->groundVel;
}

static void landFlat(int16_t d1, uint8_t d3)
{
    addY(d1);
    a0->angle = d3;
    a0->yVel = 0;
    a0->groundVel = a0->xVel;
    Player_TouchFloor_Check_Spindash();
}

static void SonicKnux_DoLevelCollision(void)
{
    setCollisionAddr();
    int d5 = a0->lrbSolidBit;
    uint8_t dir = (uint8_t)((getArcTan(a0->xVel, a0->yVel) - 0x20) & 0xC0);
    uint8_t d3;
    int16_t d1, d0;
    switch (dir) {
    case 0x00: // cayendo
        if ((d1 = CheckLeftWallDist(d5)) < 0) {
            addX(-d1);
            a0->xVel = 0;
        }
        if ((d1 = CheckRightWallDist(d5)) < 0) {
            addX(d1);
            a0->xVel = 0;
        }
        d1 = Sonic_CheckFloor(&d0, &d3);
        if (d1 >= 0)
            return;
        {
            int8_t d2 = (int8_t)-(int8_t)(uint8_t)(hiByte(a0->yVel) + 8);
            if (!((int8_t)d1 >= d2) && (int8_t)d0 < d2)
                return;
        }
        a0->angle = d3;
        addY(d1);
        if (((uint8_t)(d3 + 0x20)) & 0x40) { // pendiente muy inclinada
            a0->xVel = 0;
            if (a0->yVel > 0xFC0)
                a0->yVel = 0xFC0;
            landSteep(d3);
        } else if (((uint8_t)(d3 + 0x10)) & 0x20) { // inclinada
            a0->yVel = (int16_t)(a0->yVel >> 1);
            landSteep(d3);
        } else { // plana
            a0->yVel = 0;
            a0->groundVel = a0->xVel;
            Player_TouchFloor_Check_Spindash();
        }
        return;

    case 0x40: // Player_HitLeftWall
        if ((d1 = CheckLeftWallDist(d5)) < 0) {
            addX(-d1);
            a0->xVel = 0;
            a0->groundVel = a0->yVel;
        }
        d1 = Sonic_CheckCeiling(d5, &d3); // Player_HitCeiling
        if (d1 < 0) {
            d1 = (int16_t)-d1;
            if ((uint16_t)d1 < 0x14) {
                addY(d1);
                if (a0->yVel < 0)
                    a0->yVel = 0;
                return;
            }
            if ((d1 = CheckRightWallDist(d5)) < 0) {
                addX(d1);
                a0->xVel = 0;
            }
            return;
        }
        if (a0->yVel < 0)
            return;
        d1 = Sonic_CheckFloor(&d0, &d3);
        if (d1 < 0)
            landFlat(d1, d3);
        return;

    case 0x80: // Player_HitCeilingAndWalls
        if ((d1 = CheckLeftWallDist(d5)) < 0) {
            addX(-d1);
            a0->xVel = 0;
        }
        if ((d1 = CheckRightWallDist(d5)) < 0) {
            addX(d1);
            a0->xVel = 0;
        }
        d1 = Sonic_CheckCeiling(d5, &d3);
        if (d1 >= 0)
            return;
        addY(-d1);
        if (((uint8_t)(d3 + 0x20)) & 0x40) { // techo inclinado: se pega a el
            a0->angle = d3;
            landSteep(d3);
        } else {
            a0->yVel = 0;
        }
        return;

    default: // 0xC0, loc_12102: moviendose a la derecha
        if ((d1 = CheckRightWallDist(d5)) < 0) {
            addX(d1);
            a0->xVel = 0;
            a0->groundVel = a0->yVel;
        }
        d1 = Sonic_CheckCeiling(d5, &d3);
        if (d1 < 0) {
            addY(-d1);
            if (a0->yVel < 0)
                a0->yVel = 0;
            return;
        }
        if (a0->yVel < 0)
            return;
        d1 = Sonic_CheckFloor(&d0, &d3);
        if (d1 < 0)
            landFlat(d1, d3);
        return;
    }
}

static void MoveSprite(void) // con gravedad
{
    a0->xPos += (int32_t)a0->xVel << 8;
    int16_t yv = a0->yVel;
    a0->yVel = (int16_t)(a0->yVel + 0x38);
    a0->yPos += (int32_t)yv << 8;
}

static void MoveSprite2(void) // sin gravedad
{
    a0->xPos += (int32_t)a0->xVel << 8;
    a0->yPos += (int32_t)a0->yVel << 8;
}

static const int16_t kSpindashSpeeds[9] = {0x800, 0x880, 0x900, 0x980, 0xA00, 0xA80, 0xB00, 0xB80, 0xC00};

// SonicKnux_Spindash: devuelve true si tomo el control del cuadro (addq.l #4,sp en el original)
static bool SonicKnux_Spindash(void)
{
    if (!a0->spinDashFlag) {
        if (a0->anim != 8)
            return false;
        if (!(s_g->pressed & BTN_ABC))
            return false;
        a0->anim = 9;
        a0->spinDashFlag = 1;
        a0->spinDashCounter = 0;
        Player_LevelBound();
        Player_AnglePos();
        return true;
    }
    if (!(s_g->held & BTN_DOWN)) { // soltar abajo: salir disparado
        a0->yRadius = 0xE;
        a0->xRadius = 7;
        a0->anim = 2;
        addY(5);
        a0->spinDashFlag = 0;
        a0->groundVel = kSpindashSpeeds[(a0->spinDashCounter >> 8) & 0xFF];
        uint16_t d0 = (uint16_t)(((uint16_t)(a0->groundVel - 0x800) * 2) & 0x1F00);
        s_g->cam.hScrollFrameOffset = (uint16_t)(0x2000 - d0); // la camara se queda atras un momento
        if (a0->status & STATUS_FACING)
            a0->groundVel = (int16_t)-a0->groundVel;
        a0->status |= STATUS_ROLL;
    } else { // loc_11D16: cargar
        if (a0->spinDashCounter) {
            uint16_t d0 = a0->spinDashCounter >> 5;
            a0->spinDashCounter = (uint16_t)(a0->spinDashCounter - d0);
        }
        if (s_g->pressed & BTN_ABC) {
            a0->anim = 9;
            a0->prevAnim = 0; // move.w #9<<8,anim(a0): reiniciar la animacion
            a0->spinDashCounter = (uint16_t)(a0->spinDashCounter + 0x200);
            if (a0->spinDashCounter >= 0x800)
                a0->spinDashCounter = 0x800;
        }
    }
    // loc_11D5E
    cameraBiasRecover();
    Player_LevelBound();
    Player_AnglePos();
    return true;
}

// ---- Modos ---------------------------------------------------------------------------------------------------------

static void Sonic_MdNormal(void)
{
    if (SonicKnux_Spindash())
        return;
    if (Sonic_Jump())
        return;
    Player_SlopeResist();
    Sonic_Move();
    SonicKnux_Roll();
    Player_LevelBound();
    MoveSprite2();
    Player_AnglePos();
    Player_SlopeRepel();
}

static void Sonic_MdAir(void) // tambien Sonic_MdJump: son iguales
{
    Sonic_JumpHeight();
    Sonic_ChgJumpDir();
    Player_LevelBound();
    MoveSprite();
    if (a0->status & STATUS_UNDERWATER)
        a0->yVel = (int16_t)(a0->yVel - 0x28);
    Player_JumpAngle();
    SonicKnux_DoLevelCollision();
}

// Sonic_Water: cambia la fisica al cruzar la superficie y cuenta el aire
static void Sonic_Water(void)
{
    if (!s_g->waterLevel)
        return;
    if (s_g->waterLevel < Y_POS) { // bajo el agua
        if (a0->status & STATUS_UNDERWATER) {
            if (a0->airTimer == 0) { // un segundo menos de aire; sin aire se ahoga
                a0->airTimer = 60;
                if (a0->airLeft && --a0->airLeft == 0) {
                    playerKill(s_g);
                    a0->yVel = 0;
                    a0->xVel = 0;
                    a0->groundVel = 0;
                }
            }
            a0->airTimer--;
            return;
        }
        a0->status |= STATUS_UNDERWATER;
        a0->airLeft = 30;
        a0->airTimer = 60;
        a0->maxSpeed = 0x300;
        a0->acceleration = 6;
        a0->deceleration = 0x40;
        a0->xVel = (int16_t)(a0->xVel >> 1);
        a0->yVel = (int16_t)(a0->yVel >> 2);
        return;
    }
    if (!(a0->status & STATUS_UNDERWATER))
        return;
    a0->status &= (uint8_t)~STATUS_UNDERWATER;
    a0->airLeft = 30;
    a0->maxSpeed = 0x600;
    a0->acceleration = 0xC;
    a0->deceleration = 0x80;
    if (a0->routine != PR_HURT && a0->yVel >= -0x400)
        a0->yVel = (int16_t)(a0->yVel * 2);
    if (a0->yVel < -0x1000)
        a0->yVel = -0x1000;
}

static void Sonic_MdRoll(void)
{
    if (!a0->spinDashFlag && Sonic_Jump())
        return;
    Player_RollRepel();
    Sonic_RollSpeed();
    Player_LevelBound();
    MoveSprite2();
    Player_AnglePos();
    Player_SlopeRepel();
}

// ---- Animacion (Animate_Sonic) -------------------------------------------------------------------------------------

static void runScript(const uint8_t *sc, size_t len) // loc_1265A
{
    uint8_t d1 = a0->animFrame;
    if ((size_t)d1 + 1 >= len)
        return;
    uint8_t d0 = sc[1 + d1];
    if (d0 < 0xFC) {
        a0->mappingFrame = d0;
        a0->animFrame++;
        return;
    }
    if (d0 == 0xFF) {
        a0->animFrame = 0;
        a0->mappingFrame = sc[1];
        a0->animFrame++;
        return;
    }
    if (d0 == 0xFE && (size_t)d1 + 2 < len) {
        uint8_t n = sc[2 + d1];
        a0->animFrame = (uint8_t)(a0->animFrame - n);
        d1 = (uint8_t)(d1 - n);
        a0->mappingFrame = sc[1 + d1];
        a0->animFrame++;
        return;
    }
    if (d0 == 0xFD && (size_t)d1 + 2 < len)
        a0->anim = sc[2 + d1];
}

static void Animate_Sonic(const SpriteSet *spr)
{
    uint8_t d0 = a0->anim;
    if (d0 != a0->prevAnim) {
        a0->prevAnim = d0;
        a0->animFrame = 0;
        a0->animFrameTimer = 0;
        a0->status &= (uint8_t)~STATUS_PUSH;
    }
    size_t len;
    const uint8_t *sc = spriteAnimScript(spr, d0, &len);
    if (!sc)
        return;
    uint8_t dur = sc[0];
    if ((int8_t)dur >= 0) { // animacion normal
        a0->renderFlags = (uint8_t)((a0->renderFlags & 0xFC) | (a0->status & 1));
        if (--a0->animFrameTimer >= 0)
            return;
        a0->animFrameTimer = (int8_t)dur;
        runScript(sc, len);
        return;
    }
    if (dur == 0xFF) { // caminar / correr: el cuadro depende del angulo y el tiempo de la velocidad
        if (a0->flipAngle && !(a0->flipType & 0x7F)) { // Anim_Tumble
            uint8_t fa = a0->flipAngle;
            if (!(a0->status & 1)) {
                a0->renderFlags &= 0xFC;
                fa = (uint8_t)(fa + 0x0B);
            } else {
                a0->renderFlags |= 3;
                fa = (uint8_t)(0x8F - fa);
            }
            a0->mappingFrame = (uint8_t)(0x31 + fa / 0x16);
            a0->animFrameTimer = 0;
            return;
        }
        uint8_t ang = a0->angle, d1 = 0;
        if ((int8_t)ang > 0)
            ang--;
        uint8_t d2 = a0->status & 1;
        if (!d2)
            ang = (uint8_t)~ang;
        ang = (uint8_t)(ang + 0x10);
        if ((int8_t)ang < 0)
            d1 = 3;
        a0->renderFlags = (uint8_t)((a0->renderFlags & 0xFC) | (d2 ^ d1));
        if (a0->status & STATUS_PUSH)
            goto push;
        {
            uint8_t off = (uint8_t)((ang >> 4) & 6);
            int16_t speed = a0->groundVel < 0 ? (int16_t)-a0->groundVel : a0->groundVel;
            int anim;
            if ((uint16_t)speed >= 0x600) {
                anim = 1; // correr
                off = (uint8_t)(off * 2);
            } else {
                anim = 0; // caminar
                off = (uint8_t)(off * 4);
            }
            const uint8_t *s2 = spriteAnimScript(spr, anim, &len);
            if (!s2)
                return;
            uint8_t f = ((size_t)a0->animFrame + 1 < len) ? s2[1 + a0->animFrame] : 0xFF;
            if (f == 0xFF) {
                a0->animFrame = 0;
                f = s2[1];
            }
            a0->mappingFrame = (uint8_t)(f + off);
            if (--a0->animFrameTimer >= 0)
                return;
            int16_t t = (int16_t)(0x800 - speed);
            if (t < 0)
                t = 0;
            a0->animFrameTimer = (int8_t)(t >> 8);
            a0->animFrame++;
        }
        return;
    }
    // $FE / $FD: rodar (loc_12A2A)
    a0->renderFlags = (uint8_t)((a0->renderFlags & 0xFC) | (a0->status & 1));
    if (--a0->animFrameTimer >= 0)
        return;
    {
        int16_t speed = a0->groundVel < 0 ? (int16_t)-a0->groundVel : a0->groundVel;
        const uint8_t *s2 = spriteAnimScript(spr, (uint16_t)speed >= 0x600 ? 3 : 2, &len);
        int16_t t = (int16_t)(0x400 - speed);
        if (t < 0)
            t = 0;
        a0->animFrameTimer = (int8_t)(t >> 8);
        if (s2)
            runScript(s2, len);
    }
    return;

push: // loc_12A72
    if (--a0->animFrameTimer >= 0)
        return;
    {
        int16_t d2 = a0->groundVel;
        if (d2 >= 0)
            d2 = (int16_t)-d2;
        d2 = (int16_t)(d2 + 0x800);
        if (d2 < 0)
            d2 = 0;
        a0->animFrameTimer = (int8_t)(d2 >> 6);
        const uint8_t *s2 = spriteAnimScript(spr, 4, &len);
        if (s2)
            runScript(s2, len);
    }
}

// ---- Camara (MoveCameraX / MoveCameraY) ----------------------------------------------------------------------------

static void Sonic_RecordPos(void)
{
    Camera *c = &s_g->cam;
    c->posTable[c->posTableIndex >> 2].x = X_POS;
    c->posTable[c->posTableIndex >> 2].y = Y_POS;
    c->posTableIndex = (uint8_t)(c->posTableIndex + 4);
}

static void MoveCameraX(void)
{
    Camera *c = &s_g->cam;
    int16_t d0;
    if (c->hScrollFrameOffset) {
        c->hScrollFrameOffset = (uint16_t)(c->hScrollFrameOffset - 0x100);
        uint8_t d1 = (uint8_t)(((c->hScrollFrameOffset >> 8) << 2) + 4);
        uint8_t idx = (uint8_t)(c->posTableIndex - d1);
        d0 = (int16_t)(c->posTable[idx >> 2].x & 0x7FFF);
    } else {
        d0 = X_POS;
    }
    d0 = (int16_t)(d0 - c->x - (0x90 - CAM_X_OFFSET));
    int16_t nx;
    if (d0 < 0) {
        if (d0 < -0x18)
            d0 = -0x18;
        nx = (int16_t)(c->x + d0);
        if (nx <= c->minX)
            nx = c->minX;
    } else {
        d0 = (int16_t)(d0 - 0x10);
        if (d0 < 0)
            return;
        if ((uint16_t)d0 >= 0x18)
            d0 = 0x18;
        nx = (int16_t)(c->x + d0);
        if (nx >= c->maxX)
            nx = c->maxX;
    }
    c->x = nx;
}

static void MoveCameraY(void)
{
    Camera *c = &s_g->cam;
    int16_t d0 = (int16_t)(Y_POS - c->y + CAM_Y_OFFSET);
    if (a0->status & STATUS_ROLL)
        d0 = (int16_t)(d0 - 5);
    uint16_t d3 = c->distanceFromTop;
    int16_t speed; // en 8.8
    int16_t limit;
    if (a0->status & STATUS_INAIR) {
        int32_t v = (int32_t)(uint16_t)(d0 + 0x20) - d3;
        if (v < 0) {
            d0 = (int16_t)v;
        } else if (v - 0x40 >= 0) {
            d0 = (int16_t)(v - 0x40);
        } else {
            return; // dentro de la ventana
        }
        speed = 0x1800;
        limit = 0x18;
    } else {
        d0 = (int16_t)(d0 - d3);
        if (d0 == 0)
            return;
        if (d3 == 0x60) {
            int16_t gv = a0->groundVel < 0 ? (int16_t)-a0->groundVel : a0->groundVel;
            if ((uint16_t)gv >= 0x800) {
                speed = 0x1800;
                limit = 0x18;
            } else {
                speed = 0x600;
                limit = 6;
            }
        } else {
            speed = 0x200;
            limit = 2;
        }
    }
    int16_t ny;
    if (d0 > limit)
        ny = (int16_t)(c->y + (speed >> 8));
    else if (d0 < -limit)
        ny = (int16_t)(c->y - (speed >> 8));
    else
        ny = (int16_t)(c->y + d0);
    if (ny > c->y || (ny == c->y && d0 >= 0)) {
        if (ny >= c->maxY)
            ny = c->maxY;
    } else {
        if (ny <= c->minY)
            ny = c->minY;
    }
    c->y = ny;
}

// ---- API -----------------------------------------------------------------------------------------------------------

static void initPlayer(Player *p, const Level *lv)
{
    memset(p, 0, sizeof(*p));
    // Sonic_Init
    p->yRadius = p->defaultYRadius = 0x13;
    p->xRadius = p->defaultXRadius = 9;
    p->maxSpeed = 0x600;
    p->acceleration = 0xC;
    p->deceleration = 0x80;
    p->topSolidBit = 0xC;
    p->lrbSolidBit = 0xD;
    p->flipSpeed = 4;
    p->xPos = (int32_t)((uint32_t)lv->startX << 16);
    p->yPos = (int32_t)((uint32_t)lv->startY << 16);
    p->anim = 5;
    p->prevAnim = 0xFF;
}

static void respawn(void)
{
    initPlayer(a0, g_col.level);
    s_g->died = false;
}

// AIZ1_Resize + Resize_MaxYFromX: los limites de la camara cambian segun avanzas por el nivel. Todas las entradas de
// word_1C60A traen el bit 15, asi que el limite inferior se aplica de inmediato.
static void aiz1Resize(Camera *c)
{
    static const uint16_t kMaxY[6][2] = {{0x8390, 0x1650}, {0x83B0, 0x1B00}, {0x8430, 0x2000},
                                         {0x84C0, 0x2B00}, {0x83B0, 0x2D80}, {0x82E0, 0xFFFF}};
    uint16_t camX = (uint16_t)(c->x - CAM_X_OFFSET); // Camera_X_pos de la Mega Drive
    if (c->resizeRoutine >= 4) {
        int i = 0;
        while (camX > kMaxY[i][1])
            i++;
        c->mdMaxY = (int16_t)(kMaxY[i][0] & 0x7FFF);
    }
    switch (c->resizeRoutine) {
    case 0:
        if (camX >= 0x1000) {
            c->mdMinX = (int16_t)camX;
            if (camX >= 0x1308)
                c->resizeRoutine = 2;
        }
        break;
    case 2:
        c->mdMinX = 0x1308;
        if (camX >= 0x1400)
            c->resizeRoutine = 4;
        break;
    case 4:
        c->mdMinY = 0;
        if (camX >= 0x2C00)
            c->mdMinY = 0x2E0;
        if (camX >= 0x2D80) {
            c->mdMinX = 0x2D80;
            c->resizeRoutine = 6;
        }
        break;
    case 6:
        c->mdMinX = (int16_t)camX;
        if (camX >= 0x2E00)
            c->resizeRoutine = 8;
        break;
    default:
        c->mdMinX = (int16_t)camX;
        break;
    }
    // limites de la pantalla de la DS (mismo borde izquierdo y mismo borde inferior que la Mega Drive)
    c->minX = (int16_t)(c->mdMinX + CAM_X_OFFSET);
    c->maxX = (int16_t)(c->mdMaxX + (MD_W - DS_W));
    c->minY = (int16_t)(c->mdMinY + CAM_Y_OFFSET);
    c->maxY = (int16_t)(c->mdMaxY + (MD_H - DS_H));
}

void gameInit(Game *g, const Level *lv)
{
    memset(g, 0, sizeof(*g));
    g_col.level = lv;
    initPlayer(&g->sonic, lv);
    g->waterLevel = lv->waterLevel;
    g->sonic.airLeft = 30;
    Camera *c = &g->cam;
    // Limites originales (Mega Drive) y los de la pantalla de la DS, que muestran el mismo borde derecho e inferior
    int levelW = lv->w[LAYER_FG] * 128;
    c->mdMinX = (int16_t)lv->camMinX;
    c->mdMaxX = (int16_t)(lv->camMaxX < levelW - MD_W ? lv->camMaxX : levelW - MD_W);
    c->mdMinY = (int16_t)lv->camMinY;
    c->mdMaxY = (int16_t)lv->camMaxY;
    c->minX = (int16_t)(c->mdMinX + CAM_X_OFFSET);
    c->maxX = (int16_t)(c->mdMaxX + (MD_W - DS_W));
    c->minY = (int16_t)(c->mdMinY + CAM_Y_OFFSET);
    c->maxY = (int16_t)(c->mdMaxY + (MD_H - DS_H));
    c->distanceFromTop = 0x60;
    c->x = (int16_t)(lv->startX - (0xA0 - CAM_X_OFFSET));
    c->y = (int16_t)(lv->startY - (0x60 - CAM_Y_OFFSET));
    if (c->x < c->minX) c->x = c->minX;
    if (c->x > c->maxX) c->x = c->maxX;
    if (c->y < c->minY) c->y = c->minY;
    if (c->y > c->maxY) c->y = c->maxY;
    for (int i = 0; i < 64; i++) {
        c->posTable[i].x = (int16_t)lv->startX;
        c->posTable[i].y = (int16_t)lv->startY;
    }
}

// Load_Starpost_Settings: Sonic y la camara en el punto de control
void gameRestoreCheckpoint(Game *g, int x, int y, int camX, int camY, int resize)
{
    g->sonic.xPos = (int32_t)((uint32_t)(uint16_t)x << 16);
    g->sonic.yPos = (int32_t)((uint32_t)(uint16_t)y << 16);
    Camera *c = &g->cam;
    c->resizeRoutine = (uint8_t)resize;
    aiz1Resize(c);
    c->x = (int16_t)camX;
    c->y = (int16_t)camY;
    if (c->x < c->minX) c->x = c->minX;
    if (c->x > c->maxX) c->x = c->maxX;
    if (c->y < c->minY) c->y = c->minY;
    if (c->y > c->maxY) c->y = c->maxY;
    for (int i = 0; i < 64; i++) {
        c->posTable[i].x = (int16_t)x;
        c->posTable[i].y = (int16_t)y;
    }
}

// Kill_Character
void playerKill(Game *g)
{
    Game *sg = s_g;
    Player *sa = a0;
    s_g = g;
    a0 = &g->sonic;
    if (a0->routine != PR_DEAD && a0->routine != PR_RESTART) {
        a0->objectControl = 0;
        a0->routine = PR_DEAD;
        Player_TouchFloor();
        a0->status |= STATUS_INAIR;
        a0->yVel = -0x700;
        a0->xVel = 0;
        a0->groundVel = 0;
        a0->anim = 0x18;
        a0->invuln = 0;
        a0->visible = 1; // la muerte nunca parpadea
        a0->ridingObj = 0;
        a0->status &= (uint8_t)~STATUS_ONOBJ;
    }
    s_g = sg;
    a0 = sa;
}

// HurtCharacter (con anillos): rebote hacia atras y 2 segundos de invulnerabilidad
void playerHurt(Game *g, int srcX)
{
    Game *sg = s_g;
    Player *sa = a0;
    s_g = g;
    a0 = &g->sonic;
    a0->routine = PR_HURT;
    Player_TouchFloor();
    a0->status |= STATUS_INAIR;
    a0->yVel = -0x400;
    a0->xVel = -0x200;
    if (X_POS >= srcX)
        a0->xVel = (int16_t)-a0->xVel;
    a0->groundVel = 0;
    a0->anim = 0x1A;
    a0->invuln = 120;
    a0->ridingObj = 0;
    a0->status &= (uint8_t)~STATUS_ONOBJ;
    s_g = sg;
    a0 = sa;
}

void playerTouchFloor(Game *g)
{
    Game *sg = s_g;
    Player *sa = a0;
    s_g = g;
    a0 = &g->sonic;
    Player_TouchFloor();
    s_g = sg;
    a0 = sa;
}

void gameStep(Game *g, const SpriteSet *spr, uint8_t held)
{
    s_g = g;
    a0 = &g->sonic;
    g->pressed = (uint8_t)(held & ~g->held);
    g->held = held;

    a0->visible = 1;
    if (a0->routine == PR_HURT) {
        // loc_122BE
        MoveSprite2();
        a0->yVel = (int16_t)(a0->yVel + 0x30);
        if (a0->status & STATUS_UNDERWATER)
            a0->yVel = (int16_t)(a0->yVel - 0x20);
        if ((int16_t)(g->cam.mdMaxY + 0xE0) < Y_POS) {
            playerKill(g);
        } else {
            SonicKnux_DoLevelCollision();
            if (!(a0->status & STATUS_INAIR)) {
                a0->yVel = a0->xVel = a0->groundVel = 0;
                a0->anim = 0;
                a0->routine = PR_NORMAL;
                a0->invuln = 120;
                a0->spinDashFlag = 0;
            }
        }
        Player_LevelBound();
        Sonic_RecordPos();
        Animate_Sonic(spr);
    } else if (a0->routine == PR_DEAD) {
        // loc_12390 / sub_123C2: cae sin control y la camara se queda quieta
        a0->spinDashFlag = 0;
        MoveSprite();
        Sonic_RecordPos();
        Animate_Sonic(spr);
        if (Y_POS > g->cam.y - CAM_Y_OFFSET + 0x100) {
            a0->routine = PR_RESTART;
            a0->deadTimer = 60;
        }
        if (g->objectsHook)
            g->objectsHook(g, g->hookCtx);
        return;
    } else if (a0->routine == PR_RESTART) {
        if (--a0->deadTimer == 0)
            g->restart = true;
        if (g->objectsHook)
            g->objectsHook(g, g->hookCtx);
        return;
    } else {
    // Sonic_Control
    Sonic_Water();
    if (a0->objectControl & 1) {
        a0->doubleJumpFlag = 0; // un objeto lo lleva (enredadera...): no hay control ni colision con el suelo
    } else {
        switch (a0->status & (STATUS_INAIR | STATUS_ROLL)) {
        case 0: Sonic_MdNormal(); break;
        case STATUS_INAIR: Sonic_MdAir(); break;
        case STATUS_ROLL: Sonic_MdRoll(); break;
        default: Sonic_MdAir(); break; // Sonic_MdJump
        }
    }
    Sonic_RecordPos();
    a0->nextTilt = g_col.primaryAngle;
    a0->tilt = g_col.secondaryAngle;
    if (!(a0->objectControl & 2))
        Animate_Sonic(spr);
    // Sonic_Display: parpadeo mientras dura la invulnerabilidad
    if (a0->invuln) {
        uint8_t d0 = a0->invuln--;
        a0->visible = (d0 >> 2) & 1;
    }
    }

    if (g->died) { // Kill_Character: por ahora reaparecer al inicio
        respawn();
        Camera *c = &g->cam;
        c->x = (int16_t)(X_POS - (0xA0 - CAM_X_OFFSET));
        c->y = (int16_t)(Y_POS - (0x60 - CAM_Y_OFFSET));
        if (c->x < c->minX) c->x = c->minX;
        if (c->y > c->maxY) c->y = c->maxY;
        c->hScrollFrameOffset = 0;
        return;
    }

    if (g->objectsHook)
        g->objectsHook(g, g->hookCtx);

    // Do_ResizeEvents y DeformBgLayer
    aiz1Resize(&g->cam);
    MoveCameraX();
    MoveCameraY();
}
