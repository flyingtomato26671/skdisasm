// Sonic: traduccion de Sonic_Control (sonic3k.asm) y de la camara (MoveCameraX / MoveCameraY).
// No depende de libnds; se prueba en PC con tools/test_player.c.
#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
#include <stdint.h>

#include "level.h"
#include "sprite.h"

// Bits de status (sonic3k.constants.asm)
enum {
    STATUS_FACING = 1 << 0,    // mirando a la izquierda
    STATUS_INAIR = 1 << 1,
    STATUS_ROLL = 1 << 2,
    STATUS_ONOBJ = 1 << 3,
    STATUS_ROLLJUMP = 1 << 4,
    STATUS_PUSH = 1 << 5,
    STATUS_UNDERWATER = 1 << 6,
};

// Botones en el orden de la Mega Drive (Ctrl_1): arriba, abajo, izquierda, derecha, B, C, A, Start
enum {
    BTN_UP = 1 << 0,
    BTN_DOWN = 1 << 1,
    BTN_LEFT = 1 << 2,
    BTN_RIGHT = 1 << 3,
    BTN_B = 1 << 4,
    BTN_C = 1 << 5,
    BTN_A = 1 << 6,
    BTN_START = 1 << 7,
    BTN_ABC = BTN_A | BTN_B | BTN_C,
};

typedef struct {
    int32_t xPos, yPos;          // x_pos, y_pos: 16.16
    int16_t xVel, yVel;          // x_vel, y_vel: 8.8
    int16_t groundVel;           // ground_vel
    uint8_t angle;               // angle
    uint8_t status;              // status
    uint8_t yRadius, xRadius;    // y_radius, x_radius
    uint8_t defaultYRadius, defaultXRadius;
    uint8_t topSolidBit, lrbSolidBit;
    uint8_t routine;             // PR_*: normal, herido, muerto
    uint8_t invuln;              // invulnerability_timer: despues de un golpe
    uint8_t visible;             // si Sonic se dibuja este cuadro (parpadeo al estar invulnerable)
    uint16_t deadTimer;
    uint8_t ridingObj;           // 1 + indice del objeto sobre el que esta (interact), 0 = ninguno
    uint8_t highPriority;        // art_tile con high_priority: Sonic se dibuja delante de los tiles de prioridad alta
    uint8_t anim, prevAnim, animFrame;
    int8_t animFrameTimer;
    uint8_t mappingFrame;
    uint8_t objectControl;       // object_control: bit 0 = un objeto lo controla (sin Sonic_Control), bit 1 = tampoco se anima
    uint8_t renderFlags;         // bit 0 = espejo, bit 1 = volteado vertical
    uint8_t airLeft, airTimer;   // aire bajo el agua: segundos restantes y cuadros del segundo en curso
    uint16_t moveLock;           // move_lock
    uint8_t spinDashFlag;
    uint16_t spinDashCounter;
    uint8_t jumping;
    uint8_t stickToConvex;
    uint8_t flipAngle, flipType, flipsRemaining, flipSpeed;
    uint8_t scrollDelayCounter;
    uint8_t doubleJumpFlag;
    uint8_t nextTilt, tilt;
    uint8_t aiz1WallTimer;       // $41(a0): truco de paredes de AIZ1 en Player_WalkVertR
    uint16_t maxSpeed, acceleration, deceleration;
} Player;

typedef struct {
    int16_t x, y;                // Camera_X_pos, Camera_Y_pos (esquina de la pantalla de la DS)
    int16_t minX, maxX, minY, maxY;          // limites para la pantalla de la DS
    int16_t mdMinX, mdMaxX, mdMinY, mdMaxY;  // limites originales (Mega Drive), los usa Player_LevelBound
    uint16_t distanceFromTop;    // Distance_from_top ($60), cambia al mirar arriba/abajo
    uint16_t hScrollFrameOffset; // H_scroll_frame_offset: retraso de la camara despues del spindash
    uint8_t resizeRoutine;       // Dynamic_resize_routine (AIZ1_Resize)
    uint8_t posTableIndex;       // Pos_table_index
    struct { int16_t x, y; } posTable[64];
} Camera;

enum { PR_NORMAL = 0, PR_HURT = 1, PR_DEAD = 2, PR_RESTART = 3 };

typedef struct Game Game;
struct Game {
    Player sonic;
    Camera cam;
    uint8_t held, pressed;       // Ctrl_1_held_logical, Ctrl_1_pressed_logical
    int16_t waterLevel;          // Water_level (0 = sin agua)
    bool died;
    bool restart;                // la muerte termino: hay que reiniciar el nivel
    // Objetos del nivel: se ejecutan despues de Sonic y antes de la camara, como en el bucle del original
    void (*objectsHook)(Game *g, void *ctx);
    void *hookCtx;
};

void gameInit(Game *g, const Level *lv);
// Para los objetos: Player_TouchFloor aplicado a Sonic
void playerTouchFloor(Game *g);
// HurtCharacter con anillos (rebota) y Kill_Character; srcX = X de lo que lo golpeo
void playerHurt(Game *g, int srcX);
void playerKill(Game *g);
// Punto de control: coloca a Sonic en (x, y) con la camara guardada (coordenadas de la DS) y la rutina de limites
void gameRestoreCheckpoint(Game *g, int x, int y, int camX, int camY, int resize);
// Un cuadro de juego: Sonic_Control (modos, animacion) y la camara. held = botones apretados, en formato BTN_*.
void gameStep(Game *g, const SpriteSet *spr, uint8_t held);

static inline int16_t playerX(const Player *p) { return (int16_t)(p->xPos >> 16); }
static inline int16_t playerY(const Player *p) { return (int16_t)(p->yPos >> 16); }

#endif
