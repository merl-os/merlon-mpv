#!/usr/bin/env bash
# Usa el reproductor como una persona, en una sesión aislada: ratón, teclado y capturas.
#
#   scripts/ui.sh <carpeta de salida> [película] -- <acciones de tools/poke…>
#
# La película es una de build/films (demo-film.sh hace la de demo/). UI_ARGS son opciones del programa.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ "${1:-}" != "--inside" ]]; then
  out="$1"
  film=""
  [[ "$2" == "--" ]] || { film="/tmp/films/$2"; shift; }
  shift 2
  export SANDBOX_FILMS="${ROOT}/build/films" SANDBOX_SIZE="${SANDBOX_SIZE:-2560x1440}" SANDBOX_SCALE="${SANDBOX_SCALE:-1.5}"
  exec "${ROOT}/scripts/sandbox.sh" "${out}" env UI_ENV="${UI_ENV:-}" UI_ARGS="${UI_ARGS:-}" KWIN_WAYLAND_NO_PERMISSION_CHECKS=1 LANGUAGE="${LANGUAGE:-es}" \
    /tmp/app/scripts/ui.sh --inside "${film}" "$@"
fi
film="$2"
shift 2
/tmp/app/build/tools/poke backdrop &
read -ra options <<<"${UI_ARGS:-}"
env ${UI_ENV:-} /tmp/app/build/bin/mediaplayer -o ao=null "${options[@]}" ${film:+"${film}"} >/tmp/out/player.log 2>&1 &
player=$!
/tmp/app/build/tools/poke wait 2500 "$@"
kill "${player}" 2>/dev/null || true
wait "${player}" || true
