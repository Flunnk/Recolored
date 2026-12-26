# Recolored `v0.1.0-beta` — Paper Mario: Color Splash Recompiled

**English** | [Español más abajo](#español)

First public beta release of **Recolored**, a Windows x64 + Vulkan static recompilation fork of [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.0.0`, commit `db644e0`) built on [`ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp).

> **Note:** This is a **source-only** release. No copyrighted Nintendo assets, ROMs, keys, shader caches, or compiled game executables are included. You must supply your own legally dumped Loadiine folder of *Paper Mario: Color Splash* to compile.

### Highlights
* **USA (`CNFE01`) Support** alongside maintained **EUR (`CNFP01`)** address mappings (`pmcs_addrs.h`).
* **Custom Recolored Branding:** Original paint-bucket logo (`docs/assets/logo.png`), multi-resolution Windows icon (`cmake/windows/recolored.ico`) applied to the launcher, game executable, title bar, and taskbar, and updated window title (`Paper Mario: Recolored`).
* **True Native High Framerate (`30 / 60 / 90 / 120 / 180 / 240 / Auto / Unlocked`)** using `TimeMgr`'s real `frame_delta` clock with zero alpha-blend ghosting (plus legacy `30 Hz + Blend` mode).
* **Extensive High-FPS Logic Fixes:**
  * Battle Action Commands preserve 1-frame `A` taps at 120 FPS; Hammer/Flower/Timing waits match 30 FPS (`1.367 s`).
  * Fixed Mario approach clamp, gravity, card painting/tweens, separated auto-repeat clocks, enemy loot timing, `PMeterLayout` hammer max-paint level-up animations, dialogue pacing, and `waitframe(1.0f)` recovery for chasing NPCs (Shy Guy & Goombas).
  * **Party Followers (Sprints 2.6 & 2.7):** Peach & Toad climb Port Prisma stairs at 60–120 FPS (`3,274` checks passing) and Toad no longer blocks Mario's first leftward step on the dock (`63 → 6` frames).
  * Optional **`Fast battle card menu (QoL)`** (`F1 → Graphics`, ON by default) — speeds up panels/trays ~2.5× while keeping scrolling, placement, and combat action commands at 1.0×.
* **Full Save States 2.3.1 (format `v2.2`, USA `CNFE01`):** 5 slots, Title Screen loading (`F6` / `F2–F5`) with dynamic stage routing, LZ4 + SHA-256 + Windows DPAPI, `.bak` backups, cross-build ABI compatibility (`CNFE01-2.2-abi1`), and GPU `R8` 64×64 paint-mask restoration.
* **Single-Screen Controller & Hybrid Mouse Overhaul:**
  * Hybrid Mouse Touchscreen active simultaneously with a connected controller (cursor auto-hides after 2 s idle).
  * Enhanced Battle Controls (`R` / `Plus` advance Card Ready / Color Ready / Flick, `A` launches on Flick; Left Stick Up/Down disabled during selection).
  * Adaptive on-screen button prompts for **Battle & Pause** (Nintendo / Xbox / PlayStation / GameCube / Keyboard) with `0.10 s` intro fade-in and dynamic `A` badge on focused card.
  * On-screen **Enemy Battle Dialogue** bubbles matching full in-game duration.
  * Cursor-free **Pause / Status Menu** (`L`/`ZL` & `R`/`ZR` switch tabs, native Status scroll, battle-style Cards deck scroll + `Y` Sort / `X` Details / `A` Trash, 2-column Items grid + synchronized `Y` Key Items/Mail + `A` Inspect).
* **Major Performance & Stutter Wins:**
  * Total CPU reduced **-87% at 30 FPS** (`299.9% → 38.1%`) and **-58% at 120 FPS** (`311.4% → 129.6%`).
  * Pipeline stall time (`pWait`) cut **-98.6%** (`4,379.2 ms → 59.7 ms`; >100 ms hitches `11 → 0`; `0` stalls in 120 FPS test run).
  * Heavy-scene draw cost reduced **-39.6%** (`6.82 → 4.12 µs/draw`) via 64 MiB Vulkan slab suballocator (**57× faster** burst texture creation), default-on `partial continuation`, front/open-addressed caches, zero-copy `decode_level_into()`, `ExpHeap` hints, `HostWrite` on `DMAECopyMem`, `-O3 -march=x86-64-v3`, and Clang PGO.
  * Added Windows x64 sampling profiler (`profile_cpu.bat` + Speedscope) and `stutter.log`.

### Known Issues
* Tested mainly through the early game (Port Prisma, `TN_RedArea`, `TN_YellowArea`, `R1_Tutorial`). Bosses, Things, late-game Cutouts, and minigames still need broader beta testing.
* Full Save States are USA (`CNFE01`) only, interactive field only, sensitive to language & session `AS_Build` stack layout; a reported partial unpainted Goomba surface case remains under investigation for Save States `2.3.2+`.
* Upstream `Project-Lumen-Etherion` `v1.0.1` / `v1.0.2` (RecompLauncher support) are not merged yet.

Full details: [README.md](../README.md) · [CHANGELOG.md](../CHANGELOG.md) · [docs/CHANGES_FROM_UPSTREAM.md](CHANGES_FROM_UPSTREAM.md)

---

<a id="español"></a>

## Español

Primera versión beta pública de **Recolored**, un fork solo de código fuente para Windows x64 + Vulkan de [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.0.0`, commit `db644e0`), basado en [`ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp).

> **Aviso legal:** No incluye archivos protegidos de Nintendo, ROMs, claves, cachés de shaders ni ejecutables compilados del juego. Debes aportar tu propia copia legal extraída en formato Loadiine de *Paper Mario: Color Splash*.

### Novedades principales
* **Soporte USA (`CNFE01`)** manteniendo compatibilidad con **EUR (`CNFP01`)**.
* **Identidad visual propia de Recolored:** Logo personalizado (`docs/assets/logo.png`), icono Windows multi-resolución (`cmake/windows/recolored.ico`) aplicado al lanzador, al ejecutable, a la barra de título y a la barra de tareas, y título de ventana actualizado (`Paper Mario: Recolored`).
* **FPS nativos reales (`30 / 60 / 90 / 120 / 180 / 240 / Auto / Unlocked`)** sin *ghosting* (conservando modo `30 Hz + Blend`).
* **Correcciones de ritmo a altos FPS:** Comandos de batalla (1 frame de `A` a 120 FPS = *«Genial»*), martillo/flor (`1.367 s` exactos), subida de tinta máxima (`PMeterLayout`), diálogos, botín enemigo, persecución de Shy Guy/Goombas (`waitframe(1.0f)`), acompañantes en escaleras (Sprint 2.6) y muelle (Sprint 2.7), más opción **`Fast battle card menu (QoL)`** activa por defecto.
* **Full Save States 2.3.1 (formato `v2.2`, USA `CNFE01`):** 5 ranuras, carga desde el título (`F6` / `F2–F5`), LZ4 + SHA-256 + DPAPI, respaldos `.bak`, compatibilidad entre compilaciones y restauración de máscaras GPU `R8` 64×64.
* **Controles en una pantalla y mouse híbrido:** Toque con mouse simultáneo al mando (auto-oculta cursor tras 2 s), controles mejorados de batalla (`R`/`Plus`/`A`), indicadores adaptativos en Batalla y Pausa, diálogo enemigo en pantalla y rediseño sin cursor del menú de Pausa (`L`/`ZL`, `R`/`ZR`, scroll de Cartas y cuadrícula de Objetos).
* **Rendimiento:** **-87% CPU @ 30 FPS**, **-58% CPU @ 120 FPS**, **-98.6% tiempo `pWait`**, **-39.6% costo por draw** (`6.82 → 4.12 µs/draw`), slab Vulkan de 64 MiB (**57× más rápido**), PGO y perfilador x64 (`profile_cpu.bat`).

Consulta todos los detalles en: [README.es.md](../README.es.md) · [docs/es/CHANGES_FROM_UPSTREAM.es.md](es/CHANGES_FROM_UPSTREAM.es.md)
