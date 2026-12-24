#!/usr/bin/env bash
# Ejecuta una orden en una sesión de KWin desechable, sin pantalla: ni ventanas, ni sonido, ni red, ni
# ajustes del usuario. Usa la GPU de verdad, así que valen las medidas y los colores que se dibujan.
#
#   scripts/sandbox.sh <carpeta de salida> <orden...>
#
# SANDBOX_SIZE=3840x2160 y SANDBOX_SCALE=1.7 cambian la pantalla; SANDBOX_FILMS, la carpeta que se ve en
# /tmp/films. Dentro, el repositorio está en /tmp/app (solo lectura) y la carpeta de salida en /tmp/out.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [[ "${1:-}" != "--inside" ]]; then
  OUT="$(mkdir -p "$1" && cd "$1" && pwd)"
  shift
  # KWin no arranca sin GPU; las de NVIDIA usan además sus propios nodos.
  gpu=()
  for device in /dev/dri /dev/nvidia*; do
    [[ -e "${device}" ]] && gpu+=(--dev-bind "${device}" "${device}")
  done
  films="$(cd "${SANDBOX_FILMS:-${ROOT}}" && pwd)"
  exec bwrap --ro-bind / / --dev /dev "${gpu[@]}" \
    --tmpfs /tmp --tmpfs /run/user --dir "/run/user/${UID}" \
    --tmpfs /var/home --dir /var/home/sandbox --unshare-pid --unshare-net --proc /proc --tmpfs /run/dbus \
    --ro-bind "${ROOT}" /tmp/app --ro-bind "${films}" /tmp/films --bind "${OUT}" /tmp/out \
    --unshare-ipc --die-with-parent --new-session \
    --clearenv --setenv PATH /usr/bin --setenv LANG "${LANG:-C.UTF-8}" \
    --setenv SANDBOX_SCALE "${SANDBOX_SCALE:-1}" --setenv SANDBOX_SIZE "${SANDBOX_SIZE:-1920x1080}" \
    --setenv HOME /var/home/sandbox --setenv XDG_RUNTIME_DIR "/run/user/${UID}" \
    --chdir /tmp/out /tmp/app/scripts/sandbox.sh --inside "$@"
fi
shift

# Las caídas de aquí dentro no deben llegar al gestor de fallos del escritorio real.
ulimit -c 0
export KDE_DEBUG=1
chmod 700 "${XDG_RUNTIME_DIR}"
export XDG_CURRENT_DESKTOP=KDE XDG_SESSION_TYPE=wayland KDE_FULL_SESSION=true KDE_SESSION_VERSION=6
export QT_FORCE_STDERR_LOGGING=1 WAYLAND_DISPLAY=wayland-sandbox QT_QPA_PLATFORM=wayland
DBUS_SESSION_BUS_ADDRESS="$(/tmp/app/build/tools/dbus-daemon --session --fork --print-address --address="unix:path=${XDG_RUNTIME_DIR}/bus")"
export DBUS_SESSION_BUS_ADDRESS

env -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM KWIN_SCREENSHOT_NO_PERMISSION_CHECKS=1 KWIN_WAYLAND_NO_PERMISSION_CHECKS=1 \
  kwin_wayland --virtual --width "${SANDBOX_SIZE%x*}" --height "${SANDBOX_SIZE#*x}" --no-lockscreen \
  --socket "${WAYLAND_DISPLAY}" >/tmp/out/kwin.log 2>&1 &
for _ in {1..100}; do
  [[ -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]] && break
  sleep 0.1
done
if [[ ! -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]]; then
  cat /tmp/out/kwin.log >&2
  exit 1
fi
if [[ "${SANDBOX_SCALE}" != 1 ]]; then
  KSCREEN_BACKEND_INPROCESS=1 kscreen-doctor "output.1.scale.${SANDBOX_SCALE}" >/dev/null 2>&1
fi
status=0
"$@" || status=$?
jobs -p | xargs -r kill 2>/dev/null || true
exit "${status}"
