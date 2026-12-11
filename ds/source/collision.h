// Colision con el terreno, traducida de sonic3k.asm (FindFloor, FindWall y los sensores del jugador).
// No depende de libnds. Los nombres de las funciones siguen las etiquetas del original para poder compararlas.
#ifndef COLLISION_H
#define COLLISION_H

#include <stdbool.h>
#include <stdint.h>

#include "level.h"

// Tablas generales del motor (nitrofs/common), convertidas por tools/s3k_level.py
typedef struct {
    int16_t sine[320];          // SineTable: seno de 0..$FF y 64 entradas extra para el coseno
    uint8_t arcTan[258];        // ArcTanTable
    uint8_t angles[256];        // AngleArray: angulo de cada indice de colision
    int8_t heightMaps[4096];    // HeightMaps: 16 alturas por indice
    int8_t heightMapsRot[4096]; // HeightMapsRot: 16 anchos por indice (paredes)
} Tables;

extern Tables g_tables;

bool tablesLoad(const char *dir, char *err, int errSize);

// GetSineCosine: sin y cos de un angulo de 0..$FF, en 8.8
void getSineCosine(uint8_t angle, int16_t *sin, int16_t *cos);
// GetArcTan: angulo de 0..$FF del vector (x, y)
uint8_t getArcTan(int16_t x, int16_t y);

// Estado que el original guarda en RAM global durante la colision
typedef struct {
    const Level *level;
    const uint8_t *collisionAddr; // Collision_addr: indices primarios o secundarios
    uint8_t primaryAngle;         // Primary_Angle
    uint8_t secondaryAngle;       // Secondary_Angle
} ColState;

extern ColState g_col;

// Find_Tile_FG: palabra del chunk (bloque, volteo y solidez) en la posicion (x, y) del nivel
uint16_t findTileFG(uint16_t x, uint16_t y);

// FindFloor / FindWall. y = d2, x = d3, dir = a3 (+$10 o -$10), flipMask = d6, solidBit = d5.
// angleOut = a4 (apunta a primaryAngle o secondaryAngle). Devuelve d1: distancia al terreno.
int16_t findFloor(uint16_t y, uint16_t x, int16_t dir, uint16_t flipMask, int solidBit, uint8_t *angleOut);
int16_t findWall(uint16_t y, uint16_t x, int16_t dir, uint16_t flipMask, int solidBit, uint8_t *angleOut);

#endif
