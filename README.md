# Mario Kart Wii — PortMaster (`gekko-recomp` + `Starlet`)

> **Status: Beta (`v0.1.0-beta.25`).** Verified on **MiniLoong Pocket 1** (RK3566, Mali-G52, 1 GB RAM, **dArkOS**): boots, translates `main.dol` + `StaticR.rel` directly on the handheld, creates saves and licenses, runs a **verifiable Grand Prix race** (`32–36 fps` steady on `RMCE01` with sharper bloom-free visuals, `28–30 fps` `RMCP01`, `26–28 fps` `RMCJ01`, `28–30 fps` `RMCK01` — and **Mii faces verified across all 4 regions** with diagnostics removed in `v0.1.0-beta.24`!), kart thumbnails loaded, **Exit to Launcher**, **minimap transparency fix**, **`Import Mii`**, **4-region switching/booting**, and **Check Updates** verified end-to-end. `v0.1.0-beta.25` extends ARM64 NEON fast math, no-op cache loops, and race-only bloom skip to **all 4 rev 0 regions** (`RMCE01`/`RMCP01`/`RMCJ01`/`RMCK01`), adds a zero-dependency native baseline 4:2:0 JPEG `THPVideoDecode` decoder for slow menu previews, upgrades **Pre-Cache Region** to verify/translate the selected region's `.gcbe` code cache + listed shaders, clarifies **Shader Mode** labels, and adds opt-in `MKW_PROFILE` multi-thread profiling. *(Host/CI-built; hardware verification of `v0.1.0-beta.25` pending.)*

A native Linux AArch64 PortMaster package for **Mario Kart Wii (`RMCE01` USA, `RMCP01` PAL, `RMCJ01` NTSC-J, `RMCK01` NTSC-K)** built on **`gekko-recomp`** + **`Starlet`**, with offline IOS services and layout metadata cross-referenced with **`WiiCompiled`**.

> **Legal notice:** This repository and its releases contain **no Nintendo code, game assets, keys, BIOS dumps, or disc images**. You must supply your own legally dumped copy of Mario Kart Wii (`RMCE01`, `RMCP01`, `RMCJ01`, or `RMCK01`), converted to `.rvz` (Zstandard) in Dolphin.

---

## Features

