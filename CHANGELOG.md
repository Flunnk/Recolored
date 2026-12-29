# Changelog

All notable changes to **Recolored** (*Paper Mario: Color Splash Recompiled*) are documented in this file.
For the upstream Wind Waker HD recompiler history, see [docs/UPSTREAM_WWHD_CHANGELOG.md](docs/UPSTREAM_WWHD_CHANGELOG.md).

## [v0.2.2-beta] - 2026-12-29

- **Official Recolored landing page:** The bilingual website is now live at [flunnk.github.io/Recolored](https://flunnk.github.io/Recolored/) with screenshots, feature overview, RecompLauncher and direct downloads, and setup/FAQ guides.
- **Animated title screen during shader compilation & optional title skip (USA):** Instead of waiting on a black screen while Vulkan compiles shaders, the animated title screen now appears right away with a progress bar and percentage in the bottom-left corner while keeping start inputs and save-state loading locked until compilation finishes (holding `A` during startup won't accidentally confirm). On USA copies, once shaders finish, press `A` to skip straight to the *Press A* prompt and press `A` again to play (on by default; toggleable under **F1 → QoL → Skip title animation with A**).
- **Far less shader stutter & bundled shader precompilation:** Unseen shaders previously compiled synchronously and caused long frame freezes on new installs; **Shader compile** now defaults to **Fast (Recommended)** (also exposed in RecompLauncher) to compile unseen shaders asynchronously, and setup now precompiles shaders ahead of time from a bundled code-free template covering Port Prisma and the first three levels. The game also avoids double-counting shaders in revisited areas and adds **F1 → Graphics → Shader cache → Export shader template** so players can share captures from later levels for future updates.
- **Native PlayStation, Xbox, Nintendo, GameCube & Keyboard button prompts:** Native Wii U icons are now replaced dynamically across dialogue boxes, battle Action Commands, floating action bubbles, Next/Skip prompts, the title screen, and the manual (with both **HD Interface** on and off). It auto-detects your controller or lets you pick a style manually under **F1 → Controls → Button prompts**, updates Nintendo button ring styling, and fixes a stray divider line overlapping *Controller input in the background*.
- **Save file import/export & direct folder shortcuts:** Under **F1 → Saves**, you can now open your saves or save-states folder directly and export or import saves via `.zip` or folder (including Cemu save folders), with automatic backups before overwriting an existing save and a quick *Restart now* button after importing.
- **First-run Initial Settings & Portable / AppData storage choice:** Setup now shows an **Initial settings** screen after building (also available anytime via `Shift`) to choose display, resolution, aspect ratio, HD Interface, target FPS, shader compile mode, and controller icons before first launch. Standalone installs can also choose **Portable** or **User folder (AppData)** during setup and switch or move game files, saves, and settings between them anytime.
- **Port Prisma arrival spin at high FPS (Mario rolled into a ball):** Fixed Mario continuing to spin in place after landing on the Port Prisma dock above 60 FPS. Single-frame millisecond script waits previously returned only the final fractional frame instead of total elapsed time, making rotation lag behind movement (for example, half speed at 120 FPS); they now accumulate and report real elapsed time—and avoid an extra rounding frame at 240 FPS—keeping the spin synced from 30 to 240 FPS without changing 30 FPS behavior, also benefiting 67 other game scripts that used the same pattern.
- **Pulling animations at high FPS (Toad in pipe, stickers, and tape):** Fixed pulling timers and camera transitions advancing once per render frame instead of following real time, which caused pulls to end in milliseconds above 30 FPS and made the stuck Toad complain almost immediately.
- **Cutout (*Recorte*) & Thing card fixes and button prompts:** Turned **Cutout line assist (Right Stick)** on by default so starting a cutout doesn't veer off in the wrong direction; fixed Thing card painting during Cutout accelerating much faster than in battle at high FPS (~16× at 120 FPS); added `A` / `B` / `X` button prompts (including **Details** with its native bar animation and consistent bottom-right `B` placement); and removed a stray thin black floating line left by the hidden Cancel button above 480p.
- **Battle Spin (*Tómbola de Cartas*) timing & button prompts:** Fixed sped-up card reveals, phase pauses, coin-roll counters, and panel animations above 30 FPS (keeping the roulette wheel at normal speed), added the `R` button prompt on the Battle Spin button and on **Front** / **Slow** during the spin, and fixed the `R` badge lingering after Battle Spin had already been used.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.2.2-beta.md)

## [v0.2.1-beta] - 2026-12-28

- **RecompLauncher Easy Setup & settings integration:** Added `recomplauncher.json` to the release ZIP so [RecompLauncher](https://recomplauncher.com) can verify your `.wua` archive or extracted folder, build the game in the background with live progress, show display, frame-rate, and Quality of Life settings directly in the launcher, back up saves and settings, and launch straight into the game without opening a separate setup window.
- **Clean launcher data isolation & exit tracking:** When started from RecompLauncher, game files, saves, settings, and logs stay inside RecompLauncher's managed data folder, and the launcher waits until the game closes so playtime and save backups work reliably. Regular standalone launches work the same as before.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.2.1-beta.md)

## [v0.2.0-beta] - 2026-12-28

Major feature, visuals, and high-FPS update, incorporating community improvements adapted from [`SomeComputerGuy/paintsplash`](https://github.com/SomeComputerGuy/paintsplash) and [`Kaito-Shirakumo/Project-Lumen-Etherion`](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (MPL-2.0) alongside Recolored's unlocked native FPS and PC controls work.

- **HD interface (`F1 → Graphics → HD interface`, on by default):** Sharpens text, counters, buttons, speech bubbles, and selected icons at any internal resolution by preparing 2× textures in the background (showing originals until ready). Processing text and shaded artwork separately keeps colors, gradients, and translucent panel highlights true to the original game.
- **True Ultrawide & Expand mode (`16:10`, `21:9`, and window-matched):** The game previously letterboxed everything to 16:9. Under **F1 → Graphics**, you can now keep `16:9 (Original)` or switch to **Expand** to widen the 3D view without stretching banners or cards, prevent side pop-in, gently fade out short room edges, and keep mouse clicks and controller prompts aligned across wide displays.
- **Sun glare and independent Shadow resolution:** Increasing internal resolution previously made the sun glare wash out the top of the screen (because the game counted more visible pixels) and scaled shadow maps automatically with the scene. Vulkan now reports sun visibility at original scale, and **F1 → Graphics → Shadow resolution** lets you pick `1×` (default), `1.5×`, `2×`, or `3×` independently of internal or dynamic resolution.
- **Direct `.wua` installer support:** Players with single-file Cemu `.wua` dumps previously had to extract them manually before setup. The installer now includes **Choose .wua archive...**, automatically verifying, extracting, and applying bundled v16 updates with no extra tools needed.
- **New `QoL` tab in `F1` (all optional, off by default except Fast battle menu):** Adds *Recover unused battle cards* (returns unthrown cards and refunds partial paint), *Smart card swap at 99 cards* (trade an older weaker card for coins, localized including Spanish), *Instant dialogue text* (preserves song/dance/ending sync), *Skip intro movie*, *Replicas count as real*, *Full card shop*, *Allow duplicate Things*, *Real Things in Battle Spin*, and optional cheats (*First strike wins*, *Disable Kamek ambushes*, *Free Battle Spin*, and *Hammer Scraps 2× / 5× / 10×*).
- **Pause (`+`) menu fix, `Restart Game`, Cutout polish, and Museum / Help gamepad support:** Fixed a bug where `+` stopped opening the Pause Menu after certain dialogues left an internal flag stuck; added **F1 → Restart Game** next to *Quit Game*; added an animated Right Stick / mouse indicator and optional *Cutout line assist* during Cutouts; and added full stick/D-Pad navigation for the Prisma Museum and the Pause Menu's Help (`?`) tab.
- **Major native high-FPS gameplay fixes (60–240+ FPS):** Fixed dozens of frame-rate-tied mechanics so they match 30 FPS timing without lowering your frame rate—including water wheels and the falling Shy Guy, Koopa shell charges, wind sway on characters and flowers, Shy Guys and hundreds of similar field scripts stalling above 60 FPS, `?`-block cards getting stuck on top of blocks, followers getting stuck on flat or downward ledges, wind/flower-pot pushes, poison movement, cutout entry/exit/cancel animations, falling enemies/items, Kiwano Temple drops, Draggadon movement, rumble/burn/blink timers, scene fades, card banners, and slow card flicks.
- **Accurate European version mapping:** Replaced the older 4-range region offset table with an exact multi-range address map and automated checks so European copies no longer risk mismatches in the paint meter, card painting, battle timers, or stair fixes.
- **Better VRAM efficiency and Dynamic Resolution target:** Vulkan now allocates GPU memory and upload buffers in smaller blocks to reduce VRAM waste, and Dynamic Resolution targets your chosen native FPS instead of always aiming for 30 FPS.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.2.0-beta.md)

## [v0.1.3-beta] - 2026-12-27

- **Card Shop controller support (Buy & Sell):** Selling cards relied on the Wii U touchscreen and buying missed shortcuts. You can now scroll with the stick/D-Pad, pick cards with `A`, sell with `R`/`+`, sort or open *My Cards* with `Y`, view *Details* with `X`, and cancel with `B`, with on-screen button icons (mouse still works too).
- **Pause Menu buttons from *My Cards* or mouse:** Controller buttons stopped responding when the Pause Menu wasn't opened with the pause key from the overworld. They now work whenever the Pause Menu is open.
- **Normal menu and dialogue speed at 60+ FPS:** Card repeat speed, dialogue option slides (*Buy / Sell / Never mind*), and shop panel animations updated once per frame, running 2×–4× too fast at 60–120 FPS. They now follow real time so every frame rate feels the same.
- **Vulkan visuals and GPU compatibility:** Fixed white haze above 1× resolution by scaling post-processing shaders to actual texture sizes, queued GPU queries in the right order for Ruddy Road, fixed title-screen shader and cube-map errors, and added **Vulkan compatibility** profiles (`Automatic` / `Performance` / `Safe`) in `F1 → Graphics → GPU (Vulkan)`.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.1.3-beta.md)

## [v0.1.2-beta] - 2026-12-26

- The Windows download is about a third smaller, down from 57.6 to 38.3 MiB. The same ZIP works with US and European copies of the game.
- Before setup, the extracted folder takes up 112 MiB instead of 177 MiB. We removed unused files and duplicate copies of files shared by both versions.
- If you already use v0.1.1-beta, updating is optional. You already have the same gameplay fixes.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.1.2-beta.md)

## [v0.1.1-beta] - 2026-12-26

- At higher frame rates, Mario walks at his usual speed on stairs, between areas and in scenes where he moves on his own.
- World map controls keep working when you stop at a level, even at 90 FPS or higher.
- Dropped cards, coins, hearts and paint stay on the ground as long as they do on Wii U.
- You can move the entire Recolored folder after setup. A successful installation now frees about 715 MiB by removing the tools it downloaded.

[Download and update instructions in English and Spanish](docs/RELEASE_NOTES_v0.1.1-beta.md)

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
