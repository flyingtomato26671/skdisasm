// Pasos 2 y 3 del port: visor de niveles y sprites. Carga AIZ1 y los sprites de Sonic (convertidos por
// tools/s3k_level.py y tools/s3k_sprite.py) desde NitroFS. Pantalla de arriba: FG en BG1, BG del nivel en BG2 y
// Sonic con sprites de hardware. Pantalla de abajo: consola con datos y controles.
#include <nds.h>
#include <filesystem.h>
#include <stdio.h>
#include <string.h>

#include "level.h"
#include "sprite.h"

// Distribucion del banco A (fondos de la pantalla principal, 128 KB):
//   0x0000-0x1FFF mapa FG 64x64 (map base 0)
//   0x2000-0x3FFF mapa BG 64x64 (map base 4)
//   0x4000-0xBFFF 1024 tiles 4bpp (tile base 1)
#define MAP_FG      0
#define MAP_BG      4
#define TILES_BASE  1
// Banco B: sprites de la pantalla principal, mapeo 1D de 32 bytes. Tiles 0..maxTiles-1 = cuadro actual de Sonic
// (equivalente a ArtTile_Player_1 en el original).
#define SONIC_TILE  0
#define MAX_HW_SPRITES 128

static uint16_t s_mapFG[64 * 64];
static uint16_t s_mapBG[64 * 64];
static Level s_level;
static SpriteSet s_sonic;

static void fatal(const char *msg)
{
    printf("\x1b[31mERROR:\x1b[39m\n%s\n", msg);
    while (1)
        swiWaitForVBlank();
}

static void writeOam(const HwSprite *hw, int n, int *prevCount)
{
    for (int i = 0; i < n; i++) {
        const HwSprite *o = &hw[i];
        SpriteEntry *e = &oamMain.oamMemory[i];
        e->attribute[0] = (uint16_t)((o->y & 0xFF) | (o->shape << 14));                 // 16 colores, sin affine
        e->attribute[1] = (uint16_t)((o->x & 0x1FF) | (o->hflip << 12) | (o->vflip << 13) | (o->size << 14));
        e->attribute[2] = (uint16_t)(o->tile | (1 << 10) | (o->palette << 12));          // prioridad 1, igual que el FG
    }
    for (int i = n; i < *prevCount; i++)
        oamMain.oamMemory[i].attribute[0] = 1 << 9; // desactivado
    *prevCount = n;
}

