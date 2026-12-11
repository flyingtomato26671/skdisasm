// DS template: what every port of this project needed first, in one file you can build and run.
//  - main screen: a hardware tile background (BG0, 256-colour 8x8 tiles, scrolled with the D-pad), 8 sprites on OAM (one
//    rotating and scaling through the affine matrices) and, with A held, one flat 3D quad on the geometry engine
//  - sub screen: a text console with the frame counter and the bus-tick cost of the frame (the profiler used in the ports)
// Tiles, palette and sprite are generated in code, so no data files are needed. Not tested on hardware by the author of
// this file: build it first and look at both screens before changing anything.
#include <nds.h>
#include <stdio.h>
#include <string.h>

static volatile unsigned s_vbl = 0;
static void onVblank(void) { s_vbl = s_vbl + 1; }

// --- background: tile 0 empty, tile 1 checker, tile 2 solid. 256 colours, 64x32 map (two 32x32 screens side by side)
static void setupBackground(void)
{
    videoSetMode(MODE_0_3D); // BG0 shows the 3D engine's output; the tile background goes on BG1
    vramSetBankA(VRAM_A_MAIN_BG);
    BG_PALETTE[0] = RGB15(2, 3, 8);   // entry 0 = backdrop colour
    BG_PALETTE[1] = RGB15(31, 31, 31);
    BG_PALETTE[2] = RGB15(8, 20, 8);
    BG_PALETTE[3] = RGB15(31, 20, 4);
    // tile graphics at tile base 1 (16 KB units), map at map base 0 (2 KB units)
    u8 *tiles = (u8 *)BG_TILE_RAM(1);
    u16 *map  = (u16 *)BG_MAP_RAM(0);
    u16 tile[32];                     // VRAM takes 16/32-bit writes only: build the tile in RAM, copy as halfwords
    memset(tile, 0, sizeof(tile));
    for (int i = 0; i < 32; i++) ((u16 *)tiles)[i] = 0;                               // tile 0
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x += 2) {                      // tile 1: checker 2 / 3
        u8 a = ((x / 4 + y / 4) & 1) ? 2 : 3, b = (((x + 1) / 4 + y / 4) & 1) ? 2 : 3;
        tile[y * 4 + x / 2] = a | (b << 8);
    }
    for (int i = 0; i < 32; i++) ((u16 *)tiles)[32 + i] = tile[i];
    for (int i = 0; i < 32; i++) ((u16 *)tiles)[64 + i] = 0x0202;                     // tile 2: solid 2
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++)
        map[y * 32 + x] = (y > 18) ? 2 : ((x + y) % 7 == 0 ? 1 : 0);
    REG_BG1CNT = BG_PRIORITY(1) | BG_COLOR_256 | BG_32x32 | BG_TILE_BASE(1) | BG_MAP_BASE(0);
    videoBgEnable(1);
}

// --- sprites: one 16x16 8bpp tile set in OBJ VRAM (bank E, 1D mapping), palette entries 1..3 shared with the BG
static void setupSprites(void)
{
    vramSetBankE(VRAM_E_MAIN_SPRITE);
    oamInit(&oamMain, SpriteMapping_1D_32, false);
    SPRITE_PALETTE[1] = RGB15(31, 0, 0);
    SPRITE_PALETTE[2] = RGB15(0, 31, 0);
    u16 gfx[16 * 16 / 2];
    for (int i = 0; i < 16 * 16 / 2; i++) gfx[i] = ((i % 8) == 0 || (i / 8) % 16 == 0) ? 0x0202 : 0x0101;
    dmaCopy(gfx, SPRITE_GFX, sizeof(gfx));
}

// --- 3D: one flat quad. BG0 shows it when REG_DISPCNT has ENABLE_3D (set by videoSetMode(MODE_0_3D))
static void setup3d(void)
{
    glInit();
    glClearColor(0, 0, 0, 0);   // transparent clear: the layers behind show through
    glClearPolyID(0);
    glClearDepth(GL_MAX_DEPTH);
    glViewport(0, 0, 255, 191);
    REG_BG0CNT = BG_PRIORITY(2);
}
static void draw3d(int t)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthof32(0, inttof32(256), inttof32(192), 0, inttof32(-1), inttof32(1)); // 1 unit = 1 pixel, y down
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(1));
    glColor(RGB15(31, 8, 8));
    glBegin(GL_QUADS);
    int x = 100 + (t & 63);
    glVertex3v16(x * 1, 40, 0);
    glVertex3v16(x + 40, 40, 0);
    glVertex3v16(x + 40, 80, 0);
    glVertex3v16(x, 80, 0);
    glEnd();
    glFlush(0);
}

int main(void)
{
    irqSet(IRQ_VBLANK, onVblank);
    irqEnable(IRQ_VBLANK);
    setupBackground();
    setupSprites();
    setup3d();
    consoleDemoInit();           // sub screen text console (bank C -> sub BG)

    int sx = 0, sy = 0, ang = 0;
    unsigned frame = 0;
    uint32_t tk = 0, tkMax = 0;
    cpuStartTiming(0);           // bus-cycle timer: cpuGetTiming() = 33.5 MHz ticks, the unit every number in the ports uses
    while (1) {
        uint32_t t0 = cpuGetTiming();
        scanKeys();
        u32 held = keysHeld();
        if (held & KEY_LEFT)  sx -= 2;
        if (held & KEY_RIGHT) sx += 2;
        if (held & KEY_UP)    sy -= 2;
        if (held & KEY_DOWN)  sy += 2;
        ang += 256;

        // sprites: OAM entries are written into the cache and copied to hardware in vblank by oamUpdate()
        for (int i = 0; i < 7; i++)
            oamSet(&oamMain, i, 20 + i * 32, 150, 0, 0, SpriteSize_16x16, SpriteColorFormat_256Color, SPRITE_GFX, -1, false, false, false, false, false);
        oamRotateScale(&oamMain, 0, ang, 256, 256);   // matrix 0: angle (0..32767 = full turn), scale 1.0 (8.8 fixed)
        oamSet(&oamMain, 7, 120, 90, 0, 0, SpriteSize_16x16, SpriteColorFormat_256Color, SPRITE_GFX, 0, true, false, false, false, false);

        if (held & KEY_A) draw3d(frame);
        else { glFlush(0); }

        uint32_t t1 = cpuGetTiming();
        tk = t1 - t0;
        if (tk > tkMax) tkMax = tk;

        printf("\x1b[0;0Hframe %u  vbl %u   ", frame, s_vbl);
        printf("\x1b[1;0Hticks %lu max %lu   ", (unsigned long)tk, (unsigned long)tkMax);
        printf("\x1b[2;0H(60 fps budget ~558000)  ");
        printf("\x1b[4;0HD-pad: scroll  A: 3D quad");

        swiWaitForVBlank();     // everything that touches VRAM / registers for the next picture goes right after this
        REG_BG1HOFS = sx;
        REG_BG1VOFS = sy;
        oamUpdate(&oamMain);
        frame++;
    }
    return 0;
}
