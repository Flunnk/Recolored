<p align="center">
  <img src="docs/assets/logo.png" alt="Recolored Logo" width="220" />
</p>

<h1 align="center">Recolored — Paper Mario: Color Splash Recompiled</h1>

<p align="center">
  <strong>English</strong> | <a href="README.es.md">Español</a> | <a href="https://flunnk.github.io/Recolored/">Website</a>
</p>

<p align="center">
  <a href="https://recomplauncher.com/game/recolored"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

> [!NOTE]
> **Project Status: Beta Release (`v0.2.2-beta`)** — Available as a portable Windows package and source code while broader playtesting continues (early areas, battles, and controls are working well, while bosses, Thing cards, late-game Cutouts, and minigames still need testing).

A native **Windows x64 + Vulkan** static recompilation port of ***Paper Mario: Color Splash*** (Wii U), focused on **USA (`CNFE01`)** support (while maintaining **EUR `CNFP01`** address mappings), **True Native High Framerate (30–240+ FPS)**, **Full Save States**, **single-screen controller + hybrid mouse usability**, and major **CPU/Vulkan performance & stutter optimizations**.

> [!IMPORTANT]
> **Credits & Attribution**
>
> * **Core Engine:** Built on [**ZeldaWWHDRecomp**](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp), which provides the PowerPC-to-C static recompiler, Cafe OS HLE services, GX2-to-Vulkan renderer, audio mixing, ImGui overlay, and launcher architecture.
> * **Upstream Port Base:** Forked from [**Kaito-Shirakumo / Project-Lumen-Etherion**](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion) (`v1.0.0`, commit `db644e0`, formerly named `Prototyp-Project-Lumen-Etherion`).
> * **Third-Party Libraries:** SDL3, Dear ImGui, LZ4, xxHash, Vulkan, glslang, and llvm-mingw. See [`third-party-licenses/`](third-party-licenses/) and [`LICENSE`](LICENSE) (MPL-2.0).
> * **AI-Assisted Development:** Developed and audited with assistance from **Google Antigravity** and **ChatGPT Codex**.

