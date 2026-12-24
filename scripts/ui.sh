#!/usr/bin/env bash
# Uses the player as a person would, in an isolated session: mouse, keyboard and screenshots.
#
#   scripts/ui.sh <output folder> [film] -- <actions of tools/poke…>
#
# The film is one of build/films (demo-film.sh makes the one in demo/). UI_ARGS are options of the program.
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
