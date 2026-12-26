**English** | [Español](es/TECHNICAL_ARCHITECTURE.es.md)

# Technical Architecture — Recolored

Developer reference for the **Paper Mario: Color Splash** static recompilation (`CNFE01` USA & `CNFP01` EUR) built on **ZeldaWWHDRecomp** SDK `v0.6.2`.

---

## 1. Recompiler, Region Mapping & ABI Rules

### Entry Pipeline ([`tools/build_pmcs.py`](../tools/build_pmcs.py))
1. Identifies the dumped `code/main.rpx` (`CNFE01` USA `000500001F600A00` or `CNFP01` EUR).
2. Runs the Python PowerPC-to-C recompiler (`27,595` functions, `63` C translation units, `432/445` imports used).
3. Applies idempotent source patches to `build/gen/code_*.c` via `replace_exact_gen()`.
4. Compiles guest C with `-O3 -DPPC_NO_TRACE=1` (`CRLIVE` + `LEAF` + `NONLEAF` on `27,326` functions; patched sites stay plain `Cpu*` via `_PATCHED_EUR_SITES` / `--plain-sites`).
5. Compiles host C++20 runtime replacements with Clang/LLVM-MinGW (`-O3 -march=x86-64-v3`, `-g` unless `PMCS_NO_DEBUG=1`) and links them against prebuilt objects in `sdk/obj/`.
6. Runs `--build-identity`, validates `main.rpx` SHA-256, and installs into `data-pmcs/` via `tools/installer/pmcs_setup.py`.

### EUR ↔ USA `.text` Delta Table
`main.rpx` `.rodata`/`.data`/`.bss` match byte-for-byte between EUR and USA. `.text` uses constant piecewise offsets (`USA = EUR + pmcs_delta(eur_addr)`):

| EUR Address Range | Delta |
|---|---:|
| `< 0x02180000` | `0` |
| `0x02180000 .. 0x021DFFFF` | `-20` |
| `0x021E0000 .. 0x0230FFFF` | `-140` |
| `>= 0x02310000` | `-220` |

Always convert addresses using `A()` / `H()` in `build_pmcs.py` and constants in [`runtime/src/pmcs_addrs.h`](../runtime/src/pmcs_addrs.h).

> [!WARNING]
> **Critical ABI Rule**
>
> `build_pmcs.py` only recompiles `.cpp` files listed in `replacements` and links everything else from prebuilt `sdk/obj/` objects (`sdk/manifest.json`). **Do not change struct layouts or function signatures in headers shared with prebuilt SDK objects** (especially `runtime/src/gfx/vulkan/shaders.h`).

---

## 2. Native Framerate & Pacing Subsystem

* **Modes:** `pmcsFrameMode=0` (**True Native FPS**) vs `pmcsFrameMode=1` (**Legacy 30 Hz + Blend**).
* **Units:** `TimeMgr` (`f_025E2FF0`) steps in **60 Hz units** (`delta60 = 2.0` @ 30 FPS, `1.0` @ 60 FPS, `0.5` @ 120 FPS, `0.25` @ 240 FPS; `delta30 = delta60 * 0.5`).
* **Key Helpers:**
  * [`runtime/src/pmcs_pacing.h`](../runtime/src/pmcs_pacing.h) — framerate mode/targets, `logicTicks`, `totalDelta60`, `fastBattleMenu`.
  * [`runtime/src/pmcs_ticks.h`](../runtime/src/pmcs_ticks.h) — `TickBudget` (fractional carry), `IntegerTimer` (restart detection), `ActionSamples` (short button edge retention), `RepeatSamples` (per-table auto-repeat clocks).
  * [`runtime/src/pmcs_events.cpp`](../runtime/src/pmcs_events.cpp) — `pmcs_frame_delta`, `pmcs_frac_loop60()` (recovers skipped ticks across `waitframe(1.0f)` scripts), `pmcs_grav_step`, `pmcs_countup_30hz`, `pmcs_party_step_assist`, `pmcs_party_contact`.

---

## 3. Full Save States 2.3.1 (Format `v2.2`) & Roadmap

