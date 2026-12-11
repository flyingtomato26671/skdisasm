// Paso 2 del port: visor de niveles. Carga un nivel convertido por tools/s3k_level.py desde NitroFS y lo recorre
// con la cruceta. Pantalla de arriba: FG en BG1 y BG del nivel en BG2. Pantalla de abajo: consola con datos.
#include <nds.h>
#include <filesystem.h>
#include <stdio.h>
#include <string.h>

#include "level.h"

// Distribucion del banco A (fondos de la pantalla principal, 128 KB):
//   0x0000-0x1FFF mapa FG 64x64 (map base 0)
//   0x2000-0x3FFF mapa BG 64x64 (map base 4)
//   0x4000-0xBFFF 1024 tiles 4bpp (tile base 1)
#define FG_MAP_BASE 0
#define BG_MAP_BASE 4
#define TILE_BASE   1

static uint16_t s_mapFG[64 * 64];
static uint16_t s_mapBG[64 * 64];
static Level s_level;

static void fatal(const char *msg)
{
    printf("\x1b[31mERROR:\x1b[39m\n%s\n", msg);
    while (1)
        swiWaitForVBlank();
}

int main(void)
{
    consoleDemoInit(); // pantalla de abajo: texto
    printf("S3K DS - visor de niveles\n");

    if (!nitroFSInit(NULL))
        fatal("nitroFSInit fallo");

    char err[128];
    if (!levelLoad(&s_level, "nitro:/levels", "aiz1", err, sizeof(err)))
        fatal(err);
    printf("FG %ux%u BG %ux%u chunks\n", s_level.w[0], s_level.h[0], s_level.w[1], s_level.h[1]);
    printf("%u chunks %u bloques %u tiles\n", (unsigned)s_level.numChunks, (unsigned)s_level.numBlocks,
           (unsigned)(s_level.tilesSize / 32));

    videoSetMode(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    // la VRAM solo acepta escrituras de 16/32 bits: copiar con DMA desde RAM (vaciando antes la cache)
    DC_FlushRange(s_level.tiles, s_level.tilesSize);
    DC_FlushRange(s_level.palette, sizeof(s_level.palette));
    dmaCopy(s_level.tiles, BG_TILE_RAM(TILE_BASE), s_level.tilesSize);
    dmaCopy(s_level.palette, BG_PALETTE, sizeof(s_level.palette));
    BG_PALETTE[0] = s_level.palette[2 * 16]; // color de fondo
    REG_BG1CNT = BG_PRIORITY(1) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILE_BASE) | BG_MAP_BASE(FG_MAP_BASE);
    REG_BG2CNT = BG_PRIORITY(2) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILE_BASE) | BG_MAP_BASE(BG_MAP_BASE);
    videoBgEnable(1);
    videoBgEnable(2);

    // camara centrada en la posicion inicial de Sonic
    int camX = s_level.startX - 128, camY = s_level.startY - 96;
    int maxX = s_level.w[LAYER_FG] * 128 - 256, maxY = s_level.h[LAYER_FG] * 128 - 192;
    uint32_t tk = 0, tkMax = 0;
    cpuStartTiming(0);

    while (1) {
        uint32_t t0 = cpuGetTiming();
        scanKeys();
        uint32_t held = keysHeld();
        int speed = (held & KEY_B) ? 16 : 4;
        if (held & KEY_LEFT)  camX -= speed;
        if (held & KEY_RIGHT) camX += speed;
        if (held & KEY_UP)    camY -= speed;
        if (held & KEY_DOWN)  camY += speed;
        if (camX < 0) camX = 0;
        if (camY < 0) camY = 0;
        if (camX > maxX) camX = maxX;
        if (camY > maxY) camY = maxY;

        // parallax simple mientras no se porta la rutina de deformacion del fondo de AIZ
        int bgX = camX / 2, bgY = 128 + camY / 16;

        levelDrawWindow(&s_level, LAYER_FG, s_mapFG, camX, camY);
        levelDrawWindow(&s_level, LAYER_BG, s_mapBG, bgX, bgY);
        DC_FlushRange(s_mapFG, sizeof(s_mapFG)); // el DMA lee la RAM, no la cache
        DC_FlushRange(s_mapBG, sizeof(s_mapBG));

        tk = cpuGetTiming() - t0;
        if (tk > tkMax)
            tkMax = tk;
        printf("\x1b[5;0Hcamara X %04X Y %04X   ", camX, camY);
        printf("\x1b[6;0Hticks %lu max %lu     ", (unsigned long)tk, (unsigned long)tkMax);
        printf("\x1b[8;0HCruceta: mover  B: rapido");

        swiWaitForVBlank(); // lo que toca VRAM y registros va justo despues
        dmaCopy(s_mapFG, BG_MAP_RAM(FG_MAP_BASE), sizeof(s_mapFG));
        dmaCopy(s_mapBG, BG_MAP_RAM(BG_MAP_BASE), sizeof(s_mapBG));
        REG_BG1HOFS = camX & 511;
        REG_BG1VOFS = camY & 511;
        REG_BG2HOFS = bgX & 511;
        REG_BG2VOFS = bgY & 511;
    }
    return 0;
}
