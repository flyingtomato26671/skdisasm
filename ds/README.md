# S3K DS

Port de Sonic 3 & Knuckles a Nintendo DS, traducido a C por partes a partir del disasm de este repositorio.
Se basa en `../nds-template` (lecciones del port de RSDKv4 a DS).

## Estado

| Paso | Estado |
|---|---|
| 1. ROM de DS que arranca | Listo: compila con BlocksDS (MSYS2 + Wonderful) |
| 2. Renderizar un nivel | Listo: visor de AIZ1 probado en DS (FG y BG, scroll por cruceta, parallax provisional) |
| 3. Sprites de Sonic | pendiente |
| 4. Lógica del jugador | pendiente |
| 5. HUD, objetos, menús, sonido | pendiente |

## Datos del juego

El repositorio no incluye ROMs ni datos convertidos. Para generarlos:

1. Pon tus ROMs en `../Split/` (`sk.bin` y `s3.bin`) y corre el split si las carpetas de datos no están completas.
2. Desde esta carpeta, convierte el nivel:
   ```
   python3 tools/s3k_level.py              # escribe nitrofs/levels/aiz1.*
   python3 tools/s3k_level.py --png aiz1.png   # además dibuja el nivel completo para revisarlo
   ```
   Requiere Python 3 (y Pillow solo para `--png`).
3. `make` empaqueta `nitrofs/` dentro del `.nds`.

## Compilar y probar

```
make            # genera s3k-ds.nds (melonDS, DeSmuME o flashcart)
```

Prueba en PC de la lógica de niveles, sin la DS (compone la imagen que mostraría la pantalla):
```
cc -O2 -Isource -o test_level tools/test_level.c source/level.c
./test_level nitrofs/levels aiz1 4896 958 salida.ppm
```

## Notas de la conversión

- `tools/compression.py`: descompresores Kosinski y Kosinski Moduled.
- La DS solo direcciona 1024 tiles por fondo y la Mega Drive 2048. AIZ1 usa 121 tiles en `$500+` (las llamas del incendio),
  así que el convertidor los mueve a huecos libres de `$000-$3FF` y ajusta los bloques. Los tiles de abajo de `$400` se quedan
  en su índice original para que la animación de tiles pueda escribir en el mismo lugar que en la Mega Drive.
- El bit de prioridad de la Mega Drive se guarda en el bit 15 de cada bloque. Por ahora el visor lo ignora; después servirá para
  dividir cada plano en dos fondos de la DS (alta y baja prioridad).
- El arte de la parte principal de AIZ1 (Primary + Main Level) es el que el juego carga al pasar X=`$1400`. La playa del inicio
  usa otro arte (`--level aiz1intro`).
