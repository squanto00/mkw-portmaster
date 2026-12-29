# Mario Kart Wii (`RMCE01` / `RMCP01` / `RMCJ01` / `RMCK01`) — Experimental PortMaster Build (MiniLoong Pocket 1 / dArkOS)

This is an **experimental**, community-built native AArch64 PortMaster package targeting the **MiniLoong Pocket 1** (Rockchip RK3566, Cortex-A55, Mali-G52, 1 GB RAM) running **dArkOS**.

It combines:
- **`gekko-recomp`** (from `Producdevity` / `kirklandsig/h700-ports`): translates your disc's PowerPC `main.dol` and `StaticR.rel` straight to AArch64 machine code on first launch (no emulator/JIT at runtime, no 20 GB PC build).
- **`Starlet`** (OpenGL ES 3.1 + `starlet::ios` + `starlet::dsp` `ax_wii`): lightweight Mali-friendly graphics/audio/IOS layer designed for ~1 GB RAM handhelds. Automatically writes `setting.txt` and default `SYSCONF` language to match `RMCE01` (USA), `RMCP01` (PAL), `RMCJ01` (NTSC-J), or `RMCK01` (NTSC-K / Korea).
- **`WiiCompiled` (`patchzyy/Wiicompiled`) reference integration**: offline IOS device behavior (`/dev/sha`, `/dev/net/kd/time`, `/dev/net/kd/request`, `/dev/net/ncd/manage`) and `RMCE01` layout metadata.

**No copyrighted Nintendo code, game assets, or disc images are included.** Online play (Nintendo WFC / Retro WFC) is **not** implemented; `/dev/net/ncd/manage` reports offline/disconnected.

---

## Status / Honest Expectations (including Retro Rewind)

Verified on **MiniLoong Pocket 1** (`RMCE01` USA): boots, creates saves/licenses, and runs a **verifiable Grand Prix race** (`36.0 fps` mid-race screenshot; `59.9 fps` menus and `37.0–39.0 fps` steady with warm shader cache).
- **Regions:** Supports **USA (`RMCE01`)**, **PAL (`RMCP01`)**, **NTSC-J (`RMCJ01`)**, and **NTSC-K (`RMCK01`)** simultaneously in `baserom/` with Launcher switching, **Dump All Found to Cache**, and automatic per-region save isolation (shared `saves/miis/`). All 4 regions verified booting and switching on hardware in `v0.1.0-beta.22`.
- **Retro Rewind** needs extra support for `Code.pul` (Kamek/Pulsar runtime code) + Riivolution overlays — not implemented yet.
- First launch of an uncached region takes ~25–60 seconds while `gekko-recomp` translates `main.dol` and `StaticR.rel` into `cache/<ID>.gcbe`.
- Try **Frame Rate Cap = `30 FPS`** in Settings (or `MKW_DRAW_RATE=30` in `mkw.env`) if frame pacing is uneven.

---

## Install on dArkOS

1. Copy **both** `Mario Kart Wii.sh` and the `mkw/` folder into your PortMaster ports directory:
   - Single SD card: `/roms/ports/`
   - Second SD card (if used): `/roms2/ports/`
