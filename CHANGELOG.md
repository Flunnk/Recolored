# Changelog

All notable changes to **Recolored** (*Paper Mario: Color Splash Recompiled*) are documented in this file.
For the upstream Wind Waker HD recompiler history, see [docs/UPSTREAM_WWHD_CHANGELOG.md](docs/UPSTREAM_WWHD_CHANGELOG.md).

## [v0.1.1-beta] - 2026-12-26

High-FPS timing fixes and portable Windows installer improvements.

### Fixed
- **Zone-Entry, Stair & Scripted Walk Speed (`fld::player::UpdateMove`, patch `# 18`):** Added `pmcs::FractionalMoveTimer` (`runtime/src/pmcs_ticks.h`), transient `GuestClocks::updateMoves` and `pmcs_update_move_init` / `pmcs_update_move_scale` / `pmcs_update_move_finish` (`runtime/src/pmcs_events.cpp`), and 3-site hooks on USA `f_0257EA7C` / EUR `f_0257EB58` (`tools/build_pmcs.py`). Fixes Mario walking out of zone transitions (`as_map_link.bin.lz` / `mapLinkEnterMario`), stair entries/exits, `FallMove`, and 15 map scripts at 2×–8× speed at 60–240+ FPS, preserving exact total distance (`frames * speed`) and authentic 30 FPS duration without altering the `v2.2` save-state format or expiring while paused in `F1`.
- **World Map >60 FPS Node-Arrival Control Lock (`wmap_arrival_timer`, patch `# 19`):** Patched the 5-frame (`60 Hz`) arrival cooldown in `f_02672B48` (USA) / `f_02672C24` (EUR) (`tools/build_pmcs.py`) to accumulate fractionally via `pmcs_frac_add_i`. Fixes `int16_t` truncation of `delta60 < 1.0` freezing the timer at `0` and locking level-entry and movement controls whenever Mario stopped on a World Map node at 90+ FPS.
- **Overworld Dropped-Item Despawn & Blink Rate Above 30 FPS (`item_despawn_lifetime_30hz` & `item_despawn_blink_30hz`, patch `# 20`):** Patched the unscaled `+1/frame` despawn lifetime (`340` solid + `150` blink = `490` frames @ 30 Hz = `16.33 s`) and `2`-frame blink phase counters in `f_022C1EFC` (USA) / `f_022C1F88` (EUR) (`tools/build_pmcs.py`) via `pmcs_countup_30hz` with distinct per-counter keys (`c->r[31] ^ 0x2C1F4Cu` and `c->r[31] ^ 0x2C1FF4u`). Keeps dropped Battle Cards, coins, hearts, and paint pickups on the ground for the full authentic `16.33 s` (`11.33 s` solid + `5.00 s` blinking at `15 Hz`) at 60–240+ FPS.

### Added
- **High-FPS Timer Unit Tests:** Expanded `runtime/tools/pmcs_ticks_test.cpp` with regression tests for `FractionalMoveTimer` and `CountUp30Hz` dropped-item lifetime/blink cadence across `30, 40, 60, 90, 120, 180, 240` FPS (including recycled slot resets and irregular deltas).
- **Portable Windows Installer Package:** Self-contained local Loadiine build packaging (`tools/package_release.py`, `fc7989c`), relocatable `data-pmcs/game/` copy and verification (`83216c0`), and automatic removal of downloaded LLVM-MinGW (~715 MiB freed) after a successful build (`138149e`).

## [v0.1.0-beta] - 2026-12-26

First public beta release of **Recolored**, forked from [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.0.0`, commit `db644e0`, formerly `Prototyp-Project-Lumen-Etherion`) and built on [`ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp).