* **Files:** [`pmcs_savestate.cpp`](../runtime/src/pmcs_savestate.cpp), [`pmcs_state.h`](../runtime/src/pmcs_state.h), [`pmcs_state_file.h`](../runtime/src/pmcs_state_file.h), [`pmcs_stage.h`](../runtime/src/pmcs_stage.h), [`pmcs_state_paint.h`](../runtime/src/pmcs_state_paint.h).
* **Storage:** `data-pmcs/user/states/CNFE01/v2.2/slot{1..5}.bin` (plus `slot{1..5}.bin.bak`).
* **Contract:** `CNFE01-2.2-abi1` using canonical `allocation_site()` tags, RPX digest, profile binding, Windows DPAPI header sealing, 1 MiB LZ4 blocks, and SHA-256 checksums.
* **Capture Point:** `0x025E0CE0` (`LR=0x025DD644`), cooperatively parking worker/polling threads and verifying `files_idle()` + `gx2_ss_try_drain()`.
* **GPU Paint Masks:** Resident 64×64 `R8` masks captured per written view and restored on demand after `F6` (works at `resScale > 1.0`).

### Roadmap
* **2.3.2:** Identify persistent color/depth surfaces (e.g., partial Goomba paint & two differing 1280×720 views observed in Vulkan traces).
* **2.3.3:** Generation/view invalidation, shared-address handling, and resolution-scale restore.
* **2.3.4:** Versioned sections & manifest including console language.
* **2.3.5:** Automatic `.bak` recovery, migration, and failure-injection regression tests.
* **2.4:** Evaluate battle/dialog/complex cutscene states once field guarantees are complete.

---

## 4. Profiling, Stutter Diagnosis & PGO Workflow

### CPU Sampling & Flame Graphs
1. Double-click **`profile_cpu.bat`** (or run `.\profile_cpu.bat -AfterSeconds 15 -DurationSeconds 20 -Top 30`).
2. Close the game cleanly; outputs are written to `profiles/prof-<timestamp>_*`:
   * `_report.txt` — flat & call-stack summary per thread (`game`, `render`, `vk-record`).
   * `_rprof.txt` — extracted `[prof]` frame/draw phase timings from `latest.log`.
   * `_stacks.folded` — folded stacks for flame graphs.
   * `_speedscope.json` — open directly in [speedscope.app](https://www.speedscope.app).
   * `_stutter.log` — copied `captures/stutter.log` (`SLOW` frames >35 ms with `rcpu`/`ecpu`).

### Optional Clang PGO (Two-Step Build)
```powershell
$env:PMCS_HOST_PGO = "generate"; python tools/build_pmcs.py
# Play 2-3 minutes across heavy scenes and battles, then exit cleanly.
$env:PMCS_HOST_PGO = "use"; python tools/build_pmcs.py
```
*(Note: ThinLTO `PMCS_HOST_LTO=1` currently conflicts with a `thread_local` thunk in prebuilt `sdk/obj/runtime_src_main_profile.cpp.obj`; standalone PGO builds and links cleanly.)*

### Verification Tests
```powershell
python -m unittest tools/installer/test_pmcs_setup.py
python -m unittest tools/bench/test_thread_profile.py
python -B runtime/tools/pmcs_state_restart_test.py --installed --title --native --language 5
```

---

## 5. Key Environment Variables

| Variable | Purpose |
|---|---|
| `PMCS_GAME_DIR` | Path to extracted Loadiine game folder during build |
| `PMCS_NO_DEBUG=1` | Omit `-g` debug symbols when compiling host C++ |
| `PMCS_HOST_PGO=generate\|use` | Enable Clang Profile-Guided Optimization stages |
| `PMCS_HOST_OPT` / `PMCS_GUEST_OPT` | Override optimization level (default `-O3`) |
| `PMCS_FAST_BATTLE_MENU=0\|1` | Override `Fast battle card menu (QoL)` setting |
| `PMCS_PARTY_DEBUG=1` | Enable `captures/party_debug.log` follower diagnostics |
| `PMCS_SS_TRACE=1` | Enable Save State GPU inventory/mask diagnostics |
| `PMCS_SESSION_LOG=<path>` | Write session log to a custom path |
| `WWHD_VK_FASTPATH_PARTIAL=0` | Disable default-on partial draw continuation |
| `WWHD_VSYNC_SPIN_US=<us>` | Override Windows `park_sleep_until` spin window |
| `WWHD_SAMPLE_THREADS=<prefix>` | Enable Windows x64 sampling profiler |
| `WWHD_PROFILE=1` | Print `[prof]` render phase stats to log |