- **Native AArch64 static/ahead-of-time recompilation** — translates your disc's `main.dol` (9,302 functions in ~9 s, ~74 MiB peak RSS on RK3566) and `StaticR.rel` (17,007 functions in ~12 s) directly on first launch and caches them in `ports/mkw/cache/`. No emulator or JIT at runtime.
- **4-region disc manager (`USA RMCE01`, `PAL RMCP01`, `NTSC-J RMCJ01`, `NTSC-K RMCK01`)** — keep all 4 user-supplied `.rvz`/`.wia` discs in `baserom/` (in `baserom/ntsc-u/`, `baserom/pal/`, `baserom/ntsc-j/`, `baserom/ntsc-k/` or flat with any filename). Scans real disc headers, shows cache status (`CACHED` vs `NOT DUMPED`), lets you dump any/all found discs to `cache/<ID>.gcbe` before launching, persists the active release in `launcher.cfg` (`region = ...`), configures `setting.txt` (`AREA`, `MODEL`, `CODE`, `VIDEO`, `GAME`) and fresh `SYSCONF` language (`IPL.LNG`: `0`=JPN, `1`=USA/PAL, `9`=KOR), and keeps saves isolated per region (zero migration for existing `saves/nand/`!) while sharing `saves/miis/`. *(All 4 regions verified booting and switching on MiniLoong Pocket 1 in `v0.1.0-beta.22`.)*
- **Lightweight OpenGL ES 3.1 renderer (`Starlet`)** — tailored for Mali-G52 and 1 GB RAM handhelds (`960×720` native on MiniLoong Pocket 1, `AX (Wii)` ALSA audio at 32 kHz).
- **Offline Wii IOS services** — `/dev/sha` (RFC 3174 SHA-1), `/dev/net/kd/time`, `/dev/net/kd/request`, `/dev/net/ncd/manage` (reports offline cleanly), Wii NAND skeleton directory creation, automatic `RFL_Res.dat` seeding from your disc's `/contents/RFLRes01.arc`, and Dolphin's default `shared2/wc24` bootstrap tree.
- **Built-in fullscreen Handheld Launcher** (opens before booting the game):
  - **Play Mario Kart Wii** (displays detected `USA / RMCE01`, `PAL / RMCP01`, `JPN / RMCJ01`, or `KOR / RMCK01`; press `Left`/`Right` to quick-cycle installed releases)
  - **Regions / Discs** — view all 4 region slots (`NTSC-U`, `PAL`, `NTSC-J`, `NTSC-K`), see `CACHED` vs `NOT DUMPED` status and save folder per region, warn about unsupported `.iso`/`.wbfs`/`.gcz` images, switch active release, **Dump All Found to Cache**, **Dump Active to Cache**, or **Rescan `baserom/`** live (`Y` dumps the highlighted region)
  - **Retro Rewind** (`COMING SOON` placeholder — planned!)
  - **Controls & Remap** — remap all 12 GameCube buttons, switch between `Default` and `Comfort` presets, toggle `D-Pad as Stick`, adjust stick deadzone & analog trigger modes
  - **Licenses & Import Mii** — rename occupied Mario Kart Wii save slots in the active region's `rksys.dat` with an uppercase/lowercase (`abc`/`ABC`) on-screen keyboard and automatic `RFL_DB.dat` Mii name sync (creates a minimal valid database and regular Mii entry if missing or linked to a Guest Mii). Also includes **Import Mii** to load your own `.mii`/`.mae`/`.miigx`/`.rcd` (74-byte), `.rsd` (76-byte CRC-16), or full `RFL_DB.dat` (779,968-byte) files dropped into shared `ports/mkw/saves/miis/` (works across all 4 regions, even before creating a save; press `L/R` to optionally link a single imported Mii to License Slot 1–4). Magic/CRC validated, one-time `.bak` backups, atomic writes.
  - **Prebuild Shaders** — precompiles every listed shader in `cache/programs.list` (and any shipped `programs.list`) behind a progress bar before launching the game, showing the listed count on the menu
  - **Settings** — Frame Rate Cap (`AUTO` / `30 FPS`), Render Quality (`0.5X` / `1X` / `1.5X` / `2X` — **`1.5X`/`2X` are experimental**; keep **Copy Mode** on `GPU FAST` when testing them), EFB Height (`480` / `456`), GL Task Queue (`AUTO` / `1..4`), Show FPS (`Select+D-Down` / `F3`), Shader Mode (`BACKGROUND` / `SYNC (NO SKIP)` — synchronous mode avoids blank first-time models at the cost of a one-time compile hitch), Copy Mode (`GPU FAST` / `CPU SYNC (DIAG)` — forces `EFB=528`), Copy Diag Dump (`ON` / `OFF` — writes lossless `.png` snapshots + stats to `saves/diag/` and logs EFB-copy / Mii portrait-pass registers to `log.txt`), IOS Trace Log, and Launcher on Boot toggle (hold **L1** at boot to re-open)
  - **Check Updates** — runs inside the Launcher with three pit-stop status frames (`READY, SET, GO! CHECK GITHUB` → `OH NO! THERE IS A CRASH!` on failure or `CLEAR TO LEAVE THE PITSTOP!` when installed), verifies the GitHub API SHA-256 digest and zip integrity, rejects unsafe paths/symlinks, updates program files + `Mario Kart Wii.sh` in place while preserving `baserom/`, `saves/`, `cache/`, `controls.cfg`, `launcher.cfg`, `mkw.env`, and logs, and relaunches cleanly into the updated build
  - **Input Test** — live button pills, stick crosshair, and trigger readout (hold mapped **Back** or **Start** for 0.6 s to return)
