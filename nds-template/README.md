# nds-template: starting point for a Nintendo DS ROM (BlocksDS)

Lessons from the RSDKv4 (Sonic 2) DS port in `flyingtomato26671/RSDKv4-edit`, branch `nds`, packaged so a new project starts
from something that builds, not from a blank page.

## Contents
| Path | What it is |
|---|---|
| `Makefile`, `source/main.cpp` | a minimal ROM: hardware tile background, OAM sprites with an affine (rotate/scale) sprite, one 3D quad, a sub-screen console with a bus-tick profiler, D-pad scroll. Everything is generated in code (no data files). |
| `reference/nds3d.c` | the geometry engine used as a polygon rasteriser (ortho and perspective set-ups, far-plane flag, 16-bit raw vertices, VRAM bank D as plain work RAM). |
| `reference/audio_ds.c` | sound effects and a streamed music ring buffer (ARM7 plays, ARM9 refills from SD; play position from the bus timer). |
| `reference/oam.cpp` | OAM cache, shared affine matrices and the software-fallback reasons. |
| `reference/input.c` | libnds keys to an engine input mask. |
| `docs/PORT_NOTES.md` | every hardware fact and fix found while porting: memory map, layers, OAM, audio, 3D, measured numbers. |
| `docs/PORTING_GUIDE.md` | what to change, adapt or rewrite when moving a small 2D engine to a few MB of RAM, in order, with pitfalls. |

## Build
Install BlocksDS (wonderful toolchain + `blocksds-*` packages), set `BLOCKSDS`, then `make` here. The ROM is `ds-template.nds`
(emulator: melonDS or DeSmuME; hardware: copy to the flash cart).
**Status:** `main.cpp` was written from the port's working code but not built in the environment that wrote it (no BlocksDS there):
build it first; fix any compile error before adding features.

## Rules that cost the most time (details in docs/)
1. VRAM accepts only 16/32-bit writes. Build bytes in RAM and copy as halfwords/words.
2. Touch VRAM and registers right after `swiWaitForVBlank()`; do the game work before it.
3. Measure in bus ticks (`cpuGetTiming`, 33.5 MHz; 60 fps = ~558000 ticks per frame) and show it on the sub screen.
4. Heap is about 1 MB of the 4 MB: use `static` arrays sized from the data, and VRAM banks as work RAM (LCDC mode) for big buffers.
5. Move work to hardware: tile maps for backgrounds, OAM affine for rotation/scale, 3D engine for polygons, HBlank DMA for per-line scroll.
6. Never decode assets at run time: convert on the PC, load ready data from the SD card (`fatInitDefault`).
