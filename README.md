# Mario Kart Wii — PortMaster (`gekko-recomp` + `Starlet`)

> **Status: Beta (`v0.1.0-beta.13`).** Boots on **MiniLoong Pocket 1** (RK3566, Mali-G52, 1 GB RAM, **dArkOS**), translates `main.dol` + `StaticR.rel` directly on the handheld, creates saves and licenses, runs Grand Prix (`36.0 fps` in-race, `42.0 fps` on Vehicles in `v0.1.0-beta.9`; `27–34 fps` steady in `v0.1.0-beta.11`), and ships a built-in fullscreen GLES 3.1 Launcher & button remapper whose saved mappings apply to both gameplay and menus. `v0.1.0-beta.13` fixes **Licenses** not finding Starlet's `saves/nand/data/rksys.dat`, updates default controls (`X=west`, `Y=north`, `L=l1`, `R=r1`, `Z=r2`), adds **Exit to Launcher** in the in-game `Select + L1 + R1` overlay, adds an opt-in **Copy Diag Dump** (`saves/diag/`) toggle to pinpoint the Mii/kart/minimap bugs, and documents unsupported RG SP testing plus AI assistance.

A native Linux AArch64 PortMaster package for **Mario Kart Wii (USA / NTSC-U, `RMCE01`)** built on **`gekko-recomp`** + **`Starlet`**, with offline IOS services and layout metadata cross-referenced with **`WiiCompiled`**.

> **Legal notice:** This repository and its releases contain **no Nintendo code, game assets, keys, BIOS dumps, or disc images**. You must supply your own legally dumped copy of Mario Kart Wii (`RMCE01`), converted to `.rvz` (Zstandard) in Dolphin.

---

## Features

- **Native AArch64 static/ahead-of-time recompilation** — translates your disc's `main.dol` (9,302 functions in ~9 s, ~74 MiB peak RSS on RK3566) and `StaticR.rel` (17,007 functions in ~12 s) directly on first launch and caches them in `ports/mkw/cache/`. No emulator or JIT at runtime.
- **Lightweight OpenGL ES 3.1 renderer (`Starlet`)** — tailored for Mali-G52 and 1 GB RAM handhelds (`960×720` native on MiniLoong Pocket 1, `AX (Wii)` ALSA audio at 32 kHz).
- **Offline Wii IOS services** — `/dev/sha` (RFC 3174 SHA-1), `/dev/net/kd/time`, `/dev/net/kd/request`, `/dev/net/ncd/manage` (reports offline cleanly), Wii NAND skeleton directory creation, automatic `RFL_Res.dat` seeding from your disc's `/contents/RFLRes01.arc`, and Dolphin's default `shared2/wc24` bootstrap tree.
- **Built-in fullscreen Handheld Launcher** (opens before booting the game):
  - **Play Mario Kart Wii** (`USA / RMCE01`)
  - **Retro Rewind** (`COMING SOON` placeholder — planned!)
  - **Controls & Remap** — remap all 12 GameCube buttons, switch between `Default` and `Comfort` presets, toggle `D-Pad as Stick`, adjust stick deadzone & analog trigger modes
  - **Licenses** — rename occupied Mario Kart Wii save slots in `saves/nand/data/rksys.dat` with an on-screen keyboard (validates `RKSD0006` header + CRC-32, backs up original to `rksys.dat.bak`, atomic write; also checks Dolphin-style `title/00010004/...` paths as fallbacks)
  - **Settings** — Frame Rate Cap (`AUTO` / `30 FPS`), Render Quality (`0.5X` / `1X` / `1.5X` / `2X` — **`1.5X`/`2X` are experimental**; keep **Copy Mode** on `GPU FAST` when testing them), EFB Height (`480` / `456`), GL Task Queue (`AUTO` / `1..4`), Show FPS (`Select+D-Down` / `F3`), Copy Mode (`GPU FAST` / `CPU SYNC (DIAG)` — forces `EFB=528`), Copy Diag Dump (`ON` / `OFF` — writes PPM snapshots + stats to `saves/diag/`), IOS Trace Log, and Launcher on Boot toggle (hold **L1** at boot to re-open)
  - **Input Test** — live button pills, stick crosshair, and trigger readout (hold mapped **Back** or **Start** for 0.6 s to return)
- **In-game remapper & Exit to Launcher** — hold **`Select + L1 + R1`** (0.8 s) in-game to remap buttons, save to `ports/mkw/controls.cfg`, or choose **Exit to Launcher** to cleanly save and relaunch into the Launcher menu. Saved remaps apply to **both gameplay and the Launcher / Remap menus** (with dynamic on-screen button legends).
- **`baserom/` workflow** — keep your disc image neatly inside `ports/mkw/baserom/`.

---

## Install on dArkOS (PortMaster)

