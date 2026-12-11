// Prueba en PC de la fisica: entradas guiadas, imprime el estado cada N cuadros.
//   cc -O2 -Isource -o test_player tools/test_player.c source/player.c source/collision.c source/level.c source/sprite.c source/world.c
//   ./test_player nitrofs
#include <stdio.h>
#include "collision.h"
#include "level.h"
#include "player.h"
#include "sprite.h"
#include "world.h"

static World world; static Level lv; static SpriteSet spr; static Game g;
static void show(const char *what, int f)
{
    const Player *p = &g.sonic;
    printf("%-10s f=%4d x=%5d y=%4d xv=%6d yv=%6d gv=%6d ang=%02X st=%02X anim=%02X fr=%02X cam=%d,%d\n", what, f,
           playerX(p), playerY(p), p->xVel, p->yVel, p->groundVel, p->angle, p->status, p->anim, p->mappingFrame,
           g.cam.x, g.cam.y);
}
static void run(const char *what, int n, uint8_t in, int every)
{
    static int f = 0;
    for (int i = 0; i < n; i++, f++) {
        gameStep(&g, &spr, in);
        worldStep(&world, &g);
        if (i % every == 0 || i == n - 1) show(what, f);
    }
}
int main(int argc, char **argv)
{
    char err[128], path[256];
    snprintf(path, sizeof path, "%s/common", argv[1]);
    if (!tablesLoad(path, err, sizeof err)) { puts(err); return 1; }
    snprintf(path, sizeof path, "%s/levels", argv[1]);
    if (!levelLoad(&lv, path, "aiz1", err, sizeof err)) { puts(err); return 1; }
    snprintf(path, sizeof path, "%s/sprites", argv[1]);
    if (!spriteLoad(&spr, path, "sonic", err, sizeof err)) { puts(err); return 1; }
    gameInit(&g, &lv);
    worldInit(&world, &lv);
    show("init", 0);
    run("idle", 60, 0, 10);
    run("derecha", 180, BTN_RIGHT, 20);
    run("salto", 60, BTN_RIGHT | BTN_A, 6);
    run("derecha", 120, BTN_RIGHT, 20);
    run("izquierda", 120, BTN_LEFT, 20);
    run("agachado", 20, BTN_DOWN, 10);
    run("spindash", 40, BTN_DOWN | BTN_A, 10);
    run("suelta", 120, 0, 10);
    printf("anillos: %d de %d, objetos: %d\n", world.ringCount, lv.numRings, lv.numObjs);
    return 0;
}
