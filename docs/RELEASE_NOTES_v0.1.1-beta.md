# Recolored `v0.1.1-beta` — Paper Mario: Color Splash Recompiled

**English** | [Español más abajo](#español)

Maintenance beta release focused on **three high-FPS gameplay fixes** (60–240+ FPS) plus the **portable Windows x64 installer improvements** added since `v0.1.0-beta`.

> **Legal Notice:** No copyrighted Nintendo game assets, ROMs, keys, shader caches, or compiled game executables are included. You must supply your own legally dumped Loadiine copy of *Paper Mario: Color Splash* (USA `CNFE01` or EUR `CNFP01`) to build and run Recolored locally.

### High-FPS Gameplay Fixes (All 3)
1. **Zone Transition, Stair & Scripted Walk Speed (`fld::player::UpdateMove`, patch `# 18`)**
   * **Bug:** When entering a new zone (`as_map_link.bin.lz` → `mapLinkEnterDefaultBero` → `mapLinkEnterMario`), walking up/down stairs, `FallMove`, or during 15 scripted map walks, Mario walked out at **2× speed at 60 FPS, 3× at 90 FPS, and 4× at 120 FPS** because `fld::player::UpdateMove(int frame)` did not read `TimeMgr`.
   * **Fix:** Added `pmcs::FractionalMoveTimer` (`runtime/src/pmcs_ticks.h`), transient `GuestClocks::updateMoves` + hooks `pmcs_update_move_init` / `pmcs_update_move_scale` / `pmcs_update_move_finish` (`runtime/src/pmcs_events.cpp`), and 3-site patches on USA `f_0257EA7C` / EUR `f_0257EB58` (`tools/build_pmcs.py`). Preserves exact total distance (`frames * speed`) and authentic 30 FPS duration at any framerate without altering the `v2.2` save-state format or expiring while paused in `F1`.
2. **World Map >60 FPS Control Lock (`wmap_arrival_timer`, patch `# 19`)**
   * **Bug:** At **90 FPS or higher**, stopping on a level node on the World Map froze controls (unable to enter the level or move again) unless clicking the window or using `Alt+Tab`. The 5-frame (`60 Hz`) arrival cooldown stored in `int16_t` truncated `delta60 < 1.0` back to `0` every frame (`0 + delta60 → 0`).
   * **Fix:** Patched `f_02672B48` (USA) / `f_02672C24` (EUR) in `tools/build_pmcs.py` to accumulate the cooldown fractionally via `pmcs_frac_add_i`.
3. **Dropped Battle Cards, Coins & Pickups Despawning Too Fast Above 30 FPS (`item_despawn_lifetime_30hz` & `item_despawn_blink_30hz`, patch `# 20`)**
   * **Bug:** Above 30 FPS, dropped Battle Cards, coins, hearts, and paint disappeared and blinked much faster than on Wii U, often leaving no time to pick them up, because their `+1/frame` lifetime and `2`-frame blink phase counters were unscaled.
   * **Fix:** Patched `f_022C1EFC` (USA) / `f_022C1F88` (EUR) in `tools/build_pmcs.py` using `pmcs_countup_30hz` with distinct per-counter keys (`c->r[31] ^ 0x2C1F4Cu` and `c->r[31] ^ 0x2C1FF4u`). Restores the authentic **`16.33 s`** lifetime (`340` solid frames = `11.33 s` + `150` blink frames = `5.00 s` at `15 Hz`) across 30–240+ FPS.

### Portable Windows x64 Installer Improvements (since `v0.1.0-beta`)
* **Self-contained local build package (`fc7989c`):** Packages both `CNFE01` and `CNFP01` Windows host builds, embedded Python, and launcher sources without game data.
* **Relocatable installs (`83216c0`):** Setup copies and verifies `code/`, `content/`, and `meta/` into `data-pmcs/game/` so the whole Recolored folder can be moved after setup.
* **Automatic compiler cleanup (`138149e`):** Removes the downloaded LLVM-MinGW toolchain (~715 MiB freed) and temporary files automatically after a successful build. Older installs can hold **Shift** at launch and click **Remove downloaded compiler**.

### Verification
* Unit tests (`runtime/tools/pmcs_ticks_test.cpp`): regression checks for `FractionalMoveTimer` and `CountUp30Hz` dropped-item lifetime/blink cadence across `30, 40, 60, 90, 120, 180, 240` FPS (including recycled slot resets and irregular deltas).
* Installer & release packaging tests (`tools/installer/test_pmcs_setup.py`, `tools/test_package_release.py`).

### Download & How to Install / Update
* **Package:** `Recolored-v0.1.1-beta-windows-x86_64.zip` (`57.6 MiB`)
* **Checksum verification (PowerShell):** compare `Get-FileHash .\Recolored-v0.1.1-beta-windows-x86_64.zip` against `SHA256SUMS.txt`.
* **Fresh install:** Extract the entire ZIP to a short, writable folder (e.g., `C:\Games\Recolored`), run **`Paper Mario Color Splash Recompiled.exe`**, and select your extracted USA (`CNFE01`) or EUR (`CNFP01`) Loadiine folder.
* **Updating from `v0.1.0-beta`:** Extract the new ZIP over your existing Recolored folder (or copy your `data-pmcs/` folder into the new one). Hold **`Shift`** while launching **`Paper Mario Color Splash Recompiled.exe`** and choose **Repair** to recompile `recolored.exe` with the new fixes while keeping your saves and save states in `data-pmcs/user/`.

Full details: [README.md](../README.md) · [CHANGELOG.md](../CHANGELOG.md) · [docs/RELEASE_NOTES_v0.1.0-beta.md](RELEASE_NOTES_v0.1.0-beta.md)

---

<a id="español"></a>

## Español

Versión beta de mantenimiento enfocada en **tres correcciones importantes de FPS altos** (60–240+ FPS) más las **mejoras del instalador portátil para Windows x64** incorporadas desde `v0.1.0-beta`.

> **Aviso legal:** No incluye archivos protegidos de Nintendo, ROMs, claves, cachés de shaders ni ejecutables compilados del juego. Debes aportar tu propia copia legal extraída en formato Loadiine de *Paper Mario: Color Splash* (USA `CNFE01` o EUR `CNFP01`) para compilar y ejecutar Recolored localmente.

### Correcciones a altos FPS (las 3)
1. **Velocidad acelerada de Mario al cambiar de zona, usar escaleras y en escenas de script (`fld::player::UpdateMove`, parche `# 18`)**
   * **Problema:** Al entrar a una nueva zona (`as_map_link.bin.lz` → `mapLinkEnterDefaultBero` → `mapLinkEnterMario`), entrar/salir de escaleras, `FallMove` y en 15 scripts de mapa, Mario salía a **2× velocidad a 60 FPS, 3× a 90 FPS y 4× a 120 FPS** porque `fld::player::UpdateMove(int frame)` no leía `TimeMgr`.
   * **Solución:** Se añadió `pmcs::FractionalMoveTimer` (`runtime/src/pmcs_ticks.h`), `GuestClocks::updateMoves` (transitorio, sin alterar el formato de save state `v2.2` ni expirar al pausar con `F1`) junto con los hooks `pmcs_update_move_init` / `pmcs_update_move_scale` / `pmcs_update_move_finish` (`runtime/src/pmcs_events.cpp`), y los 3 parches en `f_0257EA7C` (USA) / `f_0257EB58` (EUR) (`tools/build_pmcs.py`). Conserva la distancia exacta (`frames * speed`) y la duración real de 30 FPS en cualquier tasa de fotogramas.
2. **Bloqueo de controles en el mapa del mundo arriba de 60 FPS (`wmap_arrival_timer`, parche `# 19`)**
   * **Problema:** A **90 FPS o más**, al detenerte sobre un nivel en el mapa del mundo los controles dejaban de responder (no dejaba entrar al nivel ni volver a moverte) hasta hacer clic en la ventana o usar `Alt+Tab`. El enfriamiento de llegada de 5 frames (`60 Hz`) en `int16_t` truncaba `delta60 < 1.0` a `0` en cada fotograma (`0 + delta60 → 0`).
   * **Solución:** Se parcheó `f_02672B48` (USA) / `f_02672C24` (EUR) en `tools/build_pmcs.py` para acumular el temporizador de forma fraccional con `pmcs_frac_add_i`.
3. **Cartas de batalla, monedas y objetos soltados desaparecían demasiado rápido arriba de 30 FPS (`item_despawn_lifetime_30hz` y `item_despawn_blink_30hz`, parche `# 20`)**
   * **Problema:** Por encima de 30 FPS, las cartas soltadas, monedas, corazones y pintura desaparecían y parpadeaban mucho más rápido que en Wii U, sin dar tiempo de recogerlos, porque sus contadores de `+1/frame` y parpadeo cada `2` frames no estaban escalados.
   * **Solución:** Se parcheó `f_022C1EFC` (USA) / `f_022C1F88` (EUR) en `tools/build_pmcs.py` mediante `pmcs_countup_30hz` con claves independientes (`c->r[31] ^ 0x2C1F4Cu` y `c->r[31] ^ 0x2C1FF4u`). Restaura la duración auténtica de **`16.33 s`** (`340` frames sólidos = `11.33 s` + `150` frames de parpadeo = `5.00 s` a `15 Hz`) en 30–240+ FPS.

### Mejoras del instalador portátil para Windows x64 (desde `v0.1.0-beta`)
* **Paquete autónomo de compilación local (`fc7989c`):** Empaqueta los hosts de Windows (`CNFE01` y `CNFP01`), Python embebido y fuentes del lanzador sin datos del juego.
* **Instalaciones portables (`83216c0`):** El asistente copia y verifica `code/`, `content/` y `meta/` dentro de `data-pmcs/game/` para poder mover la carpeta completa de Recolored.
* **Limpieza automática del compilador (`138149e`):** Elimina automáticamente LLVM-MinGW descargado (~715 MiB liberados) y los temporales tras compilar con éxito. En instalaciones anteriores puedes mantener **Mayús** al abrir y pulsar **Remove downloaded compiler**.

### Verificación
* Pruebas unitarias (`runtime/tools/pmcs_ticks_test.cpp`): regresiones para `FractionalMoveTimer` y `CountUp30Hz` (duración y parpadeo de objetos soltados) en `30, 40, 60, 90, 120, 180, 240` FPS, incluyendo reinicio de ranuras recicladas y deltas irregulares.
* Pruebas del instalador y empaquetado (`tools/installer/test_pmcs_setup.py`, `tools/test_package_release.py`).

### Descarga e instalación / actualización
* **Paquete:** `Recolored-v0.1.1-beta-windows-x86_64.zip` (`57.6 MiB`)
* **Verificar suma SHA-256 (PowerShell):** compara `Get-FileHash .\Recolored-v0.1.1-beta-windows-x86_64.zip` con `SHA256SUMS.txt`.
* **Instalación nueva:** Extrae todo el ZIP en una ruta corta con permisos de escritura (por ejemplo, `C:\Juegos\Recolored`), abre **`Paper Mario Color Splash Recompiled.exe`** y selecciona tu carpeta Loadiine USA (`CNFE01`) o EUR (`CNFP01`).
* **Actualizar desde `v0.1.0-beta`:** Extrae el nuevo ZIP sobre tu carpeta de Recolored conservando `data-pmcs/` (o copia tu carpeta `data-pmcs/` a la nueva). Mantén **`Mayús`** al abrir **`Paper Mario Color Splash Recompiled.exe`** y elige **Repair** para recompilar `recolored.exe` con las nuevas correcciones conservando tus partidas y save states en `data-pmcs/user/`.

Consulta todos los detalles en: [README.es.md](../README.es.md) · [CHANGELOG.md](../CHANGELOG.md) · [docs/RELEASE_NOTES_v0.1.0-beta.md](RELEASE_NOTES_v0.1.0-beta.md)
