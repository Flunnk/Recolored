[English](../CHANGES_FROM_UPSTREAM.md) | **Español**

# Cambios detallados respecto al proyecto original (`Project-Lumen-Etherion v1.0.0`)

Este documento detalla todos los cambios técnicos realizados en **Recolored `v0.1.0-beta`** respecto al punto de bifurcación del proyecto original:
* **Repositorio original:** [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (antes llamado `Prototyp-Project-Lumen-Etherion`)
* **Punto de fork:** commit `db644e0` (`v1.0.0`, 22/12/2026 — *One-Screen Widescreen 16:9 240Hz Edition*)
* **Lanzamientos posteriores del original (aún no integrados):**
  * `v1.0.1` (25/12/2026) y `v1.0.2` (26/12/2026) — PR #3 con integración de **RecompLauncher** (`recomplauncher.json`, `--prepare`, `--game`, paso de configuración sin ventana).
* **Motor base compartido:** [`ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp) (SDK `v0.6.2`).

---

## Resumen ejecutivo

Respecto a `Project-Lumen-Etherion v1.0.0` (que estaba fijado a EUR `CNFP01`, lógica bloqueada a 30 Hz con mezcla de fotogramas, save states vacíos, controles táctiles sin indicadores visuales y recompilación guest en `-O1`), **Recolored `v0.1.0-beta`** modifica/agrega **60 archivos de código y herramientas** en seis grandes pilares:

1. **Soporte nativo USA (`CNFE01`) y mejora del sistema de compilación**
2. **FPS nativos reales (30–240+ FPS) y sincronización de lógica**
3. **Full Save States 2.3.1 (formato `v2.2`, USA `CNFE01`) y restauración de máscaras de pintura GPU**
4. **Optimizaciones de CPU, Vulkan y stuttering + perfilador x64 y PGO**
5. **Rediseño de controles en una pantalla, indicadores adaptativos, diálogo enemigo y mouse híbrido**
6. **Higiene de repositorio solo de código fuente y documentación bilingüe**

---

## 1. Soporte USA (`CNFE01`) y sistema de compilación

| Área | Original `v1.0.0` | Recolored `v0.1.0-beta` |
|---|---|---|
| **Regiones soportadas** | EUR `CNFP01` fijo | **USA `CNFE01`** (`000500001F600A00`) + mapeos **EUR `CNFP01`** mantenidos |
| **Mapeo de direcciones** | Direcciones EUR fijas | [`pmcs_addrs.h`](../../runtime/src/pmcs_addrs.h) + `pmcs_delta` / `A()` / `H()` en [`build_pmcs.py`](../../tools/build_pmcs.py) |
| **Arranque directo del `.exe`** | Se cerraba sin `--game` | `main.cpp` lee `data-pmcs/install.json` automáticamente y valida `main.rpx` |
| **Compilación incremental** | `trace_main_tick` fallaba al reaplicarse | `replace_exact_gen()` idempotente, cachés por región, `-MMD`, hash SHA-256 (~28.8 s) |
| **Optimización guest (C)** | `-O1 --preserve-registers` | `-O3 -DPPC_NO_TRACE=1` con `CRLIVE`/`LEAF`/`NONLEAF` (**27,326 / 27,595** funciones) |
| **Optimización host (C++)** | `-O2` | `-O3 -march=x86-64-v3`, símbolos `-g` (`PMCS_NO_DEBUG=1`), Clang PGO opcional |
| **Vulkan SDK 1.4 y recetas** | Fallo con `VK_KHR_portability_subset`; `0` pipelines en GPUs distintas | Fix de SDK 1.4; carga portable `WWVKPR02` (6,018 pipelines en RX 6400) |
| **Guardado normal** | `SAVEFlushQuota` retornaba antes de escribir | Espera a `drain_save()` y propaga errores |

---

## 2. FPS nativos reales y correcciones de ritmo

Recolored añade **`Native FPS` (`pmcsFrameMode=0`)** impulsando el reloj `TimeMgr` (`f_025E2FF0`) con `frame_delta` escalado (`2.0` a 30 Hz, `1.0` a 60 Hz, `0.5` a 120 Hz, `0.25` a 240 Hz), conservando **`30 Hz + Blend (legacy)` (`pmcsFrameMode=1`)**.

### Subsistemas corregidos
* **Primitivas temporales ([`pmcs_ticks.h`](../../runtime/src/pmcs_ticks.h), [`pmcs_pacing.h`](../../runtime/src/pmcs_pacing.h)):** `TickBudget` (conserva fracciones), `IntegerTimer` (detecta reinicios), `ActionSamples` (conserva pulsaciones breves a 120+ FPS) y `RepeatSamples` (relojes separados por tabla en `f_0259E804`). Probado en 30–240 FPS con [`pmcs_ticks_test.cpp`](../../runtime/tools/pmcs_ticks_test.cpp).
* **Combate:** `BtlActionCommandMgr::Update` (`f_02121D80`) ya no pierde pulsaciones a 120 FPS (1 fotograma de `A` logra *«Genial»*); `HammerWait`, `FlowerWait` y `TimingWait` duran exactamente **1.367 s** a 30 y 120 FPS; `_MovePosition` corrige el *clamp* invertido; gravedad vertical, pintado/tweens de cartas, retraso del botín enemigo y medidor de tinta máxima (`PMeterLayout`: `f_0217D40C`, `f_0217D604`, `f_0217E6E0`, `f_0217F084`).
* **Diálogos y NPCs:** Ritmo de texto (`f_025E93EC`), temporizadores `RunAway`/`RunAwayLoop` (`f_02521858`, `f_02521AE0`), guard del frame 0 en `f_02510B9C` y recuperación de `waitframe(1.0f)` en `pmcs_frac_loop60()` (restaurando la velocidad al 100% del Shy Guy y Goombas a 90–120+ FPS).
* **Acompañantes en Puerto Prisma (Sprints 2.5, 2.6 y 2.7):**
  * **Sprint 2.5:** 10 sitios `Party`/`Chr` dependientes de FPS corregidos.
  * **Sprint 2.6 (`pmcs_party_step_assist`):** Peach y Toad suben las escaleras a 60–120 FPS (**3,274/3,274** comprobaciones geométricas).
  * **Sprint 2.7 (`pmcs_party_contact`):** Toad ya no bloquea el primer movimiento a la izquierda en el muelle (retoma seguimiento en el fotograma **6** en lugar del **63** a 60 FPS).
* **Opción QoL — `Fast battle card menu (QoL)`:** Activa por defecto en todos los FPS (incluido 30 FPS), acelera paneles y bandejas ~2.5× dejando scroll, colocación y comandos de acción a 1.0×.

---

## 3. Full Save States 2.3.1 (Formato `v2.2`, USA `CNFE01`)

Reemplaza el camino inactivo de WWHD (`0x0203593C`) por [`pmcs_savestate.cpp`](../../runtime/src/pmcs_savestate.cpp):
* **5 ranuras completas** con persistencia entre reinicios y **carga desde la pantalla de título (`F6` / `F2–F5`)** hacia el mapa, entrada `link` y progreso guardados.
* **Compresión LZ4** (bloques de 1 MiB), **SHA-256**, cabecera protegida con **DPAPI de Windows**, escritura atómica y respaldos **`slotN.bin.bak`**.
* **Compatibilidad entre compilaciones** (`CNFE01-2.2-abi1`) con `allocation_site()`.
* **Restauración de máscaras `R8` 64×64 de GPU:** Soluciona Mario, Peach y Toad blancos tras cargar (probado también con `resScale > 1.0`).

---

## 4. Optimizaciones de CPU, Vulkan y Stuttering

### CPU total (`OSYieldThread` backoff — Paso 4)
| Métrica (`TN_PortArea`, 8 s) | 30 FPS Antes | 30 FPS Después | 120 FPS Antes | 120 FPS Después |
|---|---:|---:|---:|---:|
| **CPU total del proceso** | `299.9%` núcleo | **`38.1%` (-87%)** | `311.4%` núcleo | **`129.6%` (-58%)** |
| Tiempo kernel | `78.0%` | **`4.5%`** | `65.4%` | **`4.9%`** |
| 3 hilos I/O de sondeo | `86–92%` c/u | **`<0.2%` c/u** | `62–75%` c/u | **`<0.2%` c/u** |

### Eliminación de tirones de pipelines (`stutter.log`)
* **Slab suballocator Vulkan de 64 MiB:** `imgMk` pasó de `75.8 ms → 10.5 ms` (**59 texturas: `22.7 ms → 0.4 ms`, 57× más rápido**).
* **Checkpoints diferidos:** Eliminó el tirón periódico de ~98 ms al guardar caché durante la partida.
* **Fix de `condition_variable::wait_for(1ms)` en `llvm-mingw`:** Evitó el spin al 100% que ahogaba a los compiladores de shaders durante 350–665 ms.
* **Guard `peek_z` de WWHD eliminado (`#ifndef PMCS_CNFP01`):** `pWait` bajó de **`4,379.2 ms → 59.7 ms` (-98.6%)**, picos `>100 ms` de **`11 → 0`**, y en una captura posterior a 120 FPS (26,142 fotogramas) marcó **`pWait = 0.0 ms / 0`**.

### Progresión del hilo `render` (`rprof`, 1,000–1,578 draws/f)
* Base (`134319`): `6.82 µs/draw` (`8.64 ms` render CPU)
* Ronda 1 (`191642`): `5.59 µs/draw` (`park_sleep_until`, `decode_level`, `DMAECopyMem` `HostWrite` — SEH `0.77% → 0.00%`)
* Ronda 2 (`192419`): `5.64 µs/draw` (`ExpHeap` `1.78% → 0.13%`, `memcmp` inline)
* Ronda 2+P (`193155`): `4.85 µs/draw` (`partial continuation` activo por defecto)
* Opt R1/R2 (`150157`/`151305`): `4.39 → 4.16 µs/draw` (cachés front, descriptores open-addressed, `decode_level_into()`, `-O3 -march=x86-64-v3`)
* **120 FPS (`155049`): `4.12 µs/draw` (`5.33 ms` render CPU, -39.6% vs Base)** + compilación Clang PGO (`6,068` funciones, `87.7B` contadores).

---

## 5. Controles de una pantalla, indicadores, diálogo y mouse híbrido

* **Mouse híbrido:** Clic izquierdo toca el GamePad incluso con mando conectado, bloqueando cámara/bindings accidentales y ocultando el cursor tras 2 s inactivo.
* **Batalla:** Desactiva confirmar/cancelar con palanca izq. ↑↓; **`R` / `Plus`** avanzan *Carta lista*, *Color listo* y *Lanzar*; **`A`** lanza en la fase final; `L`/`R` preservados para giro cuando no hay cartas elegidas.
* **Indicadores adaptativos (`Battle & Pause`):** Estilos Nintendo / Xbox / PlayStation / GameCube / Teclado, insignia `A` dinámica sobre la carta enfocada, *fade-in* de `0.10 s` al inicio y fix de `B` en la intro (`mgr + 0x08DB`).
* **Diálogo enemigo en pantalla:** Decodificado en `pmcs_battle_talk_tick()`, respetando la duración real (eliminado cierre prematuro `st == 14`).
* **Menú de Pausa sin cursor circular:** `L`/`ZL` y `R`/`ZR` cambian pestañas; **Estado** con scroll nativo; **Cartas** con scroll de batalla (`r0 == 0 || r0 == 3`), `Y` Repartir, `X` Detalles, `A` Descartar; **Objetos** en cuadrícula de 2 columnas con `Y` sincronizado (`f_0241C294`) y marco naranja.

---

## 6. Atribución y estado del traspaso de Codex

El desarrollo combinó **Google Antigravity** (7 sesiones) y **ChatGPT Codex** (4 sesiones) sobre **Project-Lumen-Etherion `v1.0.0`** y **ZeldaWWHDRecomp**.

| Punto del reporte de Codex (25 dic.) | Estado en `v0.1.0-beta` (26 dic.) |
|---|---|
| Full Save States 2.0 → 2.3.1 | ✅ Integrado y verificado (USA `CNFE01`) |
| Sprint 2.6 escaleras y Sprint 2.7 muelle | ✅ Integrado y verificado (`3,274` pruebas + muelle) |
| Combate `TickBudget` y `RepeatSamples` | ✅ Integrado y verificado (`1.367 s`, 1 frame `A`) |
| Shy Guy lento a 90–120 FPS | ✅ Corregido el 26 dic. (`pmcs_frac_loop60`) |
| CPU ~300% a 30 y 120 FPS | ✅ Corregido el 25 dic. (`-87%` @ 30, `-58%` @ 120) |
| Subida de tinta máxima del martillo | ✅ Corregido el 25 dic. (`PMeterLayout`) |
| Opción QoL del menú de cartas | ✅ Agregada el 25 dic. (activa por defecto) |
| Controles de batalla y pausa en 1 pantalla | ✅ Implementado el 26 dic. |
| Goomba parcialmente sin color | ⚠️ Abierto para Save States `2.3.2+` |
| Botín en más enemigos / jefes / Cosas | ⚠️ Requiere más pruebas en beta |
