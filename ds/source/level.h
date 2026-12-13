// Datos de un nivel de S3K convertidos por tools/s3k_level.py, y la logica para pasar del layout de chunks
// a entradas de mapa de tiles de la DS. Este archivo no depende de libnds, asi que se puede probar en la PC
// (ver tools/test_level.c).
#ifndef LEVEL_H
#define LEVEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { LAYER_FG = 0, LAYER_BG = 1 };

typedef struct {
    uint16_t x, y;   // posicion; en y los bits altos son banderas (volteo, etc.) segun el objeto
    uint8_t id, sub; // id (indice en la tabla de objetos de S3K) y subtipo
} LevelObj;

// Tiles animados (AniPLC): cada guion recarga unos tiles del fondo con el cuadro que toca
#define MAX_ANIM 6
#define MAX_ANIM_FRAMES 16
typedef struct {
    uint16_t dest;                 // primer tile de VRAM
    uint8_t n, tiles;              // cuadros y tiles por cuadro
    uint16_t off[MAX_ANIM_FRAMES]; // tile del arte de cada cuadro
    uint8_t dur[MAX_ANIM_FRAMES];  // duracion de cada cuadro
    const uint8_t *art;            // arte ya en formato DS
    uint32_t artSize;
    uint8_t timer, frame;
} AnimTile;

typedef struct {
    uint16_t dest;
    const uint8_t *src;
    uint32_t bytes;
} AnimUpdate;

typedef struct {
    uint16_t w[2], h[2];     // ancho y alto de cada capa en chunks de 128x128
    uint8_t *layout[2];      // id de chunk por posicion, w*h bytes
    uint16_t *chunks;        // 64 entradas por chunk: bits 0-9 bloque, 10 flip H, 11 flip V
    size_t numChunks;
    uint16_t *blocks;        // 4 entradas de mapa DS por bloque 16x16 (TL TR BL BR), bit 15 = prioridad MD
    size_t numBlocks;
    uint8_t *tiles;          // tiles 4bpp en formato DS
    size_t tilesSize;
    int16_t waterLevel;      // altura del agua (0 = el nivel no tiene)
    uint16_t waterPalette[64] __attribute__((aligned(4))); // paleta bajo el agua (BGR555)
    uint16_t palette[64] __attribute__((aligned(4)));    // BGR555
    uint16_t startX, startY; // posicion inicial de Sonic
    uint16_t camMinX, camMaxX, camMinY, camMaxY; // LevelSizes (en la Mega Drive)
    uint8_t numAnim;
    AnimTile anim[MAX_ANIM];
    uint8_t *animData;
    uint16_t numRings;
    uint16_t (*rings)[2];    // x, y de cada anillo, ordenados por x
    uint16_t numObjs;
    LevelObj *objs;          // objetos en el orden del archivo (ordenados por x)
    uint8_t colPrimary[768], colSecondary[768];  // indice de colision de cada bloque (Primary/Secondary_collision_addr)
} Level;

// Carga <dir>/<name>.{lay,chk,blk,til,pal,sta,col}. Devuelve false y escribe la causa en err si algo falla.
bool levelLoad(Level *lv, const char *dir, const char *name, char *err, size_t errSize);
void levelFree(Level *lv);

// Entrada de mapa DS (sin el bit de prioridad) para el tile 8x8 (tx, ty) de una capa.
// Fuera del nivel: la capa FG devuelve 0 (vacio); la capa BG se repite en horizontal.
uint16_t levelTile(const Level *lv, int layer, int tx, int ty);

// Escribe en map64 (mapa de 64x64 tiles con el orden de 4 bloques de 32x32 que usa la DS) los tiles que se ven
// con la camara en (camX, camY), mas un margen de un tile. El mapa se usa como buffer circular: el scroll del
// hardware es camX & 511, camY & 511.
void levelDrawWindow(const Level *lv, int layer, uint16_t *map64, int camX, int camY);

// Igual que levelDrawWindow pero para una sola fila de tiles (ty) y las columnas tx0..tx1 (maximo 64).
// Sirve para el fondo con deformacion: cada franja del fondo tiene su propio scroll horizontal.
void levelDrawRow(const Level *lv, int layer, uint16_t *map64, int ty, int tx0, int tx1);

// AnimateTiles_DoAniPLC: avanza los guiones y devuelve las copias a VRAM que toca hacer este cuadro
int levelAnimStep(Level *lv, AnimUpdate out[MAX_ANIM]);

#endif
