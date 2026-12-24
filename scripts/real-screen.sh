#!/usr/bin/env bash
# What cannot be measured in the isolated session, on the real screen. IT OPENS FULL SCREEN WINDOWS AND TURNS
# HDR ON for a minute; when it ends, or if it is interrupted, it leaves everything as it was.
#
#   scripts/real-screen.sh <KScreen output> <results folder>      (for example, DP-2 build/real)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCREEN="$1"
OUT="$(mkdir -p "$2" && cd "$2" && pwd)"
FILMS="${ROOT}/build/films"
PLAYER="${ROOT}/build/bin/mediaplayer"
[[ -e "${FILMS}/.done" ]] || { echo "First, scripts/fidelity.sh, which makes the films." >&2; exit 1; }

state() { # hdr|wcg → enable|disable
  kscreen-doctor -j | python3 -Ic '
import json, sys
screen = next(o for o in json.load(sys.stdin)["outputs"] if o["name"] == sys.argv[1])
print("enable" if screen.get(sys.argv[2]) else "disable")' "${SCREEN}" "$1"
}
HDR="$(state hdr)" WCG="$(state wcg)"
restore() { kscreen-doctor "output.${SCREEN}.hdr.${HDR}" "output.${SCREEN}.wcg.${WCG}" >/dev/null 2>&1; }
trap restore EXIT
trap 'exit 1' INT TERM HUP
echo "Before: HDR ${HDR}, wide gamut ${WCG}"

ours() { # name, options...
  local name="$1"
  shift
  timeout 40 "${PLAYER}" --fullscreen --controls never -o ao=null "$@" 2>"${OUT}/${name}.log" || true
}
alone() { # name
  timeout 40 env LD_LIBRARY_PATH="${ROOT}/build/runtime" CADENCE_SECONDS=8 CADENCE_FILE="${OUT}/$1.txt" \
    "${ROOT}/build/runtime/mpv" --no-config --ao=null --vo=gpu-next --profile=high-quality --hwdec=nvdec \
    --video-sync=display-resample --fs --no-osc --script="${ROOT}/tests/cadence.lua" "${FILMS}/film-pq.mkv" \
    >"${OUT}/$1.log" 2>&1 || true
}
ours sdr --measure 8 --to "${OUT}/sdr.json" "${FILMS}/film-pq.mkv"
kscreen-doctor "output.${SCREEN}.hdr.enable" "output.${SCREEN}.wcg.enable" >/dev/null
sleep 4
ours hdr --measure 8 --to "${OUT}/hdr.json" "${FILMS}/film-pq.mkv"
alone mpv-hdr
# From SDR to HDR in the same window, to see whether there is a flash.
printf '%s\n' "${FILMS}/film-sdr.mkv" "${FILMS}/film-pq.mkv" >"${OUT}/switch.m3u"
timeout 9 "${PLAYER}" --fullscreen --controls never -o ao=null -o length=3 -o keep-open=no "${OUT}/switch.m3u" \
  2>"${OUT}/switch.log" || true
restore
sleep 3
echo "After: HDR $(state hdr), wide gamut $(state wcg)"
