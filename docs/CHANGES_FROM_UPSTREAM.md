**English** | [Español](es/CHANGES_FROM_UPSTREAM.es.md)

# Detailed Changes From Upstream (`Project-Lumen-Etherion v1.0.0`)

This document details every engineering change made in **Recolored `v0.1.0-beta`** relative to the upstream fork point:
* **Upstream repository:** [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (originally named `Prototyp-Project-Lumen-Etherion`)
* **Fork point:** commit `db644e0` (`v1.0.0`, 2026-12-22 — *One-Screen Widescreen 16:9 240Hz Edition*)
* **Upstream releases published after fork point (not yet merged):**
  * `v1.0.1` (2026-12-25) & `v1.0.2` (2026-12-26) — PR #3 adding **RecompLauncher** integration (`recomplauncher.json`, `--prepare`, `--game`, windowless setup step).
* **Core engine beneath both projects:** [`ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp) (SDK `v0.6.2`).

---

## Executive Summary

Compared to `Project-Lumen-Etherion v1.0.0` (which targeted EUR `CNFP01` at 30 Hz logic with alpha-blend frame interpolation, no working save states, touch-less controller bindings without HUD prompts, and unoptimized `-O1` guest codegen), **Recolored `v0.1.0-beta`** modifies/adds **60 source & tooling files** (`+8,300+` / `-870+` lines vs `db644e0`) across six major pillars:

1. **Native USA (`CNFE01`) Support & Build System Overhaul**
2. **True Native High Framerate (30–240+ FPS) & Logic Pacing Fixes**
3. **Full Save States 2.3.1 (Format `v2.2`, USA `CNFE01`) & GPU Paint-Mask Restoration**
4. **CPU, Vulkan & Stutter Optimizations + Profiling / PGO Tooling**
5. **Single-Screen Controller, Adaptive Prompts, Enemy Dialogue & Hybrid Mouse Overhaul**
6. **Clean Source-Only Repository Hygiene & Bilingual Documentation**

---

## 1. USA (`CNFE01`) Support & Build Pipeline

| Area | Upstream `v1.0.0` | Recolored `v0.1.0-beta` |
|---|---|---|
| **Supported Regions** | EUR `CNFP01` hardcoded | **USA `CNFE01`** (`000500001F600A00`) + maintained **EUR `CNFP01`** mappings |
| **Address Mapping** | Fixed EUR addresses | [`pmcs_addrs.h`](../runtime/src/pmcs_addrs.h) + `pmcs_delta` / `A()` / `H()` in [`build_pmcs.py`](../tools/build_pmcs.py) |
| **Direct Executable Launch** | Failed silently without `--game` | `main.cpp` auto-reads `data-pmcs/install.json` and validates `main.rpx` with clear errors |
| **Incremental Rebuilds** | Re-applying `trace_main_tick` broke `--runtime-only`; shared cache | Idempotent `replace_exact_gen()`, region-isolated caches, `-MMD` header deps, SHA-256 flags check (~28.8 s incremental) |
| **Guest Codegen Optimization** | `-O1 --preserve-registers` | `-O3 -DPPC_NO_TRACE=1` with selective `CRLIVE` + `LEAF` + `NONLEAF` (**27,326 / 27,595** functions) |
| **Host Optimization** | `-O2` | `-O3 -march=x86-64-v3`, debug symbols (`-g`, opt-out via `PMCS_NO_DEBUG=1`), optional Clang PGO (`PMCS_HOST_PGO=generate\|use`) |
| **Vulkan SDK 1.4 & Recipes** | Failed on SDK 1.4 `VK_KHR_portability_subset`; `0` pipelines on non-matching GPUs | Fixed SDK 1.4 compatibility; portable `WWVKPR02` recipe catalog preload (6,018 pipelines on RX 6400) |
| **Save Reliability** | `SAVEFlushQuota` returned before disk drain | Drains pending writes and reports persistent write errors |

---

## 2. True Native High Framerate & Gameplay Pacing

Upstream `v1.0.0` locked game logic to **30 Hz** and alpha-blended consecutive frames up to 240 Hz, causing ghosting and higher input latency. Recolored introduces **`Native FPS` (`pmcsFrameMode=0`)** driving `TimeMgr` (`f_025E2FF0`) with real scaled `frame_delta` values (`2.0` at 30 Hz, `1.0` at 60 Hz, `0.5` at 120 Hz, `0.25` at 240 Hz) while keeping **`30 Hz + Blend (legacy)` (`pmcsFrameMode=1`)**.

### Subsystems Fixed for 30–240+ FPS Parity
* **Clock & Timer Primitives ([`pmcs_ticks.h`](../runtime/src/pmcs_ticks.h), [`pmcs_pacing.h`](../runtime/src/pmcs_pacing.h)):**
  * `TickBudget` preserves fractional remainder across variable frame deltas.
  * `IntegerTimer` detects script restarts even when reusing the same memory address.
  * `ActionSamples` preserves short button edges between 60 Hz history samples.
  * `RepeatSamples` + `pmcs_repeat_step()` separate auto-repeat clocks per table in `f_0259E804` (two tables polled per frame).
  * Verified via C++20 unit test ([`pmcs_ticks_test.cpp`](../runtime/tools/pmcs_ticks_test.cpp)) across 30, 40, 60, 90, 120, 180, and 240 FPS.
* **Battle Action Commands & Timers:**
  * `BtlActionCommandMgr::Update` (`f_02121D80`): no longer drops button taps when `(int)delta60 == 0` at 120 FPS.
  * `HammerWait` (`f_02493374`), `FlowerWait` (`f_0249386C`), `TimingWait` (`f_02493E64`): replaced integer truncation with `pmcs_frac_sub_i`.
  * `_MovePosition` (`f_024CE91C`): fixed inverted clamp (`min(remaining, 1)`).
  * Vertical gravity (`f_0224FCB4` / `pmcs_grav_step`), card painting speedups, 8-channel card tweens (`f_024243DC`), card auto-repeat (`f_0242C0BC`), enemy loot delays, and `PMeterLayout` hammer max-paint level-up animations (`f_0217D40C`, `f_0217D604`, `f_0217E6E0`, `f_0217F084` via `pmcs_countup_30hz`).
* **Dialogues & Field NPCs:**
  * Paced dialogue text scrolling/waits (`f_025E93EC`).
  * Paced `RunAway` / `RunAwayLoop` direction timers (`f_02521858`, `f_02521AE0`) and fixed `f_02510B9C` frame-0 guard.
  * Added `totalDelta60` recovery in `pmcs_frac_loop60()` so `waitframe(1.0f)` loops (`ChaseLoop` / `ChaseHeightLoop` in 8 scripts including `as_npc_hei` Shy Guy and Goombas) run at full 100% speed at 90–120+ FPS instead of 50%.
* **Party Followers (Port Prisma — Sprints 2.5, 2.6, 2.7):**
  * **Sprint 2.5:** Fixed 10 frame-counted `Party`/`Chr` sites (breadcrumb buffer, overlap push-out, exponential damping, stuck/ledge timers).
  * **Sprint 2.6 (`pmcs_party_step_assist`):** Peach & Toad became stuck on the first step at ≥60 FPS because a second low collision pass (`step` in `f_021D1D20`) cancelled reduced horizontal motion when `collider + 0x44DF` stayed `0`. Temporarily enables `+0x44DF` with strict pointer/vtable/actor validation and restores it after resolution. Passed **3,274/3,274** isolated geometry checks across 30, 60, 90, and 120 FPS.
  * **Sprint 2.7 (`pmcs_party_contact`):** Moving left first on the dock caused stationary Toad to push Mario back (`f_02284118`). Scaling horizontal contact push by `delta30` reduced Toad's follow-resume frame from **63 → 6** at 60 FPS (baseline 30 FPS: frame **4**).
* **Optional QoL — `Fast battle card menu (QoL)`:**
  * Enabled by default at all framerates (including 30 FPS), configurable in `F1 → Graphics` (`pmcsFastBattleMenu` / `PMCS_FAST_BATTLE_MENU`). Accelerates battle menu panels and tray transitions (`f_02630994`, `f_02631F64`, transition wait `0x02430694` USA / `0x02430770` EUR) by ~2.5× while leaving card scrolling, card placement (`f_024243DC`), and combat action commands at authentic 1.0× speed.

### Verified Combat Timing Results (Controlled Simulation)
| Test Case | 30 FPS | 120 FPS | Result |
|---|---:|---:|---|
| Wasted painted hammer timeout (no `A`) | `1.367 s` (41 frames) | `1.367 s` (164 frames) | Exact match |
| Hammer with **1-frame `A` tap** at 120 FPS | — | Pressed f6590 → read f6591 → `"Great"` | Registered cleanly |
| Jump attack on Goomba (no extra `A`) | `68 → 71` coins | `68 → 71` coins | Exact match |
| Baldo returning to pocket | Visible 1714 / saved 1718 | Visible 2356 / saved 2372 | Compatible window |
| Stair Toad running sequence | `1.200 s` | `1.167 s` | ~33 ms delta |

---

## 3. Full Save States 2.3.1 (Format `v2.2`, USA `CNFE01`)

Upstream's inherited `savestate.cpp` was hooked to Wind Waker HD's `0x0203593C` and never fired in Color Splash — all 5 slots remained permanently empty.

Recolored replaces it with [`runtime/src/pmcs_savestate.cpp`](../runtime/src/pmcs_savestate.cpp), [`pmcs_state.h`](../runtime/src/pmcs_state.h), [`pmcs_state_file.h`](../runtime/src/pmcs_state_file.h), [`pmcs_stage.h`](../runtime/src/pmcs_stage.h), and [`pmcs_state_paint.h`](../runtime/src/pmcs_state_paint.h):
* **Safe capture point:** `patch_state_tick()` hooks `0x025E0CE0` (`LR=0x025DD644`), cooperatively pauses worker & polling I/O threads, waits for `files_idle()` and `gx2_ss_try_drain()`.
* **Full coverage:** Captures sparse MEM2 up to `0x54000000`, MEM1, FG bucket, runtime heap, threads, AX audio, GX2, UnitHeaps, events, queries, clock, stage/entry identity, and paint state.
* **Security & durability:** 1 MiB chunked LZ4 compression, SHA-256 verification, Windows DPAPI header protection, strict target re-validation before commit, atomic replacement, and **`slotN.bin.bak` backup rotation**.
* **Cross-process Title Screen loading (`2.1` → `2.2`):** Pressing `F6` (or `F2–F5`) on the Title Screen drives the game's own transition into the saved stage, entry `link`, and `cleared` flag (tested across `TN_PortArea`, `TN_RedArea`, `R1_Tutorial`, `DR_RedRoom` at 30 & 60 FPS; 4 real user slots verified at 60 FPS / 1.5× in Spanish).
* **Cross-build ABI compatibility (`CNFE01-2.2-abi1`):** `allocation_site()` maps known allocations to canonical tags instead of tying files strictly to a single executable hash.
* **GPU Paint-Mask Restoration:** Reads and restores resident 64×64 `R8` GPU paint masks (plus fallback initialization for older v2.2 slots), fixing white/unpainted Mario, Peach, and Toad after `F6` (tested at `resScale > 1.0`, including cross-build runs capturing 26–32 masks).

---

## 4. Performance, Stutter Fixes & Profiling Tooling

### 4.1 Total Process CPU (`OSYieldThread` Backoff — Step 4)
Three idle background I/O threads (`fs::Manager loadDoneManager`, `save::Fs taskManager`, `fs::Manager cmdManager`) were busy-spinning inside `OSYieldThread()` (`f_025E1FF4`). Adding adaptive 1–2 ms backoff when idle produced:

| Metric (`TN_PortArea`, 8 s window) | 30 FPS Before | 30 FPS After | 120 FPS Before | 120 FPS After |
|---|---:|---:|---:|---:|
| **Total process CPU** | `299.9%` core | **`38.1%` (-87%)** | `311.4%` core | **`129.6%` (-58%)** |
| Kernel CPU time | `78.0%` | **`4.5%`** | `65.4%` | **`4.9%`** |
| 3 polling I/O threads | `86–92%` each | **`<0.2%` each** | `62–75%` each | **`<0.2%` each** |

### 4.2 Pipeline Stutter Elimination (`stutter.log`)
* **64 MiB Vulkan Device-Local Slab Suballocator** (`surfaces.cpp`): Eliminated per-texture WDDM `vkAllocateMemory()` stalls — zone-load `imgMk` dropped from `75.8 ms → 10.5 ms` (**59 textures: `22.7 ms → 0.4 ms`, 57× faster**).
* **Deferred Cache Checkpoints:** Moved `checkpoint_pipeline_cache()` / `checkpoint_shader_cache()` out of active gameplay (removing ~98 ms periodic hitches) to `F1` menu open, 30-minute fallback, and exit.
* **`llvm-mingw` `condition_variable` 0-ms Spin Fix:** `wait_for(1ms)` truncated sub-ms waits to `0 ms` in `SleepConditionVariableSRW`, starving compiler workers for 350–665 ms. Fixed with ≥2 ms / 8 ms condition waits in `pipeline_demand.cpp`, `shaders.cpp`, `shader_compiler.cpp`, and `gx2_core.cpp`.
* **WWHD `peek_z` Guard Removal:** Wrapped `depthFacts.peeked = true` under `#ifndef PMCS_CNFP01` in `draw.cpp` so 3D depth draws no longer forced synchronous pipeline waits; added non-blocking `aoPrivateReplay` poll.

| Pipeline Stutter Metric (Live Zones + Battles) | Before (`151305`) | After (`153135`) | Change |
|---|---:|---:|---:|
| Total frames captured | `14,525` | `22,534` | +55% longer run |
| Frames with `pWait > 0` | `27` (51 pipelines) | **`1`** (2 pipelines) | **-96%** |
| Total time stalled in `pWait` | `4,379.2 ms` | **`59.7 ms`** | **-98.6%** |
| `pWait` hitches `> 100 ms` | `11` (peak `874.6 ms`) | **`0`** | **-100%** |
| Slow frames (`> 35 ms`) per 1,000 | `6.47 / 1000` | **`2.00 / 1000`** | **3.2× fewer** |
| Clean 10 s windows (0 hitches) | `4 / 25` (16%) | **`21 / 38` (55%)** | **3.4× more** |

*(Subsequent 120 FPS capture `155049` across 26,142 frames recorded **`pWait = 0.0 ms / 0`** and **`1.45 slow frames / 1000`**.)*

### 4.3 Render & Game Thread CPU Progression (`rprof`, 1,000–1,578 draws/frame)
| Stage | Draws/f | Render CPU | `draw` Cost (`µs/draw`) | Key Optimizations Applied |
|---|---:|---:|---:|---|
| Base (`134319`) | 1,184 | `8.64 ms` | `6.82 µs` | Baseline x64 sampler |
| R1 (`191642`) | 1,398 | `9.44 ms` | `5.59 µs` | `park_sleep_until` spin trim, `decode_level`, `DMAECopyMem` `HostWrite` (SEH `0.77% → 0.00%`) |
| R2 (`192419`) | 1,187 | `7.74 ms` | `5.64 µs` | `ExpHeap` bucket hints (`1.78% → 0.13%`), inline `memcmp` in `draw_runs.h`, `apply_small_regs` fast path |
| R2+P (`193155`) | 1,253 | `6.94 ms` | `4.85 µs` | Default-on `partial continuation` (`draw.cpp`) |
| Opt R1 (`150157`) | 1,347 | `6.71 ms` | `4.39 µs` | Stage gen counters, `fetchFront`/`vsFront`/`psFront` caches, `sampled_texture` front cache, `-O3 -march=x86-64-v3` |
| Opt R2 (`151305`) | 1,185 | `5.89 ms` | `4.16 µs` | Open-addressed `SubmissionDescriptorCache` & `memo.uploaded`, `packCache` stability, `decode_level_into()` |
| **120 FPS Run (`155049`)** | **1,076** | **`5.33 ms`** | **`4.12 µs`** | All above + async `background_wait` fix (**-39.6% vs Base**) |

*(Also compiled with Clang PGO profile `merged.profdata` covering 6,068 functions / 87.7B executions; ThinLTO skipped due to a prebuilt SDK `thread_local` thunk conflict.)*

### 4.4 Profiling Tools Added
* Windows x64 port of [`thread_sampler.cpp`](../runtime/src/platform/thread_sampler.cpp) with `VirtualQuery` stack bounds + VEH guard around `RtlVirtualUnwind`.
* `vk-record` thread sampling in [`record_worker.cpp`](../runtime/src/gfx/vulkan/record_worker.cpp).
* `--folded`, `--speedscope`, and call-stack reports in [`tools/bench/thread_profile.py`](../tools/bench/thread_profile.py).
* Double-click launcher [`profile_cpu.bat`](../profile_cpu.bat) / [`tools/bench/profile_cpu.ps1`](../tools/bench/profile_cpu.ps1).
* Automatic >35 ms hitch logger [`pmcs_stutter_log.h`](../runtime/src/gfx/vulkan/pmcs_stutter_log.h).

---

## 5. Single-Screen Controller, Prompts, Dialogue & Hybrid Mouse

Implemented across [`pmcs_controls.h`](../runtime/src/pmcs_controls.h), [`pmcs_controls.cpp`](../runtime/src/pmcs_controls.cpp), [`overlay.cpp`](../runtime/src/overlay/overlay.cpp), [`input_sdl.cpp`](../runtime/src/platform/input_sdl.cpp), [`backend.cpp`](../runtime/src/gfx/vulkan/backend.cpp), [`pmcs_events.cpp`](../runtime/src/pmcs_events.cpp), and [`build_pmcs.py`](../tools/build_pmcs.py):

* **Hybrid Mouse Touchscreen:** Unblocked mouse events while overlay is closed and stopped blocking `s.touch` / `tx` / `ty` when `controller_only()` is active, while keeping accidental mouse camera/bindings suppressed. Auto-hides cursor after 2 s idle.
* **Battle Controls:** Reads raw `VPAD` buttons before `menu_key()` stripping. Disables Left Stick Up/Down confirmation during card selection. Maps **`R` / `Plus`** to advance *Card Ready* / *Color Ready* / *Flick*, and **`A`** to launch on *Flick* (preserving `L`/`R` for Battle Spin when `selectedCount == 0`).
* **Adaptive Button Prompts (`Battle & Pause`):** Uses existing controller glyph detection (Nintendo, Xbox, PlayStation, GameCube, Keyboard). Dynamic `A` badge tracks focused card coordinates (`focusCardX/Y`). Intro `B` flash fixed by requiring `mgr + 0x08DB` (`modalOpen`) alongside `rawOpp`. First-battle intro uses a `0.10 s` fade-in (no delay on subsequent phases/turns). Toggle: `F1 → Controls → Show button prompts (Battle & Pause)`.
* **Enemy Battle Dialogue:** Decodes enemy speech window text via `pmcs_battle_talk_tick()` and draws it beside the *Opponents* preview box in single-screen Off-TV mode. Removed premature `st == 14` dismissal so bubbles stay readable for their full in-game duration. Toggle: `F1 → Controls → Show enemy battle dialogue`.
* **Cursor-Free Pause / Status Menu:** Removed virtual circular cursor (`cursor()`, `navigate`, `pmcs_menu_scroll`). Added native hooks for **Status** (`f_02422EBC`), **Cards** (`f_0241F18C` + `paperyze_layout` condition `r0 == 0 || r0 == 3` for native deck scroll + 3-call trash sequence), **Items** (`f_0241BAA8` + `find_items_subtab_layout()` invoking `f_0241C294` for synchronized `Y` Key Items/Mail switching + orange focus frame), and **Help** (`pmcs_manual_tick`). `L`/`ZL` and `R`/`ZR` switch tabs across all pages.

---

## 6. Attribution & Status of Codex Handoff Items

Development combined **Google Antigravity** (7 conversations) and **ChatGPT Codex** (4 conversations) on top of **Kaito-Shirakumo / Project-Lumen-Etherion `v1.0.0`** and **ZeldaWWHDRecomp**.

| Item from Dec 25 Codex Handoff | Status as of `v0.1.0-beta` (Dec 26) |
|---|---|
| **Full Save States 2.0 → 2.3.1** (Codex) | ✅ Integrated & verified (USA `CNFE01`) |
| **Sprint 2.6 Stairs & Sprint 2.7 Dock** (Codex) | ✅ Integrated & verified (`3,274` checks + dock tests) |
| **Combat `TickBudget` & `RepeatSamples`** (Codex + AGY) | ✅ Integrated & verified (`1.367 s` hammer, 1-frame `A` tap) |
| **Shy Guy slow running at 90–120 FPS** | ✅ Fixed Dec 26 (`pmcs_frac_loop60` `waitframe(1.0f)` recovery + `RunAway` timers; confirmed by user in `TN_YellowArea`) |
| **Total CPU ~300% at both 30 & 120 FPS** | ✅ Fixed Dec 25 (`OSYieldThread` idle backoff: `-87%` @ 30 FPS, `-58%` @ 120 FPS) |
| **Hammer max-paint level-up animation** | ✅ Fixed Dec 25 (`PMeterLayout` 4 hooks; confirmed identical to 30 FPS by user) |
| **Fast battle card menu QoL toggle** | ✅ Added Dec 25 (ON by default, panels/trays only; scrolling/placement kept 1.0×) |
| **Single-screen Battle & Pause Menu overhaul** | ✅ Implemented Dec 26 (AGY; included in `v0.1.0-beta`) |
| **Partial unpainted Goomba surface case** | ⚠️ Still open for broader investigation (Save States `2.3.2+` roadmap) |
| **Enemy loot timing on additional enemies** | ⚠️ Needs broader playtesting beyond early game |
| **Mid/late-game bosses, Things, Cutouts** | ⚠️ Needs community beta testing |

---

## Modified & Added Source Files (60 vs `db644e0`)

* **Root & Bench:** `profile_cpu.bat`, `tools/bench/profile_cpu.ps1`, `tools/bench/thread_profile.py`
* **Build & Recompiler:** `tools/build_pmcs.py`, `tools/installer/pmcs_setup.py`, `tools/recomp/builds.py`, `tools/recomp/recomp.py`
* **PMCS Runtime:** `runtime/src/pmcs_addrs.h`, `pmcs_controls.h`, `pmcs_controls.cpp`, `pmcs_events.cpp`, `pmcs_manual.cpp`, `pmcs_pacing.h`, `pmcs_savestate.cpp`, `pmcs_shop.cpp`, `pmcs_stage.h`, `pmcs_state.h`, `pmcs_state_file.h`, `pmcs_state_paint.h`, `pmcs_things.cpp`, `pmcs_ticks.h`, `pmcs_unpack.cpp`
* **Core / HLE / Platform / UI:** `runtime/src/main.cpp`, `threads.cpp`, `write_watch.cpp`, `randomizer_identity.h`, `state_metadata_validation.h`, `hle/ax.cpp`, `hle/color_splash.cpp`, `hle/coreinit_mem.cpp`, `hle/fs.cpp`, `hle/pmcs_movie.cpp`, `overlay/overlay.cpp`, `platform/input_sdl.cpp`, `platform/thread_sampler.h`, `platform/thread_sampler.cpp`
* **GX2 & Vulkan:** `runtime/src/gx2/draw_runs.h`, `gx2_core.cpp`, `register_blocks.h`, `register_class.h`, `gfx/vulkan/backend.h`, `backend.cpp`, `buffer_cache_core.h`, `draw.cpp`, `exact_state_memo.h`, `overlay_sdl.cpp`, `pipeline_demand.cpp`, `pipeline_worker.cpp`, `pmcs_state_trace.h`, `pmcs_stutter_log.h`, `record_worker.cpp`, `shader_compiler.cpp`, `shaders.cpp`, `surfaces.cpp`, `uniform_snapshot.h`, `warm_handover.h`
* **Tests:** `runtime/tools/pmcs_state_file_test.cpp`, `pmcs_state_restart_test.py`, `pmcs_state_smoke.cpp`, `pmcs_ticks_test.cpp`
