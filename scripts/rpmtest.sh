#!/usr/bin/env bash
# Checks the package built by scripts/dev.sh rpm without installing anything on this machine: contents,
# licences, dependencies and conflicts with the system, a real installation in a throwaway container, and that
# what is inside plays a film in an isolated session with the mpv it carries and the FFmpeg of the system.
#
#   scripts/rpmtest.sh <folder>
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$(mkdir -p "$1" && cd "$1" && pwd)"
IMAGE="localhost/mediaplayer-devcontainer:f45"
mapfile -t rpms < <(find "${ROOT}/build/rpm/RPMS" -name '*.rpm' ! -name '*-debug*')
failed=0
check() { # check <what> <expected> <actual>
  if [[ "$2" == "$3" ]]; then echo "ok     $1"; else printf 'FAIL   %s: expected "%s", got:\n%s\n' "$1" "$2" "$3" && failed=1; fi
}
check "one package" 1 "${#rpms[@]}"
in_container() { podman run --rm --network=none --userns=keep-id -v "${ROOT}:/workspace:z" -w /workspace "${IMAGE}" bash -c "$1"; }

payload="$(mktemp -d "${OUT}/root.XXXXXX")"
(cd "${payload}" && rpm2cpio "${rpms[0]}" | cpio -idm --quiet)
list() { (cd "$1" && find . ! -type d ! -path './lib/.build-id/*' ! -path './lib64/mediaplayer/*' | sort); }
in_container 'rm -rf build/stage && cmake --install build --prefix build/stage >/dev/null'
# The licences of what the package carries besides are only in it.
check "it has everything that gets installed" "$(printf '> ./share/licenses/mediaplayer/%s\n' libplacebo.txt mpv.txt rust-crates.txt)" \
  "$(diff <(list "${ROOT}/build/stage") <(list "${payload}/usr") | grep '^[<>]')"
check "its own mpv and libplacebo, and nothing else" "libmpv libplacebo" \
  "$(find "${payload}/usr/lib64/mediaplayer" -type f -printf '%f\n' | sed 's/\.so.*//' | sort | xargs)"
check "nobody else is offered them" "" "$(rpm -qp --nosignature --provides "${rpms[0]}" | grep '^lib' || true)"
check "the full path of the program" "Exec=/usr/bin/mediaplayer %U" "$(grep '^Exec=' "${payload}/usr/share/applications/mediaplayer.desktop")"
check "nothing from the build machine" "" "$(grep -rlE "/workspace|${HOME}" "${payload}" || true)"

# On a copy of the database of this machine. Not everything has these two; they are in Fedora, and
# scripts/kinoite.sh checks that they come by themselves.
fedora=(libluajit-5.1.so.2 libuchardet.so.0)
db="$(mktemp -d "${OUT}/rpmdb.XXXXXX")"
cp -rL "$(rpm --eval '%{_dbpath}')/." "${db}"
check "dependencies and conflicts with this system" "" \
  "$(LC_ALL=C rpm -U --replacepkgs --test --ignoresize --nosignature --dbpath "${db}" "${rpms[0]}" 2>&1 |
    grep -vF -e 'Failed dependencies' -e "${fedora[0]}" -e "${fedora[1]}" || true)"

# Real installation and removal. RPM requires a signature, and this one has none.
check "install and remove in a container" "" "$(podman run --rm --network=none -v "${ROOT}/build/rpm/RPMS:/rpms:ro,z" "${IMAGE}" bash -c '
  rpm -i --nodeps --nosignature $(ls /rpms/*/*.rpm | grep -v -e -debug) 2>&1
  rpm -V --nodeps mediaplayer
  rpm -e mediaplayer 2>&1
  find / -xdev \( -name mediaplayer -o -name "mediaplayer.*" \) -not -path "/proc/*" 2>/dev/null' || true)"

# In VP9, which the FFmpeg of Fedora has.
if compgen -G '/dev/dri/render*' >/dev/null; then
  mkdir -p "${OUT}/films"
  cp -a "${payload}/usr" "${OUT}/films/usr"
  in_container "tar -C /usr/lib64 -ch ${fedora[*]}" | tar -C "${OUT}/films/usr/lib64/mediaplayer" -x
  in_container 'ffmpeg -v error -f lavfi -i testsrc2=s=1280x720:r=24:d=5 -c:v libvpx-vp9 -deadline realtime -f webm -' >"${OUT}/films/film.webm"
  rm -f "${OUT}/session/frame.ppm"
  SANDBOX_FILMS="${OUT}/films" timeout 60 "${ROOT}/scripts/sandbox.sh" "${OUT}/session" /tmp/films/usr/bin/mediaplayer \
    -o ao=null --controls never --capture --to /tmp/out/frame.ppm /tmp/films/film.webm >"${OUT}/session.log" 2>&1 || true
  check "it plays with the libraries of this system" P6 "$(head -c 2 "${OUT}/session/frame.ppm" 2>/dev/null || cat "${OUT}/session.log")"
  rm -rf "${OUT}/films"
else
  echo "skip   it plays with the libraries of this system: there is no GPU"
fi
exit "${failed}"
