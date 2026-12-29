# Third-Party Notices

This experimental Mario Kart Wii (`RMCE01` USA, `RMCP01` PAL, `RMCJ01` NTSC-J, `RMCK01` NTSC-K) PortMaster package is distributed under the **GNU General Public License v3.0 (GPL-3.0)** and contains no Nintendo code, assets, or disc data.

Components and references:
- **gekko-recomp** (GPL-3.0): https://github.com/Producdevity/gekko-recomp (with modifications from https://github.com/kirklandsig/h700-ports, plus `WPAR`/`SPR 921` write-gather reset fix).
- **Starlet** (GPL-3.0): https://github.com/Producdevity/starlet (with modifications from https://github.com/kirklandsig/h700-ports, plus offline `/dev/sha` and `/dev/net/kd/*`, `/dev/net/ncd/manage` services added for this build).
- **luketucich/mkw-portmaster** (GPL-3.0): https://github.com/luketucich/mkw-portmaster — borrowed features and optimizations:
  - Persistent Render Quality (`half_resolution`) setting and BaseOS `glibc 2.35` / Clang 15 build + ARM64 smoke-test setup
  - `a34362e`: GX worker `spare[8]` buffer pool reuse, conditional wake/unlock-before-notify, contiguous FIFO burst `memcpy` fast path, `pending.insert`, `ui_draw` horizontal run-merged text quads, `Canvas::ensure` VAO/VBO preservation, `Canvas::replay` + `GL_DRAW_FRAMEBUFFER` restore, and FPS overlay vertex buffer reuse
  - `f55cf0a`: `RMCE01` rev 0 ARM64 NEON `PSMTXCopy`/`PSMTXConcat`/`PSMTXMultVec` wraps, unified-memory no-op DC/IC cache-loop wraps, and race-only `EGG::DrawPathBloom::DrawImpl` skip (`MKW_LEGACY_MATH=1` / `MKW_KEEP_BLOOM=1`; extended to `RMCP01`/`RMCJ01`/`RMCK01` in `v0.1.0-beta.25`)
  - `3bb0b3d`: Identified the `THPVideoDecode` menu preview bottleneck, omitted `0x00` stuffing after `0xFF` in THP entropy data, `8×4` tile layout, and `r3–r6` ABI (implemented via a clean-room zero-dependency baseline 4:2:0 JPEG decoder in `mkw_thp.hpp`)
  - `772b533`: Guarded optional spruceOS `/mnt/SDCARD/App/PyUI/dll-mali` `LD_LIBRARY_PATH` lookup in `Mario Kart Wii.sh` (without RG SP / H700 defaults)
- **mkw-sp** (MIT): https://github.com/mkw-sp/mkw-sp (`port.py` chunk tables and `symbols.txt` referenced for `RMCP01`/`RMCE01`/`RMCJ01`/`RMCK01` function addresses and `.rel` `.data` bounds).
- **Retro-Rewind-Team/rr-pulsar** (GPL-3.0): https://github.com/Retro-Rewind-Team/rr-pulsar (`GameSource/versions.txt` and `symbols.txt` cross-checked for `RMCP01`/`RMCE01`/`RMCJ01` addresses).
- **Zstandard** (BSD-3-Clause): https://github.com/facebook/zstd (linked statically via Starlet for `.rvz`/`.wia` decompression).
- **WiiCompiled** (GPL-3.0): https://github.com/patchzyy/Wiicompiled (referenced for Mario Kart Wii layout metadata and offline NWC24/KD/NCD/`/dev/sha` IOS behavior).
- **Dolphin Emulator Project** (GPL-2.0-or-later): https://github.com/dolphin-emu/dolphin (`Data/Sys/Wii/shared2/wc24` unmodified default WiiConnect24 bootstrap tree embedded for first-run NAND seeding; no Nintendo code, keys, or game assets).
