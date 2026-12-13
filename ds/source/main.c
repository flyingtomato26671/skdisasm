// Pasos 2-4 del port: nivel, sprites y fisica/camara de Sonic. Carga AIZ1 y los sprites de Sonic (convertidos por
// tools/s3k_level.py y tools/s3k_sprite.py) desde NitroFS. Pantalla de arriba: FG en BG1, BG del nivel en BG2 y
// Sonic con sprites de hardware. Pantalla de abajo: consola con datos y controles.
#include <nds.h>
#include <filesystem.h>
#include <stdio.h>
#include <string.h>

#include "collision.h"
#include "deform.h"
#include "level.h"
#include "player.h"
#include "sprite.h"
#include "world.h"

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
static Deform s_deform;
static SpriteSet s_sets[SET_COUNT]; // sprites de objetos con arte fijo (todo residente en VRAM)
static const char *const kSetNames[SET_COUNT] = {"ring", "spring_v", "spring_h", "spikes_v", "spikes_h", "plant", "platform", "starpost", "collapse", "monitor", "rock", "cork", "vine"};
#define OBJ_TILES 64 // primer tile de VRAM para objetos (0..63 son de Sonic)
static volatile uint16_t s_hofs[DEFORM_LINES]; // scroll X del fondo por linea, lo lee la interrupcion de HBlank

// Agua: a partir de la linea s_waterLine se cambian las paletas (BG y sprites) a las de debajo del agua
static volatile int s_waterLine = 9999;
static const uint16_t *s_waterPal; // 64 colores, NULL = el nivel no tiene agua

static void setPalettes(const uint16_t *pal, uint16_t bg0)
{
    volatile uint32_t *bg = (volatile uint32_t *)BG_PALETTE, *sp = (volatile uint32_t *)SPRITE_PALETTE;
    const uint32_t *src = (const uint32_t *)pal;
    for (int i = 0; i < 32; i++) {
        bg[i] = src[i];
        sp[i] = src[i];
    }
    BG_PALETTE[0] = bg0;
}