- **In-game remapper & Exit to Launcher** — hold **`Select + L1 + R1`** (0.8 s) in-game to remap buttons, save to `ports/mkw/controls.cfg`, or choose **Exit to Launcher** (the last row) to cleanly save and relaunch into the Launcher menu. Saved remaps apply to **both gameplay and the Launcher / Remap menus** (with dynamic on-screen button legends).
- **`baserom/` workflow** — keep all of your region disc images neatly inside `ports/mkw/baserom/`.

---

## Install on dArkOS (PortMaster)

1. Download `mkw.zip` from [**Releases**](https://github.com/squanto00/mkw-portmaster/releases) and extract **both** `Mario Kart Wii.sh` and `mkw/` into your ports folder:
   - Single SD card: `/roms/ports/`
   - Second SD card: `/roms2/ports/`
2. Convert your legally dumped **USA (`RMCE01`), PAL (`RMCP01`), NTSC-J (`RMCJ01`), or NTSC-K (`RMCK01`) Mario Kart Wii `.iso`** to **`.rvz` (Zstandard)** in [Dolphin](https://dolphin-emu.org/):
   - Right-click the game → **Convert File** → Format: **RVZ**, Compression: **Zstandard**.
   - *(Plain `.iso`, `.wbfs`, `.gcz`, `.ciso`, and `.nkit` files are not supported by `starlet::disc`.)*
3. Copy one or **all 4** `.rvz`/`.wia` files into `ports/mkw/baserom/`:
   - **Subfolders (recommended):** `baserom/ntsc-u/`, `baserom/pal/`, `baserom/ntsc-j/`, `baserom/ntsc-k/`
   - **Or flat in `baserom/`:** any `.rvz`/`.wia` filenames (e.g., `disc.rvz`, `usa.rvz`, `pal.rvz`, `jpn.rvz`, `kor.rvz`).
4. Refresh your Ports list in EmulationStation and launch **Mario Kart Wii**.
5. *(Optional)* Open **Regions / Discs** to switch your active release or run **Dump All Found to Cache** to pre-translate every region's `main.dol` + `StaticR.rel` into `ports/mkw/cache/<ID>.gcbe`.

First launch of an uncached region takes ~25–60 s while `main.dol` and `StaticR.rel` translate into `ports/mkw/cache/<ID>.gcbe`. Subsequent launches skip translation.

> **Note for existing installs:** Updating the zip keeps your existing `ports/mkw/controls.cfg`, `baserom/`, `saves/`, and `cache/`. To switch to the `v0.1.0-beta.13` button defaults, delete `ports/mkw/controls.cfg` or select **Reset Defaults** in **Controls & Remap** and save.
>
> **Want EmulationStation / PortMaster metadata or cover art?** The release zip intentionally omits metadata files; see [`metadata_instructions.md`](metadata_instructions.md) to add `gameinfo.xml`, `port.json`, and your own cover art.

---

## Default Controls (MiniLoong Pocket 1 / GameCube layout)

| MiniLoong Button | GameCube / MKW Action |
| --- | --- |
| Analog Stick | Steer |
| D-Pad | Wheelie (`Up`) / Trick |
| **A** (`east`) | Accelerate |
| **B** (`south`) | Brake / Reverse |
| **Y** (`west`) | GC `X` |
| **X** (`north`) | GC `Y` |
| **L1** | Use / Hold Item (GC `L`) |
| **R1** | Hop / Drift (GC `R`) |
| **R2** | Look Back (GC `Z`) |
| **Start** | Pause |
| **Select + L1 + R1** (hold 0.8 s) | Open in-game Button Remapper / **Exit to Launcher** |
| **Select + Start** (or **Menu + Start**) | Quit cleanly and save |

*(You can remap everything via the Launcher, the in-game overlay, or `ports/mkw/controls.cfg`.)*

---

## Tested Hardware

| Device | SoC / GPU / RAM | CFW | Status |
| --- | --- | --- | --- |
| MiniLoong Pocket 1 | RK3566 / Mali-G52 / 1 GB | dArkOS (Debian 13) | Boots, saves, verifiable Grand Prix race (`36.0 fps` screenshot; `37.0–39.0 fps` steady warm cache, `59.9 fps` menus); all 4 regions (`RMCE01`/`RMCP01`/`RMCJ01`/`RMCK01`) verified booting with full Mii faces |

Other RK3566 / Cortex-A55 / GLES 3.1 PortMaster handhelds (e.g., ArkOS, ROCKNIX, muOS) may also work with minor launcher adjustments — reports and PRs are welcome!

### Unsupported

| Device | Notes |
| --- | --- |
| Anbernic RG SP (H700) | **Unsupported** in this repository (H700 / no analog stick). Tested via the community fork [`luketucich/mkw-portmaster`](https://github.com/luketucich/mkw-portmaster). |

---

## Roadmap

- [x] Fix minimap opaque white-square alpha bug (`v0.1.0-beta.18`, verified on hardware and in `copy_diag #9`)
- [x] Fix missing 2D Mii eyes/eyebrows/mouth (`v0.1.0-beta.23` fixed missing `WPAR`/`SPR 921` write-gather reset in `gekko-recomp`; verified across all 4 regions on hardware: `USA 28/28/28`, `PAL 41/41/41`, `JPN 22/22/22`, `KOR 22/22/22`)
- [ ] Bundle starter `programs.list` once uploaded from hardware testing
- [ ] Collect & optimize in-race RK3566/Mali-G52 performance metrics (and revisit `1.5x` / `2x` scaling afterward)
- [ ] **Retro Rewind** support (`Code.pul` static translation at `0x80394F60` / `0x81800000` + `RetroRewind6.xml` Riivolution overlays)
- [ ] Optional **Retro WFC** online support (`/dev/net/ip/top` + `/dev/net/ssl`) if race pacing holds steady 60 fps
- [x] Multi-region **4-disc manager** (`RMCE01` NTSC-U, `RMCP01` PAL, `RMCJ01` NTSC-J, `RMCK01` NTSC-K) with `baserom/` subfolders, dump-to-cache, release switching, and per-region save isolation *(verified booting & switching on hardware in `v0.1.0-beta.22`)*

---

## Building from Source

Requires Ubuntu/Debian x86_64 host with `clang`, `lld`, `llvm`, `cmake`, `ninja`, `gcc-aarch64-linux-gnu`, `g++-aarch64-linux-gnu`, `git`, `python3`:

```bash
./scripts/build.sh
```

This clones [`kirklandsig/h700-ports`](https://github.com/kirklandsig/h700-ports) at pinned commit `17fbc35adef038b93b2e5f7c02e809c15cf0af4d`, initializes the `zstd` submodule, applies [`patches/h700-ports.patch`](patches/h700-ports.patch), overlays the files in [`overlay/`](overlay/), builds the AArch64 sysroot and `mkw` binary, and writes `dist/mkw.zip`.

> **BaseOS note:** Release builds are compiled against Ubuntu 22.04 (`glibc 2.35`, Clang 15) and checked with `readelf` (`GLIBC <= 2.35`) plus a `qemu-aarch64` startup smoke test so they stay compatible with BaseOS (and forward-compatible with dArkOS `glibc 2.41`). However, I don't have a BaseOS device to personally test it—if you try it there, feel free to share feedback or a `log.txt`. (Binaries still target `-mcpu=cortex-a55` for RK3566 handhelds like the MiniLoong Pocket 1; H700 / RG SP devices aren't officially supported.)

---

## Troubleshooting

Check `ports/mkw/log.txt` after running:
- **Blank first-time models / karts:** Run **Prebuild Shaders** in the Launcher once shaders are listed, or toggle **Shader Mode** to `SYNC (NO SKIP)` in **Settings** (`shader_sync = on` in `launcher.cfg`).
- **Slow or uneven race FPS:** Open **Settings** in the Launcher and set **Frame Rate Cap** to `30 FPS` (or uncomment `export MKW_DRAW_RATE=30` in `ports/mkw/mkw.env`). Keep **Render Quality** at `1X` or `0.5X` and **Copy Mode** on `GPU FAST` — combining `1.5X`/`2X` with `CPU SYNC` forces heavy CPU readbacks (`glReadPixels` + software scaling) every frame.
- **Debugging visual glitches (Miis, karts, minimap):** Turn on **Copy Diag Dump** in **Settings** (or `copy_diag = on` in `launcher.cfg`), visit the affected screens once, then attach `ports/mkw/saves/diag/` and `ports/mkw/log.txt` to an issue. Turn it back off afterward.
- **Stuck after updating:** Use **Check Updates** in the Launcher to verify/update cleanly, or delete `ports/mkw/cache/` to force clean retranslation and shader rebuild.
- **Debugging boot hangs:** Turn on **IOS Trace Log** in **Settings** (or `export GCRT_IOS_TRACE=1` in `mkw.env`) and open an issue with `log.txt`.
- **Skipped launcher:** Hold **L1** while launching to open it again, or select **Exit to Launcher** (last row) inside the `Select + L1 + R1` overlay.

---

## AI Usage Disclaimer

AI coding assistants were used to help develop, debug, refactor, and document portions of this repository (including launcher UI features, build/CI automation, diagnostics, and patch maintenance). Changes are reviewed and tested on real MiniLoong Pocket 1 hardware where available, with host-only checks called out in release notes. If you spot a bug or AI-introduced quirk, please open an issue or PR!

---

## License & Credits

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — matching `h700-ports`, `gekko-recomp`, `Starlet`, and `WiiCompiled`. See [`LICENSE`](LICENSE) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for full upstream credits and licenses.

Big thanks to:
- **Producdevity** — [`gekko-recomp`](https://github.com/Producdevity/gekko-recomp) & [`Starlet`](https://github.com/Producdevity/starlet)
- **kirklandsig** — [`h700-ports`](https://github.com/kirklandsig/h700-ports) (base engine & frontend)
- **luketucich** — [`mkw-portmaster`](https://github.com/luketucich/mkw-portmaster) (persistent Render Quality / `half_resolution` setting, BaseOS `glibc 2.35` / Clang 15 build + ARM64 smoke-test setup; `a34362e` GX worker `spare[8]` buffer recycling, conditional wake/unlock-before-notify, contiguous FIFO burst `memcpy` fast path, `pending.insert`, `ui_draw` run-merged text quads, `Canvas::ensure` VAO/VBO preservation, `Canvas::replay` + `GL_DRAW_FRAMEBUFFER` restore, and FPS overlay vertex reuse; `f55cf0a` `RMCE01` rev 0 ARM64 NEON `PSMTXCopy`/`PSMTXConcat`/`PSMTXMultVec` wraps, no-op DC/IC cache-loop wraps, and race-only `EGG::DrawPathBloom::DrawImpl` skip; `3bb0b3d` `THPVideoDecode` menu preview bottleneck + THP `0xFF` non-stuffing/`8×4` tile ABI notes; `772b533` guarded optional spruceOS `/mnt/SDCARD/App/PyUI/dll-mali` `LD_LIBRARY_PATH` lookup)
- **mkw-sp** — [`mkw-sp/mkw-sp`](https://github.com/mkw-sp/mkw-sp) (`port.py` chunk tables & `symbols.txt` for `RMCP01`/`RMCE01`/`RMCJ01`/`RMCK01` offsets)
- **Retro-Rewind-Team** — [`rr-pulsar`](https://github.com/Retro-Rewind-Team/rr-pulsar) (`GameSource/versions.txt` & `symbols.txt` cross-check)
- **patchzyy** — [`WiiCompiled`](https://github.com/patchzyy/Wiicompiled) (`RMCE01`/`RMCP01` layout & offline IOS reference)
- **Dolphin Emulator Project** — default `Data/Sys/Wii/shared2/wc24` bootstrap tree (`GPL-2.0-or-later`)
- **Meta / Facebook** — [`zstd`](https://github.com/facebook/zstd) (`BSD-3-Clause`)

Not affiliated with, endorsed by, or associated with Nintendo. Mario Kart Wii is a trademark of Nintendo.
