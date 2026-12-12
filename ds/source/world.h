// Anillos y objetos del nivel (Test_Ring_Collisions, Render_Rings y, mas adelante, el administrador de objetos).
// Sin libnds: se prueba en PC.
#ifndef WORLD_H
#define WORLD_H

#include <stdbool.h>
#include <stdint.h>

#include "level.h"
#include "player.h"

#define MAX_RINGS 512

// Que sprite set usa cada comando de dibujo (main.c los carga en este orden)
enum { SET_RING, SET_SPRING_V, SET_SPRING_H, SET_SPIKES_V, SET_SPIKES_H, SET_COUNT };

typedef struct {
    int16_t x, y;      // posicion del centro en el mundo
    uint8_t set, frame;
    uint8_t pal;       // linea de paleta que se suma a la de la pieza
    uint8_t hflip, vflip;
} DrawCmd;

#define MAX_OBJECTS 48

typedef struct {
    bool used;
    uint16_t layoutIdx;     // indice en lv->objs (para no volver a cargarlo)
    uint8_t type, sub;
    uint8_t flags;          // render_flags/status del original: bit 0 = espejo, bit 1 = volteo vertical
    int16_t x, y;
    uint8_t routine;
    uint8_t side[2];        // PathSwap: de que lado de la linea estaba Sonic ($34)
    uint8_t standing;       // bit de status del objeto: Sonic esta encima
    uint8_t pushing;        // bit de status del objeto: Sonic lo empuja de lado
    uint8_t widthPx;        // width_pixels
    int16_t xPrev;          // posicion X antes de moverse (para llevar a Sonic encima)
    int16_t vel;            // velocidad / dato propio del objeto ($30)
    uint8_t anim, prevAnim, animFrame, animTimer, frame;
    uint8_t aux[4];         // datos propios de cada objeto
    int16_t bx, by;         // posicion base ($30, $32)
    uint16_t off;           // desplazamiento ($34)
    uint8_t wait, retract;  // $38 (espera) y $36 (volviendo)
    uint8_t heightPx;       // height_pixels
} Obj;

#define MAX_SPILL 32

// Obj_Bouncing_Ring: anillo que sale disparado al recibir un golpe
typedef struct {
    bool used;
    uint8_t routine;        // 2 = vuela, 6 = destello al recogerlo
    int32_t x, y;           // 16.16
    int16_t xVel, yVel;
    uint8_t frame, timer, sparkle; // cuadro mostrado, temporizador de animacion, indice del destello
} SpillRing;

typedef struct {
    const Level *lv;
    Obj objs[MAX_OBJECTS];
    uint8_t objLoaded[1024];   // bit 7 del respawn: el objeto esta cargado
    uint8_t objDestroyed[1024];
    uint16_t ringState[MAX_RINGS]; // 0 = activo, $FFFF = ya no esta, si no: (temporizador << 8) | cuadro del destello
    uint8_t ringsFrame, ringsTimer; // Rings_frame, Rings_frame_timer
    int ringCount;                  // Ring_count
    int lives;                      // Life_count
    SpillRing spill[MAX_SPILL];
    uint8_t spillCounter, spillFrame; // Ring_spill_anim_counter / _frame
    uint16_t spillAccum;              // Ring_spill_anim_accum
    uint8_t tick;                     // V_int_run_count
} World;

void worldInit(World *w, const Level *lv);
// Un cuadro: anima los anillos y prueba la colision con Sonic.
void worldStep(World *w, Game *g);
// Para Game.objectsHook
void worldHook(Game *g, void *ctx);
// Comandos de dibujo de lo que se ve con la camara en (camX, camY) (esquina de la pantalla de la DS).
int worldDraw(const World *w, int camX, int camY, DrawCmd *out, int max);

#endif
