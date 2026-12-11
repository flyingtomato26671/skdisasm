// Prueba en PC de source/sprite.c: dibuja cada cuadro como lo haria la DS (sprites de hardware con flip y tiles
// en orden DS) en un lienzo de 128x128 con el centro del objeto en (64,64), normal y reflejado.
// Escribe un archivo con numFrames * 2 * 128*128 indices de color (0 = transparente) para compararlo en Python.
//   cc -O2 -Isource -o test_sprite tools/test_sprite.c source/sprite.c
//   ./test_sprite nitrofs/sprites sonic salida.bin
#include <stdio.h>
#include <string.h>

#include "sprite.h"

static const int kW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const int kH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
static uint8_t vram[1024 * 32];
static uint8_t canvas[128 * 128];

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "uso: %s dir nombre salida.bin\n", argv[0]);
        return 2;
    }
    SpriteSet s;
    char err[128];
    if (!spriteLoad(&s, argv[1], argv[2], err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    FILE *out = fopen(argv[3], "wb");
    for (int f = 0; f < s.numFrames; f++) {
        int nt;
        const uint8_t *tiles = spriteFrameTiles(&s, f, &nt);
        memcpy(vram, tiles, (size_t)nt * 32);
        for (int mirror = 0; mirror < 2; mirror++) {
            HwSprite hw[64];
            int n = spriteBuild(&s, f, 64, 64, mirror, false, 0, hw, 64);
            memset(canvas, 0, sizeof(canvas));
            for (int i = n - 1; i >= 0; i--) { // el indice mas bajo queda encima
                const HwSprite *o = &hw[i];
                int W = kW[o->shape][o->size], H = kH[o->shape][o->size];
                for (int y = 0; y < H; y++) {
                    for (int x = 0; x < W; x++) {
                        int sx = o->hflip ? W - 1 - x : x, sy = o->vflip ? H - 1 - y : y;
                        int t = o->tile + (sy / 8) * (W / 8) + sx / 8; // mapeo 1D: tiles por filas
                        uint8_t b = vram[t * 32 + (sy & 7) * 4 + (sx & 7) / 2];
                        int c = (sx & 1) ? b >> 4 : b & 15;
                        int cx = o->x + x, cy = o->y + y;
                        if (c && cx >= 0 && cy >= 0 && cx < 128 && cy < 128)
                            canvas[cy * 128 + cx] = (uint8_t)c;
                    }
                }
            }
            fwrite(canvas, 1, sizeof(canvas), out);
        }
    }
    fclose(out);

    // animador: recorrer la animacion 0 (caminar) y la $1E unos cuadros
    Animator a;
    for (int anim = 0; anim < s.numAnims; anim += 0x1E) {
        animStart(&a, &s, anim);
        printf("anim %02X:", anim);
        for (int t = 0; t < 40; t++) {
            animStep(&a, &s);
            printf(" %02X", a.frame);
        }
        printf("\n");
    }
    spriteFree(&s);
    return 0;
}