// Antes de dibujar la linea v+1 se pone su scroll; en las lineas de VBlank queda listo el de la linea 0
static void hblankHandler(void)
{
    int next = REG_VCOUNT + 1;
    if (next == s_waterLine)
        setPalettes(s_waterPal, s_waterPal[2 * 16]);
    REG_BG2HOFS = s_hofs[(next >= DEFORM_LINES) ? 0 : next];
}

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
        e->attribute[2] = (uint16_t)(o->tile | ((o->mdPriority == 2 ? 0 : 1) << 10) | (o->palette << 12)); // prioridad 1 = la del FG; 0 = delante de todo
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
    for (int i = 0; i < SET_COUNT; i++)
        if (!spriteLoad(&s_sets[i], "nitro:/sprites", kSetNames[i], err, sizeof(err)))
            fatal(err);
    if (!tablesLoad("nitro:/common", err, sizeof(err)))
        fatal(err);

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
    dmaCopy(s_level.palette, SPRITE_PALETTE, 64 * 2); // linea 0 = Sonic/Tails, 1-3 = nivel (anillos, objetos)
    REG_BG1CNT = BG_PRIORITY(1) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILES_BASE) | BG_MAP_BASE(MAP_FG);
    REG_BG2CNT = BG_PRIORITY(2) | BG_COLOR_16 | BG_64x64 | BG_TILE_BASE(TILES_BASE) | BG_MAP_BASE(MAP_BG);
    videoBgEnable(1);
    videoBgEnable(2);

    oamInit(&oamMain, SpriteMapping_1D_32, false);
    for (int i = 0; i < MAX_HW_SPRITES; i++)
        oamMain.oamMemory[i].attribute[0] = 1 << 9;

    {
        // los objetos de arte fijo se copian a VRAM una sola vez (VRAM = solo escrituras de 16/32 bits: DMA)
        uint16_t next = OBJ_TILES;
        for (int i = 0; i < SET_COUNT; i++) {
            uint16_t base = next;
            next = spriteLayoutResident(&s_sets[i], base);
            if (next > 1024)
                fatal("Demasiados tiles de sprites (maximo 1024)");
            for (int f = 0; f < s_sets[i].numFrames; f++) {
                int nt;
                const uint8_t *tiles = spriteFrameTiles(&s_sets[i], f, &nt);
                if (tiles && nt) {
                    DC_FlushRange(tiles, (uint32_t)nt * 32);
                    dmaCopy(tiles, SPRITE_GFX + s_sets[i].frameBase[f] * 16, (uint32_t)nt * 32);
                }
            }
        }
    }
    s_waterPal = s_level.waterLevel ? s_level.waterPalette : NULL;
    irqSet(IRQ_HBLANK, hblankHandler);
    irqEnable(IRQ_HBLANK);
    Game game;
    gameInit(&game, &s_level);
    static World world;
    worldInit(&world, &s_level);
    game.objectsHook = worldHook, game.hookCtx = &world;
    int shownFrame = -1, oamCount = 0;
    bool debugCam = false;
    int camX = 0, camY = 0;
    HwSprite hw[MAX_HW_SPRITES];

    uint32_t tk = 0, tkMax = 0;
    cpuStartTiming(0);

    int fadeIn = 0;
    uint32_t timeFrames = 0;
    while (1) {
        uint32_t t0 = cpuGetTiming();
        scanKeys();
        uint32_t held = keysHeld(), down = keysDown();

        // botones de la DS -> botones de la Mega Drive (A/B/Y/X = salto, como A/B/C)
        uint8_t md = 0;
        if (held & KEY_UP)    md |= BTN_UP;
        if (held & KEY_DOWN)  md |= BTN_DOWN;
        if (held & KEY_LEFT)  md |= BTN_LEFT;
        if (held & KEY_RIGHT) md |= BTN_RIGHT;
        if (held & KEY_B)     md |= BTN_B;
        if (held & KEY_A)     md |= BTN_C;
        if (held & KEY_Y)     md |= BTN_A;
        if (held & KEY_START) md |= BTN_START;
        if (down & KEY_SELECT) {
            debugCam = !debugCam;
            camX = game.cam.x; camY = game.cam.y;
        }
        if (fadeIn > 0) { // aparece desde negro tras reiniciar
            fadeIn--;
            setBrightness(3, -fadeIn);
        }
        if (game.restart) { // termino la animacion de muerte: se funde a negro, se reinicia el nivel y se pierde una vida
            for (int i = 1; i <= 16; i++) {
                swiWaitForVBlank();
                setBrightness(3, -i);
            }
            fadeIn = 16;
            timeFrames = 0;
            int lives = world.lives - 1;
            Checkpoint cp = world.cp; // el punto de control sobrevive a la muerte
            gameInit(&game, &s_level);
            worldInit(&world, &s_level);
            world.lives = lives > 0 ? lives : 3;
            game.objectsHook = worldHook, game.hookCtx = &world;
            worldRestoreCheckpoint(&world, &game, &cp);
        }
        if (down & KEY_X) timeFrames = 0;
        if (down & KEY_X)
            gameInit(&game, &s_level), worldInit(&world, &s_level), // reiniciar al punto de inicio
                game.objectsHook = worldHook, game.hookCtx = &world;

        int frame, n;
        if (debugCam) {
            // camara libre: la cruceta mueve la camara y Sonic se queda quieto
            int sp = (held & KEY_B) ? 16 : 4;
            if (held & KEY_LEFT)  camX -= sp;
            if (held & KEY_RIGHT) camX += sp;
            if (held & KEY_UP)    camY -= sp;
            if (held & KEY_DOWN)  camY += sp;
            if (camX < 0) camX = 0;
            if (camY < 0) camY = 0;
            if (camX > game.cam.maxX) camX = game.cam.maxX;
            if (camY > game.cam.maxY) camY = game.cam.maxY;
        } else {
            gameStep(&game, &s_sonic, md);
            camX = game.cam.x; camY = game.cam.y;
        }
        frame = game.sonic.mappingFrame;
        bool mirror = game.sonic.renderFlags & 1, vflip = (game.sonic.renderFlags & 2) != 0;
        n = !game.sonic.visible ? 0 : spriteBuild(&s_sonic, frame, playerX(&game.sonic) - camX, playerY(&game.sonic) - camY, mirror, vflip,
                        SONIC_TILE, hw, MAX_HW_SPRITES);
        // objetos: se dibujan despues de Sonic (indice de OAM mayor = mas atras)
        DrawCmd cmds[160];
        int nc = worldDraw(&world, camX, camY, cmds, 160);
        for (int i = 0; i < nc; i++) {
            const DrawCmd *c = &cmds[i];
            const SpriteSet *set = &s_sets[c->set];
            int added = spriteBuild(set, c->frame, c->x - camX, c->y - camY, c->hflip, c->vflip,
                                    set->frameBase[c->frame], hw + n, MAX_HW_SPRITES - n);
            for (int k = 0; k < added; k++)
            {
                hw[n + k].palette = (uint8_t)((hw[n + k].palette + c->pal) & 3);
                if (c->front)
                    hw[n + k].mdPriority = 2;
            }
            n += added;
        }
        writeOam(hw, n, &oamCount);

        // fondo: scroll horizontal distinto por franja (AIZ1_Deform), se aplica por linea en la interrupcion de HBlank
        int32_t lineX[DEFORM_LINES];
        int bgY = deformAIZ1(&s_deform, camX - DEFORM_MD_X, camY - DEFORM_MD_Y, lineX) + DEFORM_MD_Y;
        levelDrawWindow(&s_level, LAYER_FG, s_mapFG, camX, camY);
        for (int ty = bgY >> 3; ty <= (bgY + DEFORM_LINES - 1) >> 3; ty++) {
            int lo = 1 << 30, hi = -(1 << 30);
            for (int y = ty * 8; y < ty * 8 + 8; y++) {
                int line = y - bgY;
                if (line < 0 || line >= DEFORM_LINES)
                    continue;
                if (lineX[line] < lo) lo = lineX[line];
                if (lineX[line] > hi) hi = lineX[line];
            }
            if (lo <= hi)
                levelDrawRow(&s_level, LAYER_BG, s_mapBG, ty, ((lo + DEFORM_MD_X) >> 3) - 1,
                             ((hi + DEFORM_MD_X + 255) >> 3) + 1);
        }
        uint16_t hofsNew[DEFORM_LINES];
        for (int i = 0; i < DEFORM_LINES; i++)
            hofsNew[i] = (uint16_t)((lineX[i] + DEFORM_MD_X) & 511);
        DC_FlushRange(s_mapFG, sizeof(s_mapFG)); // el DMA lee la RAM, no la cache
        DC_FlushRange(s_mapBG, sizeof(s_mapBG));
        DC_FlushRange(oamMain.oamMemory, MAX_HW_SPRITES * sizeof(SpriteEntry));

        tk = cpuGetTiming() - t0;
        if (tk > tkMax)
            tkMax = tk;
        const Player *p = &game.sonic;
        printf("\x1b[3;0Hpos %04X,%04X  cam %04X,%04X  ", (uint16_t)playerX(p), (uint16_t)playerY(p), camX, camY);
        printf("\x1b[4;0Hvel x %6d y %6d  ", p->xVel, p->yVel);
        printf("\x1b[5;0Hsuelo %6d ang %02X st %02X  ", p->groundVel, p->angle, p->status);
        printf("\x1b[6;0Hanim %02X cuadro %02X  %s  ", p->anim, frame, debugCam ? "CAMARA LIBRE" : "            ");
        if (game.sonic.routine == PR_NORMAL || game.sonic.routine == PR_HURT)
            timeFrames++;
        unsigned secs = timeFrames / 60;
        printf("\x1b[9;0HVIDAS %d  ANILLOS %3d  TIEMPO %u:%02u  ", world.lives, world.ringCount, secs / 60, secs % 60);
        printf("\x1b[10;0HZAPATILLAS %3u  INVENC. %3u  ESCUDO %d  AIRE %2d ", world.shoesTimer / 60, world.invTimer / 60, world.shield,
               (game.sonic.status & STATUS_UNDERWATER) ? game.sonic.airLeft : 30);
        printf("\x1b[7;0Hticks %lu max %lu  anillos %3d  ", (unsigned long)tk, (unsigned long)tkMax, world.ringCount);
        printf("\x1b[9;0HCruceta: mover  A: saltar\n");
        printf("abajo+A: spindash  B: tambien salta\n");
        printf("X: reiniciar  SELECT: camara libre\n");

        AnimUpdate anim[MAX_ANIM];
        int numAnim = game.cam.resizeRoutine ? levelAnimStep(&s_level, anim) : 0; // los tiles animados empiezan tras la intro

        swiWaitForVBlank(); // lo que toca VRAM y registros va justo despues
        for (int i = 0; i < numAnim; i++) {
            DC_FlushRange(anim[i].src, anim[i].bytes);
            dmaCopy(anim[i].src, BG_TILE_RAM(TILES_BASE) + anim[i].dest * 16, anim[i].bytes);
        }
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
        if (s_waterPal) { // el agua empieza en la linea (nivel del agua - camara); antes o despues, toda la pantalla igual
            int line = s_level.waterLevel - camY;
            s_waterLine = (line > 0 && line < 192) ? line : 9999;
            if (line <= 0)
                setPalettes(s_waterPal, s_waterPal[2 * 16]);
            else
                setPalettes(s_level.palette, s_level.palette[2 * 16]);
        }
        memcpy((void *)s_hofs, hofsNew, sizeof(hofsNew));
        REG_BG2HOFS = hofsNew[0];
        REG_BG2VOFS = bgY & 511;
    }
    return 0;
}
