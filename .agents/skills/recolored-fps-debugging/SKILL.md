---
name: recolored-fps-debugging
description: >-
  End-to-end workflow for diagnosing, fixing, testing, and rebuilding Native FPS
  (60/90/120/144/180/240/Unlocked) bugs in Paper Mario: Recolored across recompiled
  guest code (build/gen/code_*.c), AngelScript (.bin.lz), and the C++ runtime.
  Use when investigating framerate-dependent physics, animations, timers, or script
  desyncs/freezes in Recolored.
---

# Recolored Native FPS Debugging & Patching

## 1. Diagnose Root Cause (Read-Only)

1. **Inspect recompiled guest code** in `build/gen/code_*.c` (addresses are USA `CNFE01`).
2. **Inspect AngelScript bytecode** in `data-pmcs/game/content/Script/**/*.bin.lz` when behavior is driven by field/battle/NPC scripts.
3. **Check the 4 recurring Native FPS bug classes:**
   - **Unscaled 30 Hz per-frame steps or integer counters:** Scale continuous float increments by `pmcs_delta30()`; pace integer counters/timers with `TickBudget`, `IntegerTimer`, or `FractionalMoveTimer` (`runtime/src/pmcs_ticks.h`); linearly interpolate lookup tables stepped fractionally (e.g., `WindSample` / `pmcs_wind_sample`) instead of truncating indices.
   - **Unscaled per-frame exponential smoothing:** Convert 30 Hz alpha with `pmcs_exp_lerp(alpha30)` (`1 - (1 - a)^delta30`).
   - **AngelScript `waitframe(1.0f)` + `get*FrameCount()` truncation above 60 FPS:** Sub-1.0 `delta60` values truncate to `0` under `fTOi` (freezing loops like `as_npc_hei_roll` or slowing float loops). Handled centrally by `ScriptWaitFrameDelta` in `pmcs_wheel_wait` + `pmcs_script_frame_count`.
   - **Multi-script coroutine handoffs** (e.g., `R2_KinopioBoots` water wheels + pulse scripts): Model shared step/phase channels in `pmcs_ticks.h` and test across framerates, starting phases, scheduler orders, and frame hitches.

## 2. Implement Cleanly

1. **Pure-math state machine** in `runtime/src/pmcs_ticks.h` (header-only, no guest memory access so it can be unit-tested standalone).
2. **Runtime hook & state lifecycle** in `runtime/src/pmcs_events.cpp`:
   - Store per-object/context state inside `GuestClocks` and clear via `sync_clocks_epoch()` when save-state `generation` or `fieldGeneration` changes.
   - Bypass cleanly when `!pmcs::native_mode()` or 30 FPS.
3. **Guest patch site** in `tools/build_pmcs.py`:
   - Convert USA `build/gen/code_*.c` addresses to EUR (`CNFP01`) and wrap in `H(0x02xxxxxx)`.
   - Use `field_op` / `card_call` (or match both localized and `c->r[...]` / `c->f[...].ps0` forms with an idempotent guard).
4. **Unit tests** in `runtime/tools/pmcs_ticks_test.cpp`:
   - Cover 30/60/90/120/144/180/240 FPS, edge cases (hitches, jitter, pauses, resets/recycled slots, rounding near integer boundaries).

## 3. Verify (Windows PowerShell 5.1)

Use `;` (not `&&`) and check `$LASTEXITCODE`. For inline Python scripts, pipe a single-quoted here-string: `@' ... '@ | python -`.

1. **Compile and run standalone tick tests:**
   ```powershell
   $cxx = Get-ChildItem -Path "data\toolchain" -Recurse -Filter "x86_64-w64-mingw32-clang++.exe" | Select-Object -First 1 -ExpandProperty FullName
   & $cxx -std=c++20 -O2 -I runtime/src runtime/tools/pmcs_ticks_test.cpp -o build/pmcs_ticks_test.exe
   if ($LASTEXITCODE -eq 0) { & .\build\pmcs_ticks_test.exe }
   ```
   Expect `EXIT=0`.
2. **Verify EUR↔USA address parity:**
   ```powershell
   python tools/test_pmcs_addrs.py
   ```
   Expect 0 collisions and all literals bijectively mapped.
3. **Rebuild runtime:**
   ```powershell
   python tools/build_pmcs.py --runtime-only
   ```
   Expect `[build_pmcs] SUCCESS: data-pmcs\bin\recolored.exe`.
4. **Confirm protected files are untouched:**
   ```powershell
   Get-Item "data-pmcs\bin\recolored.exe","data-pmcs\bin\recolored-ruedas.exe","data-pmcs\bin\recolored-shyguy.exe","data-pmcs\save" | Select-Object Name, Length, LastWriteTime
   ```
