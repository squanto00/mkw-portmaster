#!/bin/bash
# PORTMASTER: mkw.zip, Mario Kart Wii.sh

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

if [ -f "$controlfolder/control.txt" ]; then
  # shellcheck disable=SC1090
  source "$controlfolder/control.txt"
  [ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
  if command -v get_controls >/dev/null 2>&1; then
    get_controls
  fi
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ -n "${directory:-}" ] && [ -d "/$directory/ports/mkw" ]; then
  GAMEDIR="/$directory/ports/mkw"
elif [ -d "$SCRIPT_DIR/mkw" ]; then
  GAMEDIR="$SCRIPT_DIR/mkw"
else
  echo "Mario Kart Wii: port directory 'mkw' not found next to launcher." >&2
  exit 1
fi

cd "$GAMEDIR" || exit 1
mkdir -p "$GAMEDIR/baserom/ntsc-u" "$GAMEDIR/baserom/pal" "$GAMEDIR/baserom/ntsc-j" "$GAMEDIR/baserom/ntsc-k" "$GAMEDIR/saves" "$GAMEDIR/cache"

# Optional user overrides (MKW_DRAW_RATE, MKW_EFB_HEIGHT, GCRT_IOS_TRACE, etc.).
if [ -f "$GAMEDIR/mkw.env" ]; then
  # shellcheck disable=SC1090
  source "$GAMEDIR/mkw.env"
fi

# Optional spruceOS controller-aware fbdev SDL library path (no-op on dArkOS/other CFWs).
if [ -d /mnt/SDCARD/App/PyUI/dll-mali ]; then
  export LD_LIBRARY_PATH="/mnt/SDCARD/App/PyUI/dll-mali${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

LOG="$GAMEDIR/log.txt"
if [ -s "$LOG" ]; then
  cp -f "$LOG" "$GAMEDIR/log.prev.txt" 2>/dev/null || true
fi
: > "$LOG"
echo "=== Mario Kart Wii (USA/PAL/NTSC-J/NTSC-K) PortMaster launch $(date -u '+%Y-%m-%dT%H:%M:%SZ') ===" >> "$LOG"
echo "GAMEDIR=$GAMEDIR CFW=${CFW_NAME:-unknown} DEVICE=${DEVICE_NAME:-unknown}" >> "$LOG"