int main(void)
{
    consoleDemoInit(); // pantalla de abajo: texto
    printf("S3K DS - visor\n");

    if (!nitroFSInit(NULL))
        fatal("nitroFSInit fallo");

    char err[128];
    if (!levelLoad(&s_level, "nitro:/levels", "aiz1", err, sizeof(err)))
        fatal(err);
    if (!spriteLoad(&s_sonic, "nitro:/sprites", "sonic", err, sizeof(err)))
        fatal(err);
    printf("%u cuadros, %u animaciones\n", s_sonic.numFrames, s_sonic.numAnims);

    videoSetMode(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    // la VRAM solo acepta escrituras de 16/32 bits: copiar con DMA desde RAM (vaciando antes la cache)
    DC_FlushRange(s_level.tiles, s_level.tilesSize);
    DC_FlushRange(s_level.palette, sizeof(s_level.palette));
    DC_FlushRange(s_sonic.data, s_sonic.size);
    dmaCopy(s_level.tiles, BG_TILE_RAM(TILES_BASE), s_level.tilesSize);
    dmaCopy(s_level.palette, BG_PALETTE, sizeof(s_level.palette));
    BG_PALETTE[0] = s_level.palette[2 * 16]; // color de fondo
    dmaCopy(s_level.palette, SPRITE_PALETTE, 16 * 2); // linea 0 = Sonic/Tails
    REG_BG1CNT = BG_PRIORITY(1) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILES_BASE) | BG_MAP_BASE(MAP_FG);
    REG_BG2CNT = BG_PRIORITY(2) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILES_BASE) | BG_MAP_BASE(MAP_BG);
    videoBgEnable(1);
    videoBgEnable(2);

    oamInit(&oamMain, SpriteMapping_1D_32, false);
    for (int i = 0; i < MAX_HW_SPRITES; i++)
        oamMain.oamMemory[i].attribute[0] = 1 << 9;

    int sonicX = s_level.startX, sonicY = s_level.startY;
    int camX = sonicX - 128, camY = sonicY - 96;
    int maxX = s_level.w[LAYER_FG] * 128 - 256, maxY = s_level.h[LAYER_FG] * 128 - 192;

    Animator anim;
    animStart(&anim, &s_sonic, 0);
    bool playing = true, mirror = false;
    int manualFrame = 0, shownFrame = -1, oamCount = 0;
    HwSprite hw[MAX_HW_SPRITES];

    uint32_t tk = 0, tkMax = 0;
    cpuStartTiming(0);

    while (1) {
        uint32_t t0 = cpuGetTiming();
        scanKeys();
        uint32_t held = keysHeld(), down = keysDown();

        int speed = (held & KEY_B) ? 16 : 4;
        if (held & KEY_LEFT)  camX -= speed;
        if (held & KEY_RIGHT) camX += speed;
        if (held & KEY_UP)    camY -= speed;
        if (held & KEY_DOWN)  camY += speed;
        if (down & KEY_START) {
            camX = sonicX - 128;
            camY = sonicY - 96;
        }
        if (camX < 0) camX = 0;
        if (camY < 0) camY = 0;
        if (camX > maxX) camX = maxX;
        if (camY > maxY) camY = maxY;

        if (down & KEY_A)
            animStart(&anim, &s_sonic, (anim.anim + 1) % s_sonic.numAnims), playing = true;
        if (down & KEY_Y)
            animStart(&anim, &s_sonic, (anim.anim + s_sonic.numAnims - 1) % s_sonic.numAnims), playing = true;
        if (down & (KEY_L | KEY_R)) {
            if (playing)
                manualFrame = anim.frame;
            playing = false;
            manualFrame += (down & KEY_R) ? 1 : -1;
            manualFrame = (manualFrame + s_sonic.numFrames) % s_sonic.numFrames;
        }
        if (down & KEY_X)
            playing = true;
        if (down & KEY_SELECT)
            mirror = !mirror;

        if (playing)
            animStep(&anim, &s_sonic);
        int frame = playing ? anim.frame : manualFrame;
        int n = spriteBuild(&s_sonic, frame, sonicX - camX, sonicY - camY, mirror, SONIC_TILE, hw, MAX_HW_SPRITES);
        writeOam(hw, n, &oamCount);

        // parallax simple mientras no se porta la rutina de deformacion del fondo de AIZ
        int bgX = camX / 2, bgY = 128 + camY / 16;
        levelDrawWindow(&s_level, LAYER_FG, s_mapFG, camX, camY);
        levelDrawWindow(&s_level, LAYER_BG, s_mapBG, bgX, bgY);
        DC_FlushRange(s_mapFG, sizeof(s_mapFG)); // el DMA lee la RAM, no la cache
        DC_FlushRange(s_mapBG, sizeof(s_mapBG));
        DC_FlushRange(oamMain.oamMemory, MAX_HW_SPRITES * sizeof(SpriteEntry));

        tk = cpuGetTiming() - t0;
        if (tk > tkMax)
            tkMax = tk;
        printf("\x1b[3;0Hcamara X %04X Y %04X   ", camX, camY);
        printf("\x1b[4;0Hticks %lu max %lu     ", (unsigned long)tk, (unsigned long)tkMax);
        printf("\x1b[6;0Hanimacion %02X  cuadro %02X  %s  ", anim.anim, frame, playing ? "      " : "PAUSA");
        printf("\x1b[7;0Hsprites %d  %s    ", n, mirror ? "izquierda" : "derecha");
        printf("\x1b[9;0HCruceta: camara   B: rapido\n");
        printf("A/Y: animacion +/-\n");
        printf("L/R: cuadro -/+ (pausa)\n");
        printf("X: reanudar   SELECT: voltear\n");
        printf("START: centrar en Sonic\n");

        swiWaitForVBlank(); // lo que toca VRAM y registros va justo despues
        if (frame != shownFrame) {
            // como el DPLC del original: solo se copian los tiles del cuadro nuevo
            int nt;
            const uint8_t *tiles = spriteFrameTiles(&s_sonic, frame, &nt);
            if (tiles)
                dmaCopy(tiles, SPRITE_GFX + SONIC_TILE * 16, (uint32_t)nt * 32);
            shownFrame = frame;
        }
        oamUpdate(&oamMain);
        dmaCopy(s_mapFG, BG_MAP_RAM(MAP_FG), sizeof(s_mapFG));
        dmaCopy(s_mapBG, BG_MAP_RAM(MAP_BG), sizeof(s_mapBG));
        REG_BG1HOFS = camX & 511;
        REG_BG1VOFS = camY & 511;
        REG_BG2HOFS = bgX & 511;
        REG_BG2VOFS = bgY & 511;
    }
    return 0;
}
