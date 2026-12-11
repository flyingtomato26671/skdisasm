// Prueba en PC de source/level.c: carga el nivel convertido, llena el mapa 64x64 como en la DS y compone la imagen
// de 256x192 imitando el hardware (scroll con vuelta a 512, tiles 4bpp con nibble bajo = pixel izquierdo).
// Compilar y correr desde ds/:
//   cc -O2 -Isource -o /tmp/test_level tools/test_level.c source/level.c && /tmp/test_level nitrofs/levels aiz1 X Y out.ppm
#include <stdio.h>
#include <stdlib.h>

#include "level.h"

static uint16_t mapFG[64 * 64];

int main(int argc, char **argv)
{
    if (argc < 6) {
        fprintf(stderr, "uso: %s dir nivel camX camY salida.ppm\n", argv[0]);
        return 2;
    }
    Level lv;
    char err[128];
    if (!levelLoad(&lv, argv[1], argv[2], err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    int camX = atoi(argv[3]), camY = atoi(argv[4]);
    levelDrawWindow(&lv, LAYER_FG, mapFG, camX, camY);

    FILE *f = fopen(argv[5], "wb");
    fprintf(f, "P6 256 192 255\n");
    for (int y = 0; y < 192; y++) {
        for (int x = 0; x < 256; x++) {
            int mx = ((x + camX) & 511) >> 3, my = ((y + camY) & 511) >> 3;
            uint16_t e = mapFG[((mx >> 5) + (my >> 5) * 2) * 1024 + (my & 31) * 32 + (mx & 31)];
            int px = (x + camX) & 7, py = (y + camY) & 7;
            if (e & 0x400) px = 7 - px;
            if (e & 0x800) py = 7 - py;
            size_t off = (size_t)(e & 0x3FF) * 32 + py * 4 + px / 2;
            uint8_t b = off < lv.tilesSize ? lv.tiles[off] : 0;
            int c = (px & 1) ? (b >> 4) : (b & 15);
            uint16_t col = c ? lv.palette[((e >> 12) & 15) * 16 + c] : lv.palette[0];
            unsigned char rgb[3] = {(col & 31) * 255 / 31, ((col >> 5) & 31) * 255 / 31, ((col >> 10) & 31) * 255 / 31};
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    printf("inicio de Sonic: %04X,%04X\n", lv.startX, lv.startY);
    levelFree(&lv);
    return 0;
}