# Hold CPU/GPU at top non-overclocked frequencies during gameplay and restore on exit.
STATE_DIR="${XDG_RUNTIME_DIR:-/var/run}/mkw-port-clocks"
save_and_set() {
  local name="$1" file="$2" val="$3" old
  [ -w "$file" ] && [ -n "$val" ] || return 0
  old="$(cat "$file" 2>/dev/null)" || return 0
  [ -n "$old" ] || return 0
  mkdir -p "$STATE_DIR" 2>/dev/null || return 0
  printf '%s\n%s\n' "$file" "$old" > "$STATE_DIR/$name"
  printf '%s\n' "$val" > "$file" 2>/dev/null || true
}
restore_clocks() {
  local note file old
  [ -d "$STATE_DIR" ] || return 0
  for note in "$STATE_DIR"/*; do
    [ -f "$note" ] || continue
    { read -r file; read -r old; } < "$note"
    printf '%s\n' "$old" > "$file" 2>/dev/null || true
    rm -f "$note"
  done
  rmdir "$STATE_DIR" 2>/dev/null || true
}
cleanup() {
  if [ -n "${COMBO_PID:-}" ]; then
    kill "$COMBO_PID" 2>/dev/null || true
  fi
  restore_clocks
  sync "$LOG" 2>/dev/null || sync 2>/dev/null || true
  if command -v pm_finish >/dev/null 2>&1; then
    pm_finish
  fi
}
trap cleanup EXIT
trap 'if [ -n "${GAME_PID:-}" ]; then kill "$GAME_PID" 2>/dev/null; wait "$GAME_PID" 2>/dev/null; fi; exit 143' HUP INT TERM

restore_clocks
save_and_set cpu_gov /sys/devices/system/cpu/cpufreq/policy0/scaling_governor performance
for gpu_dir in /sys/class/devfreq/fde60000.gpu /sys/class/devfreq/gpu /sys/class/devfreq/*gpu*; do
  if [ -d "$gpu_dir" ] && [ -r "$gpu_dir/available_frequencies" ]; then
    gpu_max="$(tr ' ' '\n' < "$gpu_dir/available_frequencies" 2>/dev/null | sort -n | tail -n 1)"
    save_and_set gpu_min "$gpu_dir/min_freq" "$gpu_max"
    break
  fi
done

# Locate a seed USA (RMCE01), PAL (RMCP01), NTSC-J (RMCJ01), or NTSC-K (RMCK01) disc image (.rvz or .wia).
# Search baserom/, its 1-level subfolders (ntsc-u/, pal/, ntsc-j/, ntsc-k/, etc.), and port root fallback.
# The launcher inspects all discovered disc headers directly and switches regions via launcher.cfg.
DISC=""
PREF_REGION=""
if [ -f "$GAMEDIR/launcher.cfg" ]; then
  PREF_REGION="$(awk -F= '/^[[:space:]]*region[[:space:]]*=/{gsub(/[[:space:]]/,"",$2); print tolower($2)}' "$GAMEDIR/launcher.cfg" | tail -n 1)"
fi
search_dirs=("$GAMEDIR/baserom")
case "$PREF_REGION" in
  rmce01|usa|ntsc-u|ntscu) search_dirs=("$GAMEDIR/baserom/ntsc-u" "$GAMEDIR/baserom/usa" "${search_dirs[@]}") ;;
  rmcp01|pal|eur|eu)       search_dirs=("$GAMEDIR/baserom/pal" "$GAMEDIR/baserom/eur" "${search_dirs[@]}") ;;
  rmcj01|jpn|ntsc-j|ntscj) search_dirs=("$GAMEDIR/baserom/ntsc-j" "$GAMEDIR/baserom/jpn" "${search_dirs[@]}") ;;
  rmck01|kor|ntsc-k|ntsck) search_dirs=("$GAMEDIR/baserom/ntsc-k" "$GAMEDIR/baserom/kor" "${search_dirs[@]}") ;;
esac
shopt -s nullglob nocaseglob
for sub in "$GAMEDIR/baserom"/*/; do
  search_dirs+=("${sub%/}")
done
search_dirs+=("$GAMEDIR")
shopt -u nullglob nocaseglob

shopt -s nullglob nocaseglob
for dir in "${search_dirs[@]}"; do
  [ -d "$dir" ] || continue
  for candidate in "$dir/disc.rvz" "$dir/disc.wia"; do
    if [ -f "$candidate" ]; then
      DISC="$candidate"
      break 2
    fi
  done
  matches=("$dir"/*.rvz "$dir"/*.wia)
  if [ "${#matches[@]}" -ge 1 ]; then
    DISC="${matches[0]}"
    break
  fi
done
shopt -u nullglob nocaseglob

if [ -z "$DISC" ]; then
  MSG="No Mario Kart Wii .rvz or .wia disc image found in $GAMEDIR/baserom (or ntsc-u/, pal/, ntsc-j/, ntsc-k/). Convert your USA (RMCE01), PAL (RMCP01), NTSC-J (RMCJ01), or NTSC-K (RMCK01) ISO to RVZ (Zstandard) in Dolphin and copy it there."
  echo "$MSG" | tee -a "$LOG" >&2
  shopt -s nullglob nocaseglob
  bad=("$GAMEDIR/baserom"/*.iso "$GAMEDIR/baserom"/*.wbfs "$GAMEDIR/baserom"/*.gcz "$GAMEDIR/baserom"/*.ciso "$GAMEDIR/baserom"/*/*.iso "$GAMEDIR/baserom"/*/*.wbfs "$GAMEDIR/baserom"/*/*.gcz "$GAMEDIR/baserom"/*/*.ciso "$GAMEDIR"/*.iso "$GAMEDIR"/*.wbfs "$GAMEDIR"/*.gcz "$GAMEDIR"/*.ciso)
  shopt -u nullglob nocaseglob
  for b in "${bad[@]}"; do
    echo "Detected unsupported image format: $b (convert to Zstandard .rvz in Dolphin)." | tee -a "$LOG" >&2
  done
  if command -v pm_message >/dev/null 2>&1; then
    pm_message "$MSG"
    sleep 6
  fi
  exit 1
fi

echo "Seed disc image: $DISC (preferred region: ${PREF_REGION:-auto})" >> "$LOG"

# Starlet configures setting.txt automatically from the disc's region (USA/RMCE01, EUR/RMCP01, JPN/RMCJ01).

# MiniLoong Pocket 1 has 1 analog stick and Nintendo-labeled face buttons.
export ANALOG_STICKS="${ANALOG_STICKS:-1}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}"
if [ -z "${SDL_GAMECONTROLLERCONFIG:-}" ] && [ -n "${sdl_controllerconfig:-}" ]; then
  export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
fi
export LD_LIBRARY_PATH="$GAMEDIR/libs.aarch64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

if [ ! -f "$GAMEDIR/mkw" ]; then
  echo "Missing binary: $GAMEDIR/mkw" | tee -a "$LOG" >&2
  exit 1
fi
chmod +x "$GAMEDIR/mkw" 2>/dev/null || true

if command -v pm_platform_helper >/dev/null 2>&1; then
  pm_platform_helper "$GAMEDIR/mkw"
fi

EXTRA_ARGS=""
CODE=0
while true; do
  if [ -n "$EXTRA_ARGS" ]; then
    echo "Launching: $GAMEDIR/mkw $DISC $GAMEDIR/saves $GAMEDIR/cache $EXTRA_ARGS" >> "$LOG"
    "$GAMEDIR/mkw" "$DISC" "$GAMEDIR/saves" "$GAMEDIR/cache" "$EXTRA_ARGS" >> "$LOG" 2>&1 &
  else
    echo "Launching: $GAMEDIR/mkw $DISC $GAMEDIR/saves $GAMEDIR/cache" >> "$LOG"
    "$GAMEDIR/mkw" "$DISC" "$GAMEDIR/saves" "$GAMEDIR/cache" >> "$LOG" 2>&1 &
  fi
  GAME_PID=$!

  COMBO_PID=""
  if command -v python3 >/dev/null 2>&1 && [ -f "$GAMEDIR/helpers/exit_combo.py" ]; then
    python3 "$GAMEDIR/helpers/exit_combo.py" "$GAME_PID" >> "$LOG" 2>&1 &
    COMBO_PID=$!
  fi

  wait "$GAME_PID"
  CODE=$?
  GAME_PID=""
  if [ -n "$COMBO_PID" ]; then
    kill "$COMBO_PID" 2>/dev/null || true
    wait "$COMBO_PID" 2>/dev/null || true
    COMBO_PID=""
  fi
  if [ "$CODE" -eq 42 ]; then
    echo "=== mkw returning to launcher (code 42) ===" >> "$LOG"
    EXTRA_ARGS="--launcher"
    sleep 0.3
    continue
  fi
  if [ "$CODE" -eq 43 ]; then
    echo "=== mkw running GitHub updater (code 43) ===" >> "$LOG"
    if command -v python3 >/dev/null 2>&1 && [ -f "$GAMEDIR/helpers/updater.py" ]; then
      python3 "$GAMEDIR/helpers/updater.py" --gamedir "$GAMEDIR" --update >> "$LOG" 2>&1 || true
    else
      echo "UPDATE FAILED: PYTHON3 OR UPDATER MISSING" > "$GAMEDIR/.launcher_status.txt"
    fi
    chmod +x "$GAMEDIR/mkw" "$GAMEDIR/helpers/"*.py 2>/dev/null || true
    EXTRA_ARGS="--launcher"
    sleep 0.3
    continue
  fi
  break
done
[ "$CODE" -eq 143 ] && CODE=0
echo "=== mkw exited with code $CODE ===" >> "$LOG"
exit "$CODE"