1. Download `mkw.zip` from [**Releases**](https://github.com/squanto00/mkw-portmaster/releases) and extract **both** `Mario Kart Wii.sh` and `mkw/` into your ports folder:
   - Single SD card: `/roms/ports/`
   - Second SD card: `/roms2/ports/`
2. Convert your legally dumped **USA (`RMCE01`, NTSC-U) Mario Kart Wii `.iso`** to **`.rvz` (Zstandard)** in [Dolphin](https://dolphin-emu.org/):
   - Right-click the game → **Convert File** → Format: **RVZ**, Compression: **Zstandard**.
   - *(Plain `.iso`, `.wbfs`, `.gcz`, `.ciso`, and `.nkit` files are not supported by `starlet::disc`.)*
3. Copy the `.rvz` into `ports/mkw/baserom/` as `disc.rvz` *(any `.rvz` or `.wia` filename in `baserom/` is detected)*.
4. Refresh your Ports list in EmulationStation and launch **Mario Kart Wii**.

First launch takes ~25–60 s while `main.dol` and `StaticR.rel` translate into `ports/mkw/cache/`. Subsequent launches skip translation.

> **Note for existing installs:** Updating the zip keeps your existing `ports/mkw/controls.cfg`. To switch to the new `v0.1.0-beta.13` button defaults, delete `ports/mkw/controls.cfg` or select **Reset Defaults** in **Controls & Remap** and save.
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
| MiniLoong Pocket 1 | RK3566 / Mali-G52 / 1 GB | dArkOS (Debian 13) | Boots, saves, 59.9 fps menus; race FPS & visual bug diagnostics in progress |

Other RK3566 / Cortex-A55 / GLES 3.1 PortMaster handhelds (e.g., ArkOS, ROCKNIX, muOS) may also work with minor launcher adjustments — reports and PRs are welcome!

### Unsupported

| Device | Notes |
| --- | --- |
| Anbernic RG SP (H700) | **Unsupported** in this repository (H700 / no analog stick). Tested via the community fork [`luketucich/mkw-portmaster`](https://github.com/luketucich/mkw-portmaster). |

---

## Roadmap

- [ ] Collect `Copy Diag` PPM dumps and fix the Mii face, kart thumbnail, and minimap visual bugs
- [ ] Collect & optimize in-race RK3566/Mali-G52 performance metrics (and revisit `1.5x` / `2x` scaling afterward)
- [ ] **Retro Rewind** support (`Code.pul` static translation at `0x80394F60` / `0x81800000` + `RetroRewind6.xml` Riivolution overlays)
- [ ] Optional **Retro WFC** online support (`/dev/net/ip/top` + `/dev/net/ssl`) if race pacing holds steady 60 fps
- [ ] Optional PAL (`RMCP01`) / NTSC-J (`RMCJ01`) region selector in the Launcher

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
- **Slow or uneven race FPS:** Open **Settings** in the Launcher and set **Frame Rate Cap** to `30 FPS` (or uncomment `export MKW_DRAW_RATE=30` in `ports/mkw/mkw.env`). Keep **Render Quality** at `1X` or `0.5X` and **Copy Mode** on `GPU FAST` — combining `1.5X`/`2X` with `CPU SYNC` forces heavy CPU readbacks (`glReadPixels` + software scaling) every frame.
- **Debugging visual glitches (Miis, karts, minimap):** Turn on **Copy Diag Dump** in **Settings** (or `copy_diag = on` in `launcher.cfg`), visit the affected screens once, then attach `ports/mkw/saves/diag/` and `ports/mkw/log.txt` to an issue. Turn it back off afterward.
- **Stuck after updating:** Delete `ports/mkw/cache/` to force clean retranslation and shader rebuild.
- **Debugging boot hangs:** Turn on **IOS Trace Log** in **Settings** (or `export GCRT_IOS_TRACE=1` in `mkw.env`) and open an issue with `log.txt`.
- **Skipped launcher:** Hold **L1** while launching to open it again, or select **Exit to Launcher** inside the `Select + L1 + R1` overlay.

---

## AI Usage Disclaimer

AI coding assistants were used to help develop, debug, refactor, and document portions of this repository (including launcher UI features, build/CI automation, diagnostics, and patch maintenance). Changes are reviewed and tested on real MiniLoong Pocket 1 hardware where available, with host-only checks called out in release notes. If you spot a bug or AI-introduced quirk, please open an issue or PR!

---

## License & Credits

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — matching `h700-ports`, `gekko-recomp`, `Starlet`, and `WiiCompiled`. See [`LICENSE`](LICENSE) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for full upstream credits and licenses.

Big thanks to:
- **Producdevity** — [`gekko-recomp`](https://github.com/Producdevity/gekko-recomp) & [`Starlet`](https://github.com/Producdevity/starlet)
- **kirklandsig** — [`h700-ports`](https://github.com/kirklandsig/h700-ports) (base engine & frontend)
- **luketucich** — [`mkw-portmaster`](https://github.com/luketucich/mkw-portmaster) (persistent Render Quality / `half_resolution` setting and BaseOS `glibc 2.35` / Clang 15 build + ARM64 smoke-test setup)
- **patchzyy** — [`WiiCompiled`](https://github.com/patchzyy/Wiicompiled) (`RMCE01` layout & offline IOS reference)
- **Dolphin Emulator Project** — default `Data/Sys/Wii/shared2/wc24` bootstrap tree (`GPL-2.0-or-later`)
- **Meta / Facebook** — [`zstd`](https://github.com/facebook/zstd) (`BSD-3-Clause`)

Not affiliated with, endorsed by, or associated with Nintendo. Mario Kart Wii is a trademark of Nintendo.
