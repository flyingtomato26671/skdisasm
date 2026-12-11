// Fondo de AIZ1: traduccion de AIZ1_Deform + ApplyDeformation (s3.asm). Cada franja del fondo se mueve a una
// velocidad distinta; la DS lo hace con un scroll horizontal por linea (interrupcion de HBlank).
// Sin libnds, se prueba en PC. Sin el efecto de agua (AIZ1_ApplyDeformWater).
#ifndef DEFORM_H
#define DEFORM_H

#include <stdint.h>

#define DEFORM_LINES 192
#define DEFORM_MD_Y 16 // la pantalla de la DS empieza 16 lineas dentro de la de la Mega Drive
#define DEFORM_MD_X 32 // y 32 columnas

typedef struct {
    uint32_t wave; // HScroll_table+$3C: fase del ondeo, +$2000 por cuadro
} Deform;

// mdCamX/mdCamY = Camera_X/Y_pos de la Mega Drive (esquina de la pantalla de 320x224).
// Devuelve bgY (Camera_Y_pos_BG) y rellena hofs[i] = posicion X del fondo en la linea i de la DS (sin recortar).
int deformAIZ1(Deform *d, int mdCamX, int mdCamY, int32_t hofs[DEFORM_LINES]);

#endif
