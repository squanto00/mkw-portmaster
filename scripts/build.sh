#!/usr/bin/env bash
# Reproducible cross-compile and PortMaster packaging script for mkw-portmaster.
# Host requirements: clang, lld, llvm, cmake, ninja-build, git, python3,
#                    gcc-aarch64-linux-gnu, g++-aarch64-linux-gnu,
#                    libsdl2-dev, libgles-dev, libegl-dev.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
DIST="${DIST:-$ROOT/dist}"
H700_COMMIT="17fbc35adef038b93b2e5f7c02e809c15cf0af4d"
SRC="$WORK/h700-ports"
SYSROOT="$SRC/build/sysroot"
BUILD="$SRC/build/mkw"

mkdir -p "$WORK" "$DIST"

if [ ! -d "$SRC/.git" ]; then
  git clone https://github.com/kirklandsig/h700-ports.git "$SRC"
  git -C "$SRC" checkout "$H700_COMMIT"
  git -C "$SRC" submodule update --init --recursive engine/starlet/third_party/zstd
else
  echo "Using existing checkout at $SRC"
fi

if git -C "$SRC" apply --check "$ROOT/patches/h700-ports.patch" 2>/dev/null; then
  git -C "$SRC" apply "$ROOT/patches/h700-ports.patch"
else
  echo "Patch already applied (or tree modified); verifying reverse check..."
  git -C "$SRC" apply --reverse --check "$ROOT/patches/h700-ports.patch"
fi

cp -r "$ROOT/overlay/"* "$SRC/"

if [ ! -d "$SYSROOT" ]; then
  (cd "$SRC" && bash engine/sysroot.sh "$SYSROOT")
fi

GC_CLANG="${GC_CLANG:-$(command -v clang)}"
GC_CLANGXX="${GC_CLANGXX:-$(command -v clang++)}"
GC_LLD="${GC_LLD:-$(command -v ld.lld)}"

# Clang 15 on Ubuntu 22.04 predates --no-default-config; keep the RK3566 Cortex-A55 flags.
toolchain="$SRC/mkw/cmake/aarch64-rk3566.cmake"
if ! "$GC_CLANG" --no-default-config -x c -c /dev/null -o /dev/null >/dev/null 2>&1; then
  sed 's/--no-default-config //g' "$toolchain" > "$WORK/rk3566.cmake"
  toolchain="$WORK/rk3566.cmake"
fi

cmake -S "$SRC/mkw/src" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
  -DGC_SYSROOT="$SYSROOT" \
  -DGC_CLANG="$GC_CLANG" \
  -DGC_CLANGXX="$GC_CLANGXX" \
  -DGC_LLD="$GC_LLD" \
  -DGEKKO_DIR="$SRC/engine/gekko-recomp" \
  -DGC_STARLET_DIR="$SRC/engine/starlet"

cmake --build "$BUILD" --target mkw

STAGE="$WORK/pkg"
rm -rf "$STAGE"
cp -r "$ROOT/packaging" "$STAGE"
aarch64-linux-gnu-strip --strip-unneeded -o "$STAGE/mkw/mkw" "$BUILD/mkw"
aarch64-linux-gnu-nm -D "$STAGE/mkw/mkw" | grep -q " T hle_OSNotifyLink$"
aarch64-linux-gnu-nm -D "$STAGE/mkw/mkw" | grep -q " T hle_OSNotifyUnlink$"
aarch64-linux-gnu-readelf -d "$STAGE/mkw/mkw" | grep NEEDED
max_glibc=$(aarch64-linux-gnu-readelf -V "$STAGE/mkw/mkw" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
echo "Required libc: $max_glibc"
if [ "$(printf '%s\n' "$max_glibc" GLIBC_2.35 | sort -V | tail -1)" != GLIBC_2.35 ]; then
  echo "BaseOS supports glibc up to 2.35. Use the Ubuntu 22.04 cross toolchain." >&2
  exit 1
fi
chmod 0755 "$STAGE/Mario Kart Wii.sh" "$STAGE/mkw/mkw" "$STAGE/mkw/helpers/exit_combo.py" "$STAGE/mkw/helpers/updater.py"

VERSION="${MKW_VERSION:-}"
if [ -z "$VERSION" ]; then
  VERSION="$(git -C "$ROOT" describe --tags --exact-match 2>/dev/null || true)"
fi
if [ -z "$VERSION" ] && [ -f "$ROOT/packaging/mkw/version.txt" ]; then
  VERSION="$(tr -d '\r\n ' < "$ROOT/packaging/mkw/version.txt")"
fi
printf '%s\n' "${VERSION:-dev}" > "$STAGE/mkw/version.txt"
echo "Stamped version: $(cat "$STAGE/mkw/version.txt")"

OUT="$DIST/mkw.zip"
rm -f "$OUT"
python3 - "$STAGE" "$OUT" <<'PY'
import os, sys, zipfile

pkg, out = sys.argv[1], sys.argv[2]
execs = {"Mario Kart Wii.sh", "mkw/mkw", "mkw/helpers/exit_combo.py", "mkw/helpers/updater.py"}
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
    for root, dirs, files in os.walk(pkg):
        dirs[:] = sorted(d for d in dirs if d != "__pycache__")
        for f in sorted(files):
            if f.endswith(".pyc"):
                continue
            full = os.path.join(root, f)
            rel = os.path.relpath(full, pkg).replace(os.sep, "/")
            zi = zipfile.ZipInfo.from_file(full, rel)
            zi.external_attr = (0o100755 if rel in execs else 0o100644) << 16
            zi.create_system = 3
            with open(full, "rb") as fp:
                zf.writestr(zi, fp.read(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
with zipfile.ZipFile(out, "r") as zf:
    assert zf.testzip() is None
PY

echo "Built $OUT"
sha256sum "$OUT" "$BUILD/mkw"
