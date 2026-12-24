#!/usr/bin/env bash
# Installs the package built by scripts/dev.sh rpm on the Kinoite image, in a throwaway container, and checks
# that the program loads with the libraries of that version of Plasma. This is what CI runs. Needs the network.
# It does not play anything: that takes a GPU, and is in scripts/rpmtest.sh and scripts/fidelity.sh.
#
#   scripts/kinoite.sh
#
# KINOITE_IMAGE=<image> tests with another one, such as that of the next Fedora.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${KINOITE_IMAGE:-quay.io/fedora-ostree-desktops/kinoite:45}"

podman run --rm -i --tmpfs /tmp:rw,size=1g -v "${ROOT}/build/rpm/RPMS:/rpms:ro,z" "${IMAGE}" bash -s <<'INSIDE'
set -euo pipefail
. /etc/os-release && echo "${PRETTY_NAME}"
mapfile -t rpms < <(find /rpms -name '*.rpm' ! -name '*-debug*')
((${#rpms[@]} == 1)) || { echo "FAIL   expected one package, got ${#rpms[@]}: scripts/dev.sh rpm" >&2; exit 1; }
# Fedora servers fail now and then while they are being updated: retry the index download, not the tests.
for _ in 1 2 3; do dnf makecache >/tmp/log 2>&1 && break || sleep 20; done
dnf install -y --setopt=install_weak_deps=False "${rpms[@]}" >/tmp/log 2>&1 || { cat /tmp/log; exit 1; }
rpm -V mediaplayer
echo "ok     installs"

failed=0
while read -r file; do
  # A missing library, or a function that this version of Plasma no longer has. What the program finds in its
  # own folder, its libraries do too, but only from the program.
  if problems="$(LD_LIBRARY_PATH=/usr/lib64/mediaplayer ldd -r "${file}" 2>&1 | grep -E 'not found|undefined symbol')"; then
    printf 'FAIL   %s:\n%s\n' "${file}" "${problems}"
    failed=1
  else
    echo "ok     loads ${file}"
  fi
done < <(rpm -ql mediaplayer | grep -E '^/usr/bin/|\.so\.[0-9.]*$')

export HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/run QT_QPA_PLATFORM=offscreen LANGUAGE=es LANG=C.UTF-8
mkdir -p "${HOME}" && mkdir -pm 700 "${XDG_RUNTIME_DIR}"
check() { # check <what> <text> <command…>
  local what="$1" text="$2"
  shift 2
  if timeout 60 "$@" >/tmp/log 2>&1; [[ "$(cat /tmp/log)" == *"${text}"* ]]; then
    echo "ok     ${what}"
  else
    printf 'FAIL   %s:\n%s\n' "${what}" "$(cat /tmp/log)"
    failed=1
  fi
}
check "it starts" "mediaplayer 0." mediaplayer --version
check "in the language of the user" "Qué reproducir" mediaplayer --help
check "without Wayland it says what it needs" "This needs a Wayland session" mediaplayer
exit "${failed}"
INSIDE