### Added
- **USA (`CNFE01`, `000500001F600A00`) Region Support:** Verified constant `.text` delta mapping (`0 / -20 / -140 / -220`) via `runtime/src/pmcs_addrs.h` and `pmcs_delta` / `A()` / `H()` helpers in `tools/build_pmcs.py`, preserving EUR (`CNFP01`) compatibility.
- **True Native High Framerate Mode (`pmcsFrameMode=0`):** Added selectable `30 / 60 / 90 / 120 / 180 / 240 / Auto (Monitor) / Unlocked` native gameplay updates driven by `TimeMgr`'s `frame_delta` clock, alongside legacy `30 Hz + Blend` mode (`pmcsFrameMode=1`), live title-bar telemetry, and extended `F1` overlay metrics (`Logic FPS`, `Sim %`, `Flips pending`, pipeline pool counters).
- **Optional QoL Toggle — `Fast battle card menu (QoL)`:** Available under `F1 → Graphics` (enabled by default at all framerates including 30 FPS); speeds up battle menu panels and tray transitions (~2.5×) while keeping card scrolling, placement, and combat action commands at 1.0× speed.
- **Full Save States 2.3.1 (format `v2.2`, USA `CNFE01`):** Dedicated `runtime/src/pmcs_savestate.cpp` implementation with 5 slots, cross-process persistence, Title Screen loading (`F6` / `F2–F5`) with dynamic stage/link/cleared routing, LZ4 compression, SHA-256 integrity checks, Windows DPAPI header protection, atomic writes with `slotN.bin.bak` backups, canonical cross-build ABI compatibility (`CNFE01-2.2-abi1`), and GPU `R8` 64×64 paint-mask capture/restoration.
- **Single-Screen Battle & Pause Controls Overhaul:**
  - **Hybrid Mouse Touchscreen** active simultaneously with connected controllers; left-click touches the GamePad view while blocking accidental mouse camera/bindings; cursor auto-hides after 2 s idle.
  - **Enhanced Battle Controls:** Disables accidental Left Stick Up/Down confirmation during card selection; `R` / `Plus` advance *Card Ready*, *Color Ready*, and *Flick*, and `A` launches on *Flick*.
  - **Adaptive Button Prompts (Battle & Pause):** Auto-styled badges for Nintendo / Xbox / PlayStation / GameCube / Keyboard with `0.10 s` intro fade-in and dynamic `A` badge on the focused card (`F1 → Controls → Show button prompts (Battle & Pause)`).
  - **On-Screen Enemy Battle Dialogue:** Renders enemy speech bubbles next to the *Opponents* preview box during single-screen Off-TV play, respecting the game's open/close lifecycle (`F1 → Controls → Show enemy battle dialogue`).
  - **Cursor-Free Pause / Status Menu:** Removed virtual circular cursor; `L`/`ZL` and `R`/`ZR` switch tabs, native stick/D-Pad scroll on Status, battle-style deck scrolling + `Y` Sort / `X` Details / `A` Trash on Cards, and 2-column grid navigation + `Y` Key Items/Mail switch + `A` Inspect on Items.
- **Windows x64 Profiling & Diagnostics Tooling:** Ported `thread_sampler.cpp` to x64 (with `VirtualQuery` stack bounds + VEH guard), added `vk-record` sampling, `--folded` / `--speedscope` export in `tools/bench/thread_profile.py`, one-click `profile_cpu.bat`, automatic `captures/stutter.log` (`rcpu`/`ecpu`), and optional Clang PGO (`PMCS_HOST_PGO=generate|use`).
- **Automated Verification Suites:** Added `runtime/tools/pmcs_state_file_test.cpp`, `runtime/tools/pmcs_state_restart_test.py`, `runtime/tools/pmcs_state_smoke.cpp`, and `runtime/tools/pmcs_ticks_test.cpp`.
- **Clean Source-Only Repository Hygiene:** Excluded ~1.57 GB of legacy upstream `sdk/pmcs/bin/pmcs-v*.exe` binaries, local toolchains, shader caches, profiles, and compiled game executables; added full bilingual documentation (`README.md`, `README.es.md`, `docs/`).
- **Custom Recolored Branding & Icons:** Added custom logo (`docs/assets/logo.png`), multi-resolution Windows icon (`cmake/windows/recolored.ico`) embedded into both the launcher and `recolored.exe` and applied to window title bars and taskbar (`pmcs_apply_window_icon`), and updated window titles to `Paper Mario: Recolored`.

### Changed
- **Direct Launch Support:** `recolored.exe` now reads `data-pmcs/install.json` automatically when invoked directly without `--game`.
- **Incremental Build System:** Idempotent codegen patching (`replace_exact_gen()`), region-isolated caches (`build/pmcs/obj/<region>`, `build/pmcs/guest/<region>`), `-MMD` dependencies, SHA-256 flags tracking, guest `-O3 -DPPC_NO_TRACE=1` (`27,326 / 27,595` functions with `CRLIVE`/`LEAF`/`NONLEAF`), host `-O3 -march=x86-64-v3`, and Clang PGO support.
- **Deferred Cache Checkpoints:** Pipeline and shader cache checkpoints now run when the `F1` menu is open (or every 30 min / shutdown) instead of stalling active gameplay for ~98 ms.
- **Party Debug Logging:** Gated `captures/party_debug.log` behind `PMCS_PARTY_DEBUG=1`.

