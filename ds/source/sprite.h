// Sprites de personajes convertidos por tools/s3k_sprite.py y el animador (equivalente a Animate_Sprite).
// No depende de libnds, se prueba en PC con tools/test_sprite.c.
#ifndef SPRITE_H
#define SPRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int16_t x, y;       // esquina superior izquierda relativa al centro del objeto, como en la Mega Drive
    uint8_t w, h;       // tamano real en px (8..32)
    uint8_t shapeSize;  // bits 0-1 tamano DS, bits 2-3 forma DS
    uint8_t flags;      // bit 0 flip H, bit 1 flip V, bits 2-3 paleta, bit 7 prioridad MD
    uint16_t firstTile; // primer tile de la pieza dentro de los tiles del cuadro
} SprPiece;

typedef struct {
    uint8_t *data;      // archivo .spr completo
    size_t size;
    uint16_t numFrames, maxTiles;
    uint8_t *anims;     // archivo .ani completo
    size_t animsSize;
    uint16_t numAnims;
    uint16_t *frameBase; // solo para sets residentes: tile de VRAM donde empiezan los tiles de cada cuadro
} SpriteSet;

// Un sprite de hardware listo para escribir en OAM.
typedef struct {
    int16_t x, y;       // en pantalla
    uint8_t shape, size;
    uint8_t hflip, vflip, palette, mdPriority;
    uint16_t tile;      // indice de tile en la VRAM de sprites (mapeo 1D de 32 bytes)
} HwSprite;

typedef struct {
    uint8_t anim;
    uint8_t index;      // posicion dentro del script
    int16_t timer;
    uint8_t frame;
} Animator;

bool spriteLoad(SpriteSet *s, const char *dir, const char *name, char *err, size_t errSize);
void spriteFree(SpriteSet *s);

// Para objetos con arte fijo: reparte los tiles de todos los cuadros uno tras otro desde baseTile (se copian a
// VRAM una sola vez). Despues, spriteBuild(..., s->frameBase[f], ...). Devuelve el siguiente tile libre.
uint16_t spriteLayoutResident(SpriteSet *s, uint16_t baseTile);

// Tiles del cuadro (para copiar a VRAM cuando cambia, como hace el DPLC). Devuelve NULL si el cuadro no existe.
const uint8_t *spriteFrameTiles(const SpriteSet *s, int frame, int *numTiles);

// Arma los sprites de hardware de un cuadro dibujado con el centro del objeto en (sx, sy) de la pantalla.
// mirror = mirando a la izquierda (bit de render_flags en el original). Los tiles del cuadro deben estar en
// la VRAM de sprites a partir de tileBase. Omite piezas fuera de la pantalla. Devuelve cuantos escribio en out.
// El orden importa: el primero queda encima, igual que la primera pieza del mapeo en la Mega Drive.
// vflip = volteado vertical (bit 1 de render_flags, cuando Sonic corre por el techo).
int spriteBuild(const SpriteSet *s, int frame, int sx, int sy, bool mirror, bool vflip, uint16_t tileBase, HwSprite *out,
                int max);

// Script de animacion (tal cual el original) y su largo en bytes. NULL si no existe.
const uint8_t *spriteAnimScript(const SpriteSet *s, int anim, size_t *len);

void animStart(Animator *a, const SpriteSet *s, int anim);
// Avanza un cuadro de juego (60 por segundo). Los scripts con duracion $FF/$FE/$FD dependen de la velocidad en el
// original; mientras no haya fisica usan una duracion fija.
void animStep(Animator *a, const SpriteSet *s);

#endif
