// Anillos y objetos del nivel (Test_Ring_Collisions, Render_Rings y, mas adelante, el administrador de objetos).
// Sin libnds: se prueba en PC.
#ifndef WORLD_H
#define WORLD_H

#include <stdint.h>

#include "level.h"
#include "player.h"

#define MAX_RINGS 512

// Que sprite set usa cada comando de dibujo (main.c los carga en este orden)
enum { SET_RING, SET_COUNT };

typedef struct {
    int16_t x, y;      // posicion del centro en el mundo
    uint8_t set, frame;
    uint8_t pal;       // linea de paleta que se suma a la de la pieza
    uint8_t hflip, vflip;
} DrawCmd;

typedef struct {
    const Level *lv;
    uint16_t ringState[MAX_RINGS]; // 0 = activo, $FFFF = ya no esta, si no: (temporizador << 8) | cuadro del destello
    uint8_t ringsFrame, ringsTimer; // Rings_frame, Rings_frame_timer
    int ringCount;                  // Ring_count
    int lives;                      // Life_count
} World;

void worldInit(World *w, const Level *lv);
// Un cuadro: anima los anillos y prueba la colision con Sonic.
void worldStep(World *w, Game *g);
// Comandos de dibujo de lo que se ve con la camara en (camX, camY) (esquina de la pantalla de la DS).
int worldDraw(const World *w, int camX, int camY, DrawCmd *out, int max);

#endif
