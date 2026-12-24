#!/usr/bin/env bash
# Runs a command in a throwaway KWin session without a screen: no windows, no sound, no network and none of
# the user's settings. It uses the real GPU, so measurements and drawn colours are good.
#
#   scripts/sandbox.sh <output folder> <command...>
#
# SANDBOX_SIZE=3840x2160 and SANDBOX_SCALE=1.7 change the screen; SANDBOX_FILMS, the folder seen in
# /tmp/films. Inside, the repository is in /tmp/app (read only) and the output folder in /tmp/out. With
# SANDBOX_STRICT=1 KWin gives each program only what its .desktop file asks for, as in a real session.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [[ "${1:-}" != "--inside" ]]; then
  OUT="$(mkdir -p "$1" && cd "$1" && pwd)"
  shift
  # KWin does not start without a GPU; those of NVIDIA also use nodes of their own.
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
    --setenv SANDBOX_STRICT "${SANDBOX_STRICT:-0}" --setenv SANDBOX_SCALE "${SANDBOX_SCALE:-1}" --setenv SANDBOX_SIZE "${SANDBOX_SIZE:-1920x1080}" \
    --setenv HOME /var/home/sandbox --setenv XDG_RUNTIME_DIR "/run/user/${UID}" \
    --chdir /tmp/out /tmp/app/scripts/sandbox.sh --inside "$@"
fi
shift

# Crashes in here must not reach the crash handler of the real desktop.
ulimit -c 0
export KDE_DEBUG=1
chmod 700 "${XDG_RUNTIME_DIR}"
export XDG_CURRENT_DESKTOP=KDE XDG_SESSION_TYPE=wayland KDE_FULL_SESSION=true KDE_SESSION_VERSION=6
export QT_FORCE_STDERR_LOGGING=1 WAYLAND_DISPLAY=wayland-sandbox QT_QPA_PLATFORM=wayland
DBUS_SESSION_BUS_ADDRESS="$(/tmp/app/build/tools/dbus-daemon --session --fork --print-address --address="unix:path=${XDG_RUNTIME_DIR}/bus")"
export DBUS_SESSION_BUS_ADDRESS

if [[ "${SANDBOX_STRICT}" == 1 ]]; then
  mkdir -p "${HOME}/.local/share/applications"
  sed "s,^Exec=[^ ]*,Exec=/tmp/app/build/bin/mediaplayer," /tmp/app/build/mediaplayer.desktop \
    >"${HOME}/.local/share/applications/mediaplayer.desktop"
  printf '[Desktop Entry]\nType=Application\nName=poke\nExec=/tmp/app/build/tools/poke\nX-KDE-Wayland-Interfaces=%s\n' \
    org_kde_kwin_fake_input >"${HOME}/.local/share/applications/poke.desktop"
fi
env -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM KWIN_SCREENSHOT_NO_PERMISSION_CHECKS=1 \
  KWIN_WAYLAND_NO_PERMISSION_CHECKS="$((SANDBOX_STRICT == 1 ? 0 : 1))" \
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