### Performance
- **Idle CPU Backoff (`OSYieldThread`):** Total CPU dropped from `299.9% → 38.1%` (**-87%**) at 30 FPS and `311.4% → 129.6%` (**-58%**) at 120 FPS by backing off 3 polling I/O threads (`loadDoneManager`, `taskManager`, `cmdManager`).
- **Async Pipeline Compilation:** Removed WWHD-only `peek_z` depth guard from `background_wait()`, added non-blocking `aoPrivateReplay` handling, and fixed `llvm-mingw`'s `condition_variable::wait_for(1ms)` 0-ms spin starvation — `pWait` stall time fell from `4,379.2 ms → 59.7 ms` (**-98.6%**) with >100 ms hitches eliminated (**11 → 0**).
- **64 MiB Vulkan Device-Local Slab Suballocator:** Zone-load texture creation dropped from `75.8 ms → 10.5 ms` (59 textures: `22.7 ms → 0.4 ms`, **57× faster**).
- **Renderer CPU Cost:** Default-on `partial continuation`, per-stage shader/fetch front caches, open-addressed descriptor caches, `decode_level_into()` zero-copy staging, `ExpHeap` bucket hints (`1.78% → 0.13%`), inline `memcmp` fast paths, and `wwatch::HostWrite` around `DMAECopyMem` (`KiUserExceptionDispatcher` `0.77% → 0.00%`) reduced heavy-scene draw cost from **`6.82 → 4.12 µs/draw`** (**-39.6%**).
- **Background Map Warming:** Lowered `pmcs_warm_maps` priority with Windows Background Processing Mode and enlarged staging ring (`16 → 32 MiB`) and pipeline pool (`8,192`).

### Fixed
- **Vulkan SDK 1.4 Compatibility:** Fixed `VK_KHR_portability_subset` handling in `backend.cpp`.
- **Portable Pipeline Recipe Loading:** RX 6400 and other GPUs now load matching `WWVKPR02` pipeline recipe catalogs instead of starting with `0` prepared pipelines.
- **GX2 Flip Accounting:** `update_flips()` retires flips on Vulkan completion, eliminating unbounded `g_pending_flips` growth and unlocking accurate title-bar FPS.
- **Native High-FPS Logic & Physics:**
  - Fractional `TickBudget`, `IntegerTimer`, `ActionSamples`, and separated `RepeatSamples` clocks (`pmcs_ticks.h`).
  - `BtlActionCommandMgr::Update` input retention (1-frame `A` tap at 120 FPS confirmed `"Great"`).
  - `HammerWait`, `FlowerWait`, and `TimingWait` duration parity (**1.367 s** at 30 & 120 FPS).
  - `_MovePosition` approach clamp, vertical gravity (`pmcs_grav_step`), card painting/tweens, dialogue pacing, enemy loot timing, and `PMeterLayout` hammer max-paint level-up meter animations.
  - `RunAway`/`Chase` direction timers, `f_02510B9C` frame-0 guard, and `pmcs_frac_loop60()` recovery for `waitframe(1.0f)` loops (restoring Shy Guy / Goomba pursuit speed at 90–120+ FPS).
  - **Sprint 2.6 (`pmcs_party_step_assist`):** Peach & Toad climb Port Prisma stairs at 60–120 FPS (3,274/3,274 checks passing).
  - **Sprint 2.7 (`pmcs_party_contact`):** Toad no longer blocks Mario's first leftward step on the dock (resume follow frame `63 → 6` at 60 FPS).
- **Pause Menu Cards Scroll & Items Sub-Tab Sync:** Fixed `paperyze_layout` condition (`c->r[0] == 0 || c->r[0] == 3`) for native card scrolling and added `find_items_subtab_layout()` invoking `f_0241C294` so `Y` toggles Key Items / Mail with matching visuals, sound, and mouse hitboxes.
- **Battle Intro Badge & Dialogue Timing:** Required `modalOpen` (`mgr + 0x08DB`) alongside `rawOpp` so `B` doesn't flash during battle intro, and removed `st == 14` premature close from `pmcs_battle_talk_tick()`.
- **Crash Fix in `thread_sampler.cpp`:** Added `VirtualQuery` committed stack bounds and a scoped VEH handler around `RtlVirtualUnwind`.
- **Save Reliability:** `SAVEFlushQuota` drains pending writes and surfaces errors cleanly.

### Known Issues
- Early-game areas thoroughly tested; bosses, Things, late-game Cutouts, and minigames still require broader playtesting at 60–240 FPS.
- Full Save States are USA (`CNFE01`) only, restricted to interactive field exploration, sensitive to game language and session `AS_Build` stack layout, and do not yet store language in the `v2.2` header manifest.
- A reported partial unpainted Goomba GPU surface case (even at 30 FPS) remains under investigation for Save States `2.3.2+`.
- Upstream `Project-Lumen-Etherion` `v1.0.1`/`v1.0.2` (RecompLauncher integration) have not been merged yet.
- `waitframe(1.0f)` random stumble checks (e.g., Shy Guy) tick at 60 Hz rather than 30 Hz when running at 60–120+ FPS.

---

### Base Upstream
- [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) `v1.0.0` (`db644e0`, 2026-12-22)
- [`ZeldaWWHDRecomp/ZeldaWWHDRecomp`](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp) (SDK `v0.6.2`)
