#!/usr/bin/env bash
# Lo que no se puede medir en la sesión aislada, en la pantalla de verdad. ABRE VENTANAS A PANTALLA COMPLETA
# Y ENCIENDE EL HDR durante un minuto; al terminar, o si se corta, lo deja como estaba.
#
#   scripts/real-screen.sh <salida de KScreen> <carpeta de resultados>      (por ejemplo, DP-2 build/real)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCREEN="$1"
OUT="$(mkdir -p "$2" && cd "$2" && pwd)"
FILMS="${ROOT}/build/films"
PLAYER="${ROOT}/build/bin/mediaplayer"
[[ -e "${FILMS}/.done" ]] || { echo "Antes, scripts/fidelity.sh, que crea los vídeos." >&2; exit 1; }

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
echo "Antes: HDR ${HDR}, gama amplia ${WCG}"

ours() { # nombre, opciones...
  local name="$1"
  shift
  timeout 40 "${PLAYER}" --fullscreen --controls never -o ao=null "$@" 2>"${OUT}/${name}.log" || true
}
alone() { # nombre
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
# De SDR a HDR en la misma ventana, para ver si hay un fogonazo.
printf '%s\n' "${FILMS}/film-sdr.mkv" "${FILMS}/film-pq.mkv" >"${OUT}/switch.m3u"
timeout 9 "${PLAYER}" --fullscreen --controls never -o ao=null -o length=3 -o keep-open=no "${OUT}/switch.m3u" \
  2>"${OUT}/switch.log" || true
restore
sleep 3
echo "Después: HDR $(state hdr), gama amplia $(state wcg)"
