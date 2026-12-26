[English](../TECHNICAL_ARCHITECTURE.md) | **Español**

# Arquitectura técnica — Recolored

Referencia para desarrolladores de la recompilación estática de **Paper Mario: Color Splash** (`CNFE01` USA y `CNFP01` EUR) construida sobre **ZeldaWWHDRecomp** SDK `v0.6.2`.

---

## 1. Recompilador, mapeo de regiones y regla de ABI

### Flujo de compilación ([`tools/build_pmcs.py`](../../tools/build_pmcs.py))
1. Identifica `code/main.rpx` (`CNFE01` USA `000500001F600A00` o `CNFP01` EUR).
2. Ejecuta el recompilador Python PowerPC→C (`27,595` funciones, `63` unidades C, `432/445` importaciones usadas).
3. Aplica parches idempotentes en `build/gen/code_*.c` con `replace_exact_gen()`.
4. Compila el código guest con `-O3 -DPPC_NO_TRACE=1` (`CRLIVE`/`LEAF`/`NONLEAF` en `27,326` funciones; los sitios parcheados permanecen en modo plano `Cpu*` vía `_PATCHED_EUR_SITES` / `--plain-sites`).
5. Compila los reemplazos C++20 del host con Clang/LLVM-MinGW (`-O3 -march=x86-64-v3`, `-g` salvo `PMCS_NO_DEBUG=1`) y enlaza contra los `.obj` precompilados de `sdk/obj/`.
6. Ejecuta `--build-identity`, valida el SHA-256 de `main.rpx` e instala en `data-pmcs/`.

### Tabla de desplazamiento `.text` (EUR → USA)
`.rodata`, `.data` y `.bss` son idénticos byte a byte. `.text` usa `USA = EUR + pmcs_delta(eur_addr)`:

| Rango EUR | Desplazamiento |
|---|---:|
| `< 0x02180000` | `0` |
| `0x02180000 .. 0x021DFFFF` | `-20` |
| `0x021E0000 .. 0x0230FFFF` | `-140` |
| `>= 0x02310000` | `-220` |

> [!WARNING]
> **Regla crítica de ABI:** No modifiques layouts de structs ni firmas en headers compartidos con los `.obj` precompilados de `sdk/obj/` (especialmente `runtime/src/gfx/vulkan/shaders.h`).

---

## 2. Subsistema de FPS nativos y pacing

* **Modos:** `pmcsFrameMode=0` (**Native FPS**) y `pmcsFrameMode=1` (**Legacy 30 Hz + Blend**).
* **Unidades:** `TimeMgr` (`f_025E2FF0`) usa unidades de **60 Hz** (`delta60 = 2.0` @ 30, `1.0` @ 60, `0.5` @ 120, `0.25` @ 240; `delta30 = delta60 * 0.5`).
* **Archivos clave:** [`pmcs_pacing.h`](../../runtime/src/pmcs_pacing.h), [`pmcs_ticks.h`](../../runtime/src/pmcs_ticks.h) (`TickBudget`, `IntegerTimer`, `ActionSamples`, `RepeatSamples`) y [`pmcs_events.cpp`](../../runtime/src/pmcs_events.cpp) (`pmcs_frac_loop60`, `pmcs_grav_step`, `pmcs_countup_30hz`, `pmcs_party_step_assist`, `pmcs_party_contact`).

---

## 3. Full Save States 2.3.1 (formato `v2.2`) y hoja de ruta

* **Archivos:** [`pmcs_savestate.cpp`](../../runtime/src/pmcs_savestate.cpp), [`pmcs_state.h`](../../runtime/src/pmcs_state.h), [`pmcs_state_file.h`](../../runtime/src/pmcs_state_file.h), [`pmcs_stage.h`](../../runtime/src/pmcs_stage.h), [`pmcs_state_paint.h`](../../runtime/src/pmcs_state_paint.h).
* **Ruta:** `data-pmcs/user/states/CNFE01/v2.2/slot{1..5}.bin` (+ `.bak`).
* **Contrato:** `CNFE01-2.2-abi1` con `allocation_site()`, SHA-256, LZ4 (1 MiB) y DPAPI de Windows.
* **Máscaras GPU:** Captura y restaura máscaras `R8` de 64×64 (incluyendo `resScale > 1.0`).
* **Próximas etapas:** `2.3.2` (superficies persistentes adicionales y caso Goomba), `2.3.3` (invalidación y direcciones compartidas), `2.3.4` (manifiesto con idioma), `2.3.5` (recuperación automática desde `.bak`), `2.4` (combate y diálogos).

---

## 4. Perfilado, `stutter.log`, PGO y pruebas

* Ejecuta **`profile_cpu.bat`** para generar `_report.txt`, `_rprof.txt`, `_stacks.folded`, `_speedscope.json` y `_stutter.log` en `profiles/`.
* **PGO de dos pasos:** `PMCS_HOST_PGO=generate` → jugar 2–3 min → cerrar limpio → `PMCS_HOST_PGO=use`. *(ThinLTO `PMCS_HOST_LTO=1` no es compatible aún por un thunk `thread_local` en `sdk/obj/runtime_src_main_profile.cpp.obj`.)*
* **Pruebas:**
  ```powershell
  python -m unittest tools/installer/test_pmcs_setup.py
  python -m unittest tools/bench/test_thread_profile.py
  python -B runtime/tools/pmcs_state_restart_test.py --installed --title --native --language 5
  ```
