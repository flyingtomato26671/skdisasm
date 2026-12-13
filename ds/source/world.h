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
enum { SET_RING, SET_SPRING_V, SET_SPRING_H, SET_SPIKES_V, SET_SPIKES_H, SET_PLANT, SET_PLATFORM, SET_STARPOST, SET_COLLAPSE, SET_MONITOR, SET_ROCK, SET_CORK, SET_VINE,
       SET_COUNT };

typedef struct {
    int16_t x, y;      // posicion del centro en el mundo
    uint8_t set, frame;
    uint8_t pal;       // linea de paleta que se suma a la de la pieza
    uint8_t hflip, vflip;
    uint8_t front;     // se dibuja delante de todo (plantas de primer plano)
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
    int16_t hx, hy;         // enredadera: posicion del asa en el cuadro anterior
} Obj;

#define MAX_SPILL 32
#define MAX_FRAGS 48
#define MAX_ICONS 4
#define MAX_DEBRIS 24

// Trozo de roca que cae (loc_1FC24)
typedef struct {
    bool used;
    int32_t x, y;        // 16.16
    int16_t xVel, yVel;
    uint8_t frame, timer; // cuadro 3..6 y cuenta atras de la animacion
    uint8_t set, pal;     // sprite set y paleta con que se dibuja
    bool spin;            // anima los cuadros 3..6 (roca) o queda fijo (corcho)
} Debris;

// Icono que sube al romper un monitor y da su premio al llegar arriba (Obj_MonitorContents)
typedef struct {
    bool used, given;
    uint8_t kind, timer;
    int16_t x;
    int32_t y;   // 16.16
    int16_t yVel;
} Icon;

// Fragmento de una plataforma que se rompe (una pieza del mapeo)
typedef struct {
    bool used, falling;
    uint8_t flip;    // la plataforma estaba espejada
    int16_t x;
    int32_t y;       // 16.16
    int16_t yVel;
    uint8_t piece, timer;
} Frag;

// Bola que gira alrededor del poste de control al activarlo
typedef struct {
    bool used;
    int16_t x0, y0;
    uint8_t angle;
    int8_t timer;
    uint16_t layoutIdx;
} StarBall;

// Datos que sobreviven a la muerte (Save_Level_Data)
typedef struct {
    uint8_t lastPost;      // Last_star_post_hit
    int16_t x, y;
    int16_t camX, camY;    // en coordenadas de la DS
    uint8_t resize;
} Checkpoint;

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
    uint16_t vineAngle;               // AIZ_vine_angle: las enredaderas gigantes se balancean con este angulo
    Frag frag[MAX_FRAGS];
    Icon icon[MAX_ICONS];
    Debris debris[MAX_DEBRIS];
    uint8_t objBroken[1024];          // monitores ya rotos
    uint8_t extraFlags;               // Extra_life_flags: bit 1 = 100 anillos, bit 2 = 200
    uint8_t shield;                   // 0 ninguno, 1 fuego, 2 rayo, 3 burbuja (sin efectos extra todavia)
    uint16_t shoesTimer, invTimer;    // zapatillas y invencibilidad (cuadros)
    StarBall ball[2];
    Checkpoint cp;
    uint16_t oscBits, oscVal[16], oscVel[16]; // Oscillating_table
} World;

void worldInit(World *w, const Level *lv);
// Despues de worldInit, tras morir: devuelve el punto de control guardado y lo aplica a Sonic
void worldRestoreCheckpoint(World *w, Game *g, const Checkpoint *cp);
// Un cuadro: anima los anillos y prueba la colision con Sonic.
void worldStep(World *w, Game *g);
// Para Game.objectsHook
void worldHook(Game *g, void *ctx);
// Comandos de dibujo de lo que se ve con la camara en (camX, camY) (esquina de la pantalla de la DS).
int worldDraw(const World *w, int camX, int camY, DrawCmd *out, int max);

#endif