2. Convert your legally dumped **USA (`RMCE01`), PAL (`RMCP01`), NTSC-J (`RMCJ01`), or NTSC-K (`RMCK01`) Mario Kart Wii `.iso`** to **`.rvz` with Zstandard compression**:
   - In [Dolphin](https://dolphin-emu.org/): right-click the game → **Convert File** → Format: **RVZ**, Compression: **Zstandard**.
   - *(Plain `.iso`, `.wbfs`, `.gcz`, `.ciso`, and `.nkit` images are NOT supported by `starlet::disc`.)*
3. Copy one or **all 4** `.rvz`/`.wia` files into `ports/mkw/baserom/`:
   - Recommended subfolders: `baserom/ntsc-u/`, `baserom/pal/`, `baserom/ntsc-j/`, `baserom/ntsc-k/`
   - Or flat inside `ports/mkw/baserom/` (any `.rvz`/`.wia` filename works).
4. Refresh the Ports list in EmulationStation and launch **Mario Kart Wii**.
5. Open **Regions / Discs** in the Launcher to switch releases or pre-translate all detected discs into `cache/<ID>.gcbe`.

Saves live in `ports/mkw/saves/nand/` (and `ports/mkw/saves/regions/<ID>/` for additional regions so `rksys.dat` and `SYSCONF` never collide; `ports/mkw/saves/miis/` is shared). Translated code and shader caches live in `ports/mkw/cache/`.

---

## Controls (MiniLoong Pocket 1 / GameCube layout)

| MiniLoong Button | GameCube / Mario Kart Wii Action |
| --- | --- |
| Analog stick | Steer |
| D-pad | Wheelie (Up) / Trick |
| **A** (east) | Accelerate |
| **B** (south) | Brake / Reverse |
| **Y** (west) | GC `X` |
| **X** (north) | GC `Y` |
| **L1** | Use / Hold Item (GC `L`) |
| **R1** | Hop / Drift (GC `R`) |
| **R2** | Look Back (GC `Z`) |
| **Start** | Pause |
| **Select + L1 + R1** (hold 0.8 s) | Open in-game Remapper / **Exit to Launcher** |
| **Select + Start** (or **Menu + Start**) | Quit cleanly and save |

### Built-in Handheld Launcher
On launch, a fullscreen menu opens before the game boots:
- **Play Mario Kart Wii** (`USA/PAL/JPN/KOR`) — start the selected release immediately (`Left`/`Right` quick-cycles found discs).
- **Regions / Discs** — manage all 4 regions (`RMCE01`, `RMCP01`, `RMCJ01`, `RMCK01`), switch active release (`launcher.cfg`: `region = ...`), **Dump All Found to Cache**, **Dump Active to Cache**, or **Rescan `baserom/`** (`Y` dumps the highlighted region). Warns on unsupported `.iso`/`.wbfs`/`.gcz` images.
- **Retro Rewind** — placeholder (`COMING SOON`; not implemented yet).
- **Controls & Remap** — remap all 12 GameCube buttons, switch between `Default` and `Comfort` presets, toggle `D-pad as Stick`, and tune stick deadzone / analog trigger modes. Saves to `ports/mkw/controls.cfg`.
- **Licenses & Import Mii** — rename occupied license slots in the active region's `rksys.dat` with uppercase/lowercase (`abc`/`ABC`) OSK support, syncing the linked Mii name in that region's `RFL_DB.dat`. Use **Import Mii** to drop your own `.mii`/`.mae`/`.miigx`/`.rcd` (74-byte), `.rsd` (76-byte CRC-16), or full `RFL_DB.dat` (779,968-byte) files into shared `ports/mkw/saves/miis/` and import them into the active region (even before creating a save; `L/R` optionally links a single Mii to License Slot 1–4). Validated by magic/CRC with one-time `.bak` backups and atomic writes.
- **Pre-Cache Region** — verifies/translates the active region's entire `.dol`/`.rel` code (`cache/<ID>.gcbe`) if missing or stale, then compiles every listed shader in `cache/programs.list` (and any shipped `programs.list`) behind a progress bar before returning to the Launcher. *(Wii TEV shaders not yet in `programs.list` are discovered dynamically the first time a track/effect renders.)*
- **Settings** — configure Frame Rate Cap (`AUTO` / `30 FPS`), Render Quality (`0.5X` / `1X` / `1.5X` / `2X` — `1.5X`/`2X` experimental; use `GPU FAST`), EFB Height (`480` / `456`), GL Task Queue (`AUTO` / `1..4`), Show FPS (`Select+D-Down` / `F3`), Shader Mode (`BG (SKIP NEW)` / `SYNC (WAIT NEW)` — only affects uncached shaders; identical once cached), Copy Mode (`GPU FAST` / `CPU SYNC (DIAG)`), Copy Diag Dump (`saves/diag/` PNGs + EFB-copy / Mii portrait-pass register log), IOS Trace Log, and whether to show the launcher on boot (if turned off, hold **L1** at launch to open it). Saves to `ports/mkw/launcher.cfg`.
- **Check Updates** — runs inside the Launcher with three pit-stop status frames (`READY, SET, GO! CHECK GITHUB`, `OH NO! THERE IS A CRASH!`, `CLEAR TO LEAVE THE PITSTOP!`), verifies the SHA-256 digest and zip integrity, updates program files + `Mario Kart Wii.sh` in place while preserving `baserom/`, `saves/`, `cache/`, `controls.cfg`, `launcher.cfg`, `mkw.env`, and logs, then relaunches cleanly.
- **Input Test** — live readout of every button, trigger, and stick axis (hold mapped **Back** or **Start** for 0.6 s to return).

### Remapping Controls & Exiting to Launcher
- **From Launcher:** Open **Controls & Remap** before starting the game.
- **On-device (in-game):** Hold **Select + L1 + R1** for ~0.8 seconds to open the built-in remap overlay (or pass `--remap` to `mkw` to open it on launch). Use **D-pad Up/Down** to pick a row, confirm to bind a button (3 s timeout cancels), clear to set `NONE`, save to write `controls.cfg`, cancel without saving, or select **Exit to Launcher** (the last row) to cleanly save and relaunch into the Launcher menu.
- **Text file:** Edit `ports/mkw/controls.cfg` directly (supports multiple comma-separated bindings per button, `none`, `dpad_as_stick = auto|on|off`, `stick_deadzone`, `trigger_threshold`, and `l_analog`/`r_analog`).
- `Select + Start` (or `Menu + Start`) quits cleanly.

---

## Troubleshooting

1. Open `ports/mkw/log.txt` after launching.
2. Common tuning flags live in `ports/mkw/mkw.env` (uncomment the lines you want):
   - `export MKW_DRAW_RATE=30` — cap rendered frames to 30 fps while keeping full-rate simulation.
   - `export MKW_EFB_HEIGHT=456` — switch EFB height from 480 to 456.
   - `export MKW_QUEUED_TASKS=2` — deeper GL task queue.
   - `export MKW_LEGACY_MATH=1` — disable ARM64 NEON fast math, no-op cache-loop wraps, and race-only bloom skip for all 4 rev 0 regions (triggers one-time retranslation).
   - `export MKW_KEEP_BLOOM=1` — keep `EGG::DrawPathBloom::DrawImpl` enabled during races while retaining ARM64 fast math (no retranslation required).
   - `export MKW_LEGACY_VIDEO=1` — disable the native baseline 4:2:0 JPEG `THPVideoDecode` decoder (triggers one-time retranslation).
   - `export MKW_PROFILE=gl` (or `guest` / `gx`) — sample the chosen thread at 1 kHz; pair with `export MKW_PROFILE_FROM=20` and `export MKW_PROFILE_SEC=15` to print the top 40 hot functions into `log.txt` during a race or menu.
   - `export GCRT_COPY_DIAG=1` — dump EFB/copy diagnostic PNGs and stats into `ports/mkw/saves/diag/` (plus Mii draw/copy timeline, stamp-mismatch, and `dma_diag` logs in `log.txt`).
   - `export GCRT_NO_STAMPS=1` — disable resident-copy RAM stamps (A/B diagnostic test for Mii/portrait `not-intact` fallbacks).
   - `export GCRT_NO_LIST_CACHE=1` — disable Starlet's GX display-list cache (A/B diagnostic test).
   - `export GCRT_GX_INLINE=1` / `export GCRT_GX_EAGER=1` — run GX decoding inline on the guest thread with 32-byte flushes to capture exact `mii_bt` guest call stacks.
   - `export STARLET_GX_SYNC_STATS=1` — log Starlet sync/materialize timings and refusal reasons.
   - `export GCRT_IOS_TRACE=1` — log every Wii IOS call (essential for debugging boot hangs!).
   - `export GCBE_IO_LOG=1` — log hardware register accesses.
3. Deleting `ports/mkw/cache/` forces a clean retranslation and shader rebuild.

---

## Unsupported Hardware & AI Disclaimer

- **Anbernic RG SP (H700):** Unsupported here; tested via [`luketucich/mkw-portmaster`](https://github.com/luketucich/mkw-portmaster).
- **AI usage:** AI coding assistants were used to help develop, debug, refactor, and document parts of this port.

---

## Credits & License

Licensed under **GPL-3.0** (see `LICENSE` and `THIRD_PARTY_NOTICES.md`).
