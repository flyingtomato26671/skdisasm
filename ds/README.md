# S3K DS

Port de Sonic 3 & Knuckles a Nintendo DS, traducido a C por partes a partir del disasm de este repositorio.
Se basa en `../nds-template` (lecciones del port de RSDKv4 a DS).

## Estado

| Paso | Estado |
|---|---|
| 1. ROM de DS que arranca | Listo: compila con BlocksDS (MSYS2 + Wonderful) |
| 2. Renderizar un nivel | Listo: visor de AIZ1 probado en DS (FG y BG, scroll por cruceta, parallax provisional) |
| 3. Sprites de Sonic | Listo, probado en DS: 251 cuadros y 36 animaciones, copia de tiles por cuadro como el DPLC |
| 4. Lógica del jugador | Listo, probado en DS (física, colisión, animación y cámara de Sonic traducidas de `sonic3k.asm`) |
| 5. HUD, objetos, menús, sonido | pendiente |

## Datos del juego

El repositorio no incluye ROMs ni datos convertidos. Para generarlos:

1. Pon tus ROMs en `../Split/` (`sk.bin` y `s3.bin`) y corre el split si las carpetas de datos no están completas.
2. Desde esta carpeta, convierte el nivel y los sprites:
   ```
   python3 tools/s3k_level.py                       # escribe nitrofs/levels/aiz1.*
   python3 tools/s3k_sprite.py                      # escribe nitrofs/sprites/sonic.spr y sonic.ani
   python3 tools/s3k_level.py --png aiz1.png        # opcional: dibuja el nivel completo
   python3 tools/s3k_sprite.py --png sonic.png      # opcional: hoja con todos los cuadros de Sonic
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

Prueba en PC de los sprites (compara contra `--png`: deben salir iguales los 251 cuadros, normales y volteados):
```
cc -O2 -Isource -o test_sprite tools/test_sprite.c source/sprite.c
./test_sprite nitrofs/sprites sonic salida.bin
```

## Controles del visor

| Botón | Acción |
|---|---|
| Cruceta | mover la cámara (B: rápido) |
| A / Y | siguiente / anterior animación |
| L / R | cuadro anterior / siguiente (pausa la animación) |
| X | reanudar la animación |
| SELECT | voltear a Sonic (mirar a la izquierda) |
| START | centrar la cámara en Sonic |

## Notas de la conversión

- `tools/compression.py`: descompresores Kosinski y Kosinski Moduled.
- La DS solo direcciona 1024 tiles por fondo y la Mega Drive 2048. AIZ1 usa 121 tiles en `$500+` (las llamas del incendio),
  así que el convertidor los mueve a huecos libres de `$000-$3FF` y ajusta los bloques. Los tiles de abajo de `$400` se quedan
  en su índice original para que la animación de tiles pueda escribir en el mismo lugar que en la Mega Drive.
- El bit de prioridad de la Mega Drive se guarda en el bit 15 de cada bloque. Por ahora el visor lo ignora; después servirá para
  dividir cada plano en dos fondos de la DS (alta y baja prioridad).
- El arte de la parte principal de AIZ1 (Primary + Main Level) es el que el juego carga al pasar X=`$1400`. La playa del inicio
  usa otro arte (`--level aiz1intro`).
- Sprites: las piezas de la Mega Drive miden 8, 16, 24 o 32 px y sus tiles van por columnas; en la DS solo hay 8, 16, 32 y 64
  y los tiles van por filas. `tools/s3k_sprite.py` rellena las piezas de 24 a 32 y reordena los tiles; al voltear, `spriteBuild`
  corrige la posición por ese relleno. Cada cuadro trae sus propios tiles (máximo 34) que se copian a VRAM cuando cambia el cuadro,
  igual que el DPLC del original.
- Los cuadros `$DA` en adelante usan `Sonic Extra.unc` (como `Sonic_Load_PLC2`).
- Las animaciones con duración `$FF`/`$FE`/`$FD` (caminar, correr, rodar, empujar) dependen de la velocidad en el original; mientras
  no haya física usan 4 cuadros fijos.

## Paso 4: controles

Vuelve a generar los datos (cambió `.sta` y hay archivos nuevos de colisión): `py tools\s3k_level.py` y `py tools\s3k_sprite.py`.

Cruceta = mover/agacharse/mirar arriba, A o B = saltar, abajo + salto = spindash, X = reiniciar, SELECT = cámara libre.
Prueba en PC: `cc -O2 -Isource -o test_player tools/test_player.c source/player.c source/collision.c source/level.c source/sprite.c && ./test_player nitrofs`

## Paso 5 (en curso): nivel completo

Hecho: anillos, fondo con deformacion, camara dinamica (AIZ1_Resize), loops (PathSwap), resortes, pinchos,
golpes con anillos esparcidos (Obj_Bouncing_Ring), muerte con caida y fundido a negro, y tiles animados (AniPLC).
Despues de actualizar, regenera los datos (`py tools\s3k_level.py` genera tambien `aiz1.ani`) y recompila.
Tambien: poste de control (la muerte reaparece ahi), plataformas flotantes, plataformas que se rompen y plantas de
primer plano con parallax. Falta:  enemigos, jefe, HUD y menus, bonus de estrellas del poste (20+ anillos).

- Enredaderas gigantes de AIZ1 (se balancean con `AIZ_vine_angle`, Sonic se agarra del asa y salta con A/B/C). Pendiente: la enredadera pequena (id 6).
