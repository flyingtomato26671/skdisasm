#include "deform.h"

// AIZ1_DeformArray: altura de cada franja; la 8a (indice 7, bit 15 en el original) tiene un valor por linea.
static const int kBand[13] = {0xD0, 0x20, 0x30, 0x30, 0x10, 0x10, 0x10, 0x0D, 0x0F, 0x06, 0x0E, 0x50, 0x20};
#define INTERP_BAND 7

static inline int16_t hi(int32_t v) { return (int16_t)((uint32_t)v >> 16); }

int deformAIZ1(Deform *d, int mdCamX, int mdCamY, int32_t hofs[DEFORM_LINES])
{
    int16_t t[32] = {0}; // HScroll_table+$00..$3E en palabras
    int bgY = (int16_t)mdCamY >> 1;

    int32_t d0 = (int32_t)((uint32_t)(uint16_t)(int16_t)(mdCamX - 0x1300) << 16);
    d0 >>= 5;
    int32_t d2 = d0;
    d0 *= 2;
    int32_t d1 = d0;
    d0 = (int32_t)((uint32_t)d0 << 3) - d1;
    t[0x30 / 2] = hi(d0);
    d0 += d1; t[0x04 / 2] = t[0x32 / 2] = t[0x3A / 2] = hi(d0);
    d0 += d1; t[0x34 / 2] = t[0x38 / 2] = hi(d0);
    d0 += d1; t[0x36 / 2] = hi(d0);

    t[0x14 / 2] = hi(d2);
    int32_t d3 = (int32_t)d->wave;
    d->wave += 0x2000;
    d0 = d2 >> 1;
    for (int i = 0, a = 0x12; i < 6; i++, a -= 2) {
        d0 += d3;
        t[a / 2] = hi(d0);
        d0 += d2;
    }
    d0 = d2;
    d2 >>= 3;
    for (int i = 0, a = 0x16; i < 13; i++, a += 2) {
        d0 += d2;
        t[a / 2] = hi(d0);
    }

    // ApplyDeformation: BG Y de cada linea -> franja -> palabra de la tabla (la tabla empieza en +$08)
    for (int line = 0; line < DEFORM_LINES; line++) {
        int r = bgY + line + DEFORM_MD_Y, start = 0, wi = 4, val = t[0x3A / 2];
        for (int k = 0; k < 13; k++) {
            if (r < start + kBand[k]) {
                val = t[k == INTERP_BAND ? wi + (r - start) : wi];
                break;
            }
            start += kBand[k];
            wi += (k == INTERP_BAND) ? kBand[k] : 1;
        }
        hofs[line] = val;
    }
    return bgY;
}