> [!CAUTION]
> **Game files required**
>
> This repository contains **no copyrighted Nintendo game files, ROMs, keys, shader caches, or compiled game executables** (previous upstream `sdk/pmcs/bin/pmcs-v*.exe` blobs have been excluded from this repository's clean history). You must supply your own legally dumped, extracted Loadiine copy of *Paper Mario: Color Splash* to build and run Recolored.

---

## Highlights — What's New Over `Project-Lumen-Etherion v1.0.0`

### 1. Native USA (`CNFE01`) & Maintained EUR (`CNFP01`) Support
* Full address mapping for **USA `CNFE01`** (`000500001F600A00`) alongside **EUR `CNFP01`** via [`runtime/src/pmcs_addrs.h`](runtime/src/pmcs_addrs.h) and constant `.text` delta helpers (`pmcs_delta` / `A()` / `H()` in [`tools/build_pmcs.py`](tools/build_pmcs.py)).
* Direct execution of `data-pmcs/bin/recolored.exe` works standalone by reading `install.json` automatically (no longer silently exits when launched outside the GUI wrapper).
* Isolated per-region build caches (`build/pmcs/obj/<region>`, `build/pmcs/guest/<region>`) with `-MMD` header dependencies and SHA-256 build flags tracking.

### 2. True Native High Framerate (30 / 60 / 90 / 120 / 180 / 240 / Auto / Unlocked)
* Adds **`Native FPS`** (`pmcsFrameMode=0`) driving the engine's real `TimeMgr` `frame_delta` clock with **zero alpha-blend ghosting** and lower input latency, while keeping **`30 Hz + Blend (legacy)`** (`pmcsFrameMode=1`) available.
* Fixes frame-rate-dependent game logic across major subsystems:
  * **Battle Action Commands & Timing:** Fractional 60 Hz tick budget (`TickBudget` / `ActionSamples`) stops `BtlActionCommandMgr::Update` from dropping button taps at 120 FPS (even a **1-frame `A` tap at 120 FPS** registers `"Great"`). `HammerWait`, `FlowerWait`, and `TimingWait` match 30 FPS duration (**1.367 s** at both 30 and 120 FPS).
  * **Battle Animations & UI:** Fixed Mario's approach clamp (`_MovePosition`), vertical gravity integration, card painting acceleration, battle card selection/tween speeds, separated auto-repeat clocks (`RepeatSamples`), enemy loot drop delays, and hammer max-paint level-up meter animations (`PMeterLayout`).
  * **Dialogues, Transitions & Field NPCs:** Paced dialogue text scrolling/waits, zone-transition/stair/scripted walk speed (`fld::player::UpdateMove`), World Map >60 FPS arrival cooldown (`wmap_arrival_timer`), dropped Battle Cards/coins/hearts/paint despawn lifetime and blink rate (`16.33 s` @ 30 Hz), `RunAway`/`Chase` direction timers, and recovered skipped `waitframe(1.0f)` ticks in `pmcs_frac_loop60()` so chasing enemies (e.g., Shy Guy in `TN_YellowArea`, Goombas) move at full speed at 90–120+ FPS.
  * **Party Followers (Sprints 2.6 & 2.7):** Fixed Peach and Toad getting stuck on the Port Prisma stairs (`pmcs_party_step_assist`) and Toad blocking Mario's first leftward step on the dock (`pmcs_party_contact`).
* **Optional QoL — `Fast battle card menu (QoL)`** (`F1 → Graphics`, enabled by default at all framerates including 30 FPS): speeds up battle menu panels and tray transitions by ~2.5× while keeping card scrolling, placement, and combat action commands at authentic 1.0× speed.

#### F1 menu and optional card rules (development build)

* **Restart Game** asks for confirmation before reopening the same profile. Save first to keep your progress. The in-game **+** shortcut checks for dialogue and scripted control locks before opening the menu.
* **F1 → QoL** has five independent switches, all off by default. **First strike wins** skips regular battles after a successful first strike and clears the previous card reward. **Replicas count as real** applies in battle and at cutouts. **Full card shop** shows the endgame selection at normal prices the next time you enter. **Allow duplicate Things** lets you collect additional copies. **Real Things in Battle Spin** gives unpainted originals outside the tutorial and respects the duplicate setting.
* Adapted from [Paint Splash v0.7.2](https://github.com/SomeComputerGuy/paintsplash/releases/tag/v0.7.2) and [Project Lumen Etherion v1.5.0](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/releases/tag/v1.5.0). Field timing changes for ? blocks, Kiwano Temple and Draggadon still need gameplay verification.

### 3. Full Save States 2.3.1 (Format `v2.2`, USA `CNFE01`)
* Replaces the non-functional WWHD save-state path with a dedicated PMCS implementation ([`runtime/src/pmcs_savestate.cpp`](runtime/src/pmcs_savestate.cpp)):
  * **5 full-state slots**, **cross-process persistence**, and **Title Screen loading (`F6` / `F2–F5`)** with automatic dynamic routing to the saved stage, entry `link`, and cleared flag.
  * **LZ4 compression**, **SHA-256 verification**, **Windows DPAPI** header protection, and atomic temp-file replacement with automatic **`slotN.bin.bak` backups**.
  * **Cross-build ABI compatibility** (`CNFE01-2.2-abi1`) using canonical allocation-site mapping instead of requiring identical executable hashes.
  * **GPU Paint-Mask Restoration:** Captures and restores 64×64 `R8` GPU paint masks so Mario, Peach, Toad, and painted actors keep their colors after loading (including at `resScale > 1.0`).

### 4. Single-Screen Controller & Hybrid Mouse Overhaul
* **Hybrid Mouse Touchscreen:** Left-clicking directly touches the GamePad screen even while a controller is connected (with accidental mouse camera/bindings blocked). The cursor appears on motion and **auto-hides after 2 seconds** of inactivity.
* **Enhanced Battle Controls:** Disables accidental Left Stick Up/Down confirmation during card selection. **`R`** (or **`Plus`**) advances *Card Ready*, *Color Ready*, and *Flick*, and **`A`** launches on the *Flick* screen (`L`/`R` stay preserved for Battle Spin when no card is selected).
* **Adaptive Button Prompts (Battle & Pause):** Renders controller-aware badges (auto-detected **Nintendo / Xbox / PlayStation / GameCube / Keyboard**) over native buttons, with a crisp `0.10 s` intro fade-in and a dynamic `A` badge on the focused card. Toggleable via `F1 → Controls → Show button prompts (Battle & Pause)`.
* **On-Screen Enemy Battle Dialogue:** Displays enemy battle speech bubbles next to the *Opponents* box in single-screen Off-TV mode, matching the game's real bubble open/close lifetime. Toggleable via `F1 → Controls → Show enemy battle dialogue`.
* **Cursor-Free Pause / Status Menu Redesign:** Removes the slow circular virtual cursor entirely. Switch tabs with **`L` / `ZL`** and **`R` / `ZR`**, scroll **Status** lists natively, navigate **Cards** with battle-style stick/D-Pad deck scrolling (`Y` Sort, `X` Details, `A` Trash), and browse **Items** as a 2-column grid with an orange highlight frame (`Y` Key Items / Mail toggle, `A` Inspect).

### 5. Major CPU, Vulkan & Stutter Optimizations

**F1 → Graphics → HD interface** improves fonts, counters, buttons, speech bubbles and selected icons. It defaults to on and can be toggled during play. The renderer prepares 2× textures in the background using the [Paint Splash](https://github.com/SomeComputerGuy/paintsplash/tree/v0.7.1-rc1) method and uses the original textures until they are ready. This setting is independent of internal resolution. Set `PMCS_HD_UI=0` to disable it for a session.

**F1 → Graphics → Shadow resolution** sets the shadow map resolution independently of internal and dynamic resolution. It defaults to **1× (1024×1024)**. You can also choose 1.5×, 2× or 3×. Changes apply during play and persist across sessions.

Recolored includes the white haze fix for internal resolutions above 1× from [Project Lumen Etherion v1.1.0](https://github.com/Kaito-Shirakumo/Project-Lumen-Etherion/releases/tag/v1.1.0). Post-processing shaders adjust dimensions and sampling offsets to each texture's actual scale. Recolored also converts Vulkan visibility counts to native-resolution samples so that sun glare stays consistent when you change the resolution.

Choose a profile in **F1 → Graphics → GPU (Vulkan) → Vulkan compatibility**, then restart the game.

* **Automatic** (default) disables vertex reuse only when Vulkan selects an NVIDIA GPU. It keeps asynchronous compilation and respects your recording thread setting.
* **Performance** keeps your normal settings on every GPU.
* **Safe** applies conservative defaults on any GPU. It disables implicit layers, the recording thread, asynchronous compilation and several optimizations. This can lower frame rates and affect external overlays.

If the driver crashes before you can open F1, set `pmcsVulkanCompatibility=safe` in `data-pmcs/user/settings.ini` with the game closed. You can also set `PMCS_VK_COMPATIBILITY` to `automatic`, `performance` or `safe` for one session. Explicit environment overrides for individual options take priority.

| Metric | Before | After | Impact |
|---|---:|---:|---:|
| **Total CPU @ 30 FPS** (`OSYieldThread` idle backoff) | `299.9%` core | **`38.1%` core** | **-87%** |
| **Total CPU @ 120 FPS** (`OSYieldThread` idle backoff) | `311.4%` core | **`129.6%` core** | **-58%** |
| **Pipeline wait freezes (`pWait`)** (async shader fix) | `4,379.2 ms` (11 hitches >100 ms) | **`59.7 ms` (0 >100 ms)** | **-98.6%** |
| **Render thread draw cost** (1,000–1,578 draws/frame) | `6.82 µs/draw` | **`4.12 µs/draw`** | **-39.6%** |
| **Zone-load texture creation (`imgMk`)** (64 MiB slab) | `75.8 ms` (59 tex: `22.7 ms`) | **`10.5 ms` (`0.4 ms`)** | **Up to 57× faster** |

* Key fixes include: adaptive backoff on 3 polling I/O threads (`OSYieldThread`), removing the WWHD-only `peek_z` sync blocker from `background_wait()`, fixing `llvm-mingw`'s `condition_variable::wait_for(1ms)` 0-ms spin starvation, deferring synchronous shader/pipeline cache checkpoints to the `F1` menu/shutdown, 64 MiB Vulkan slab suballocation, default-on `partial continuation`, front caches + open-addressed descriptor caches, zero-copy `decode_level_into()`, `ExpHeap` bucket hints, `HostWrite` on `DMAECopyMem` (0 SEH exceptions during video playback), `-O3 -march=x86-64-v3`, and Clang PGO support.
* Includes a **Windows x64 CPU sampling profiler** ([`profile_cpu.bat`](profile_cpu.bat) with Speedscope/folded-stack export) and automatic `stutter.log`.

> See [`docs/CHANGES_FROM_UPSTREAM.md`](docs/CHANGES_FROM_UPSTREAM.md) for the complete technical breakdown, benchmark tables, and attribution.

---

## Controls Reference

| Context | Input | Action |
|---|---|---|
| **Field / World Map** | `Plus (+)` / `Start` *(configurable)* | Open Pause Menu (instant, no banner) |
| **Field** | `Minus (-)` / `Select` | Return to World Map |
| **Cutout (`Y`)** | Right Stick + `A` (or Mouse) | Move scissors & confirm Thing cards |
| **Battle — Card Select** | Left Stick / D-Pad ←→ | Scroll cards |
| **Battle — Card Select** | `A` / `B` / `X` / `Y` | Select or paint / Cancel / Details / Sort |
| **Battle — Card Select** | `ZL` (hold) / `ZR` | Flee / View Opponents |
| **Battle — Ready / Paint / Flick** | `R` or `Plus (+)` *(also `A` on Flick)* | Advance (*Card Ready* → *Color Ready* → *Launch*) |
| **Pause Menu (All Tabs)** | `L` / `ZL` and `R` / `ZR` | Switch tabs left / right |
| **Pause Menu — Status** | Left Stick / D-Pad ↑↓ | Scroll level status list |
| **Pause Menu — Cards** | Left Stick / D-Pad ←→ · `Y` / `X` / `A` | Scroll deck · Sort / Details / Trash |
| **Pause Menu — Items** | Left Stick / D-Pad · `Y` / `A` | Move 2-column grid · Key Items/Mail / Inspect |
| **Thing Shop** | Left Stick / D-Pad · `A` · `ZL`/`ZR` · `B` | Navigate · Buy · Switch page · Back/Exit |
| **Mouse (Always Active)** | Left-click / drag | Direct GamePad touch (cursor auto-hides after 2 s) |
| **Overlay & Save States** | `F1` or `Esc` | Open / close Recolored Settings overlay |
| **Save States (`CNFE01`)** | `Shift + F1..F5` | Save to slots 1–5 (interactive field only) |
| **Save States (`CNFE01`)** | `F6` / `F2..F5` | Load slot 1 / slots 2–5 (from Title or same field) |

---

## Portable setup for Windows x64

1. Download [Recolored-v0.2.2-beta-windows-x86_64.zip](https://github.com/Flunnk/Recolored/releases/download/v0.2.2-beta/Recolored-v0.2.2-beta-windows-x86_64.zip) and [SHA256SUMS.txt](https://github.com/Flunnk/Recolored/releases/download/v0.2.2-beta/SHA256SUMS.txt). Compare the checksum with `Get-FileHash .\Recolored-v0.2.2-beta-windows-x86_64.zip` in PowerShell.
2. Extract the entire ZIP to a writable folder. Run **Paper Mario Color Splash Recompiled.exe** and select either your own extracted game folder (with `code/main.rpx`, `content/` and `meta/`) or a Cemu `.wua` archive.
3. Allow about 10 GiB of free space. Setup validates the USA (`CNFE01`) or EUR (`CNFP01`) dump, copies and verifies `code/`, `content/` and `meta/` under `data-pmcs/game/`, downloads LLVM-MinGW (182 MiB) and builds locally. This takes several minutes. A Vulkan-capable GPU and driver are required.
4. Select **Play**. Once the game starts successfully, you can remove the original extracted folder. Keep **`data-pmcs/game/`**. To move the installation, take the entire Recolored folder, including `data-pmcs/` with its saves and settings. Hold Shift while opening the launcher to repair the installation.

**Updating Recolored** — Close the game and extract the new ZIP into an empty folder. Copy your entire `data-pmcs/` folder into it to keep your game, saves and settings. Hold **Shift** while opening the new launcher and choose **Update to this release**. If your game is stored outside Recolored, keep that folder available during setup. Keep the old installation until you confirm your saves load. The installed folder contains your game files and is for personal use.

**Disk space.** After a successful build, setup removes the downloaded LLVM-MinGW compiler and temporary build files. Repair downloads the compiler again if needed. For an older installation, extract the updated ZIP over it and hold **Shift** while launching. Choose **Remove downloaded compiler** to free about 715 MiB without rebuilding. This button appears only for a recognized installer download.

To produce the ZIP and checksums from a developer checkout, install the build prerequisites below, CMake and Git. Run `python tools/package_release.py` from the project root. This builds both host variants without game data and writes the files to `build/release/`.

### RecompLauncher & command line
`recomplauncher.json` is shipped at the top of every release ZIP next to `Paper Mario Color Splash Recompiled.exe`. It uses opt-in flags that also work without the launcher:
* `--prepare --game=<path>` extracts, verifies, and builds your copy (`.wua` archive or extracted Loadiine folder) without a window, printing `progress <0-1> <text>` lines and exiting `0` when ready.
* `--game=<path>` starts the built game from that folder instead of the saved path.
* When `RECOMPLAUNCHER_DATA` is set, game files, saves, settings, and logs are stored in that folder instead of `data-pmcs/`. When `RECOMPLAUNCHER=1`, the launcher waits for the game process to exit.

---

## Building from Source (Windows x64)

### Prerequisites
* **Windows 10/11 x64** with a Vulkan-capable GPU and up-to-date drivers.
* **Your own legally dumped Loadiine folder** of *Paper Mario: Color Splash* (USA `CNFE01` or EUR `CNFP01`) containing:
  * `code/main.rpx`
  * `code/app.xml` (optional if `meta/meta.xml` is present)
  * `content/`
  * `meta/meta.xml`
* **Python 3** (3.11+ recommended).
* **Vulkan SDK** (sets `VULKAN_SDK`, or pass `VULKAN_INCLUDE`).
* **SDL3 headers** placed in `sdk/include/SDL3/` (or set `SDL3_INCLUDE` to a directory containing `SDL3/SDL.h`).
* **LLVM-MinGW toolchain** matching [`sdk/manifest.json`](sdk/manifest.json): extract **`llvm-mingw-20260922-ucrt-x86_64`** to:
  ```text
  data/toolchain/llvm-mingw-20260922-ucrt-x86_64/
  ```

### Build Commands
From the repository root in PowerShell:

```powershell
# Point to your extracted Loadiine game folder (first build only, then remove this environment variable)
$env:PMCS_GAME_DIR = "C:\path\to\PAPER MARIO Color Splash [CNFE01]"

# Full static recompilation, runtime build, launcher build, and local installation into data-pmcs/
python tools/build_pmcs.py
```

Useful build options:
```powershell
# Fast incremental rebuild after editing runtime C++ files
python tools/build_pmcs.py --runtime-only

# Build without debug symbols (-g) for a smaller executable
$env:PMCS_NO_DEBUG = "1"; python tools/build_pmcs.py --runtime-only

# Optional Profile-Guided Optimization (PGO) two-step flow
$env:PMCS_HOST_PGO = "generate"; python tools/build_pmcs.py
# (Play 2-3 minutes, then close cleanly so .profraw is written to profiles/pgo/raw/)
$env:PMCS_HOST_PGO = "use"; python tools/build_pmcs.py
```

### Launching
* Run **`Paper Mario Color Splash Recompiled.exe`** (GUI launcher & setup wizard), **or**
* Run **`data-pmcs\bin\recolored.exe`** directly (automatically reads `data-pmcs\install.json`).
* Press **`F1`** or **`Esc`** in-game to configure Framerate, `Fast battle card menu (QoL)`, resolution scale, audio, save states, button prompts, and enemy battle dialogue.

---

## Known Limitations (`v0.2.2-beta`)

* **Early-Game Test Coverage:** Thoroughly tested through the opening areas, Port Prisma, `TN_RedArea`, `TN_YellowArea`, `R1_Tutorial`, and early battles. Bosses, Thing cards, late-game Cutouts, and minigames still need broader playtesting across 60–240 FPS.
* **Full Save States (`CNFE01` USA only):**
  * Save/load is limited to interactive field exploration (intentionally blocked during battles, cutscenes, menus, and certain transitions).
  * Sensitive to the game language setting and the session's `AS_Build` stack pointer (if a slot fails validation after loading another slot mid-session, restart the game and load from the Title Screen).
  * A previously reported partial unpainted Goomba surface case (even at 30 FPS) is still under investigation for future Save States `2.3.2+` GPU surface persistence.
* **Shy Guy Random Stumble Rate:** Enemy speed is fully restored at 90–120+ FPS, but `waitframe(1.0f)` scripts tick at 60 Hz rather than 30 Hz, so `Randi()` stumble checks run at the same rate as 60 FPS (~2× as often as 30 FPS).
* **Upstream Sync:** `Project-Lumen-Etherion` releases `v1.0.1` / `v1.0.2` (RecompLauncher integration via PR #3) were published after the `v1.0.0` fork point and have not been merged yet.
* **Save State Shader/Language Manifest:** Save state format `v2.2` does not yet record the console language inside its header manifest (planned for `2.3.4`).

---

## Documentation Index

* [Español README (`README.es.md`)](README.es.md)
* [Changelog (`CHANGELOG.md`)](CHANGELOG.md)
* [Detailed Changes From Upstream — English (`docs/CHANGES_FROM_UPSTREAM.md`)](docs/CHANGES_FROM_UPSTREAM.md)
* [Cambios Detallados Respecto al Original — Español (`docs/es/CHANGES_FROM_UPSTREAM.es.md`)](docs/es/CHANGES_FROM_UPSTREAM.es.md)
* [Technical Architecture — English (`docs/TECHNICAL_ARCHITECTURE.md`)](docs/TECHNICAL_ARCHITECTURE.md)
* [Arquitectura Técnica — Español (`docs/es/TECHNICAL_ARCHITECTURE.es.md`)](docs/es/TECHNICAL_ARCHITECTURE.es.md)
* [Release Notes `v0.2.2-beta` (`docs/RELEASE_NOTES_v0.2.2-beta.md`)](docs/RELEASE_NOTES_v0.2.2-beta.md)
* [Release Notes `v0.2.1-beta` (`docs/RELEASE_NOTES_v0.2.1-beta.md`)](docs/RELEASE_NOTES_v0.2.1-beta.md)
* [Release Notes `v0.2.0-beta` (`docs/RELEASE_NOTES_v0.2.0-beta.md`)](docs/RELEASE_NOTES_v0.2.0-beta.md)
* [Release Notes `v0.1.3-beta` (`docs/RELEASE_NOTES_v0.1.3-beta.md`)](docs/RELEASE_NOTES_v0.1.3-beta.md)
* [Release Notes `v0.1.2-beta` (`docs/RELEASE_NOTES_v0.1.2-beta.md`)](docs/RELEASE_NOTES_v0.1.2-beta.md)
* [Release Notes `v0.1.1-beta` (`docs/RELEASE_NOTES_v0.1.1-beta.md`)](docs/RELEASE_NOTES_v0.1.1-beta.md)
* [Release Notes `v0.1.0-beta` (`docs/RELEASE_NOTES_v0.1.0-beta.md`)](docs/RELEASE_NOTES_v0.1.0-beta.md)
* [Upstream ZeldaWWHDRecomp Changelog (`docs/UPSTREAM_WWHD_CHANGELOG.md`)](docs/UPSTREAM_WWHD_CHANGELOG.md)

---

## License

Licensed under the **Mozilla Public License Version 2.0 (MPL-2.0)** — see [`LICENSE`](LICENSE) and [`third-party-licenses/`](third-party-licenses/).
*Paper Mario: Color Splash* is a trademark of Nintendo. This project is an independent, non-commercial preservation/compatibility effort and is not affiliated with Nintendo.
