#!/usr/bin/env bash
# Builds and tests inside the devcontainer (Podman, no network) and runs on the host.
# The container only sees this repository: no $HOME, no D-Bus, no Wayland.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="localhost/mediaplayer-devcontainer:f45"
BIN="${ROOT}/build/bin/mediaplayer"
NETWORK=none

in_container() {
  local tty=()
  [[ -t 0 && -t 1 ]] && tty=(-it)
  podman image exists "${IMAGE}" || build_image
  podman run --rm "${tty[@]}" \
    --network="${NETWORK}" --userns=keep-id --cap-drop=ALL \
    --security-opt=no-new-privileges:true \
    --tmpfs /tmp:rw,nosuid,nodev,size=1g -e HOME=/tmp/dev-home \
    -e CARGO_HOME=/workspace/build/cargo-home -e CARGO_TARGET_DIR=/workspace/build/cargo \
    -e PKG_CONFIG_PATH=/opt/mpv/lib/pkgconfig:/usr/lib/pkgconfig -e LD_LIBRARY_PATH=/opt/mpv/lib \
    -v "${ROOT}:/workspace:z" -w /workspace \
    "${IMAGE}" bash -c 'mkdir -p "$HOME" && exec "$@"' -- "$@"
}

build_image() {
  podman build -t "${IMAGE}" -f "${ROOT}/.devcontainer/Containerfile" "${ROOT}/.devcontainer"
}

# The Rust dependencies, with the versions of Cargo.lock. Nothing else here uses the network.
fetch() {
  mkdir -p "${ROOT}/build"
  if [[ "${1:-}" != "--force" && -e "${ROOT}/build/cargo-home/.fetched" && ! "${ROOT}/Cargo.lock" -nt "${ROOT}/build/cargo-home/.fetched" ]]; then
    return
  fi
  local locked=(--locked)
  [[ -e "${ROOT}/Cargo.lock" ]] || locked=()
  NETWORK=bridge in_container cargo fetch "${locked[@]}"
  touch "${ROOT}/build/cargo-home/.fetched"
}

build() {
  fetch
  in_container bash -c '
    set -e
    [[ -f build/build.ninja ]] || cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    ninja -C build
    # What uses the program as a person would in the tests.
    cargo build --release --locked --offline --quiet --package poke
    install -D build/cargo/release/poke build/tools/poke
    # sandbox.sh uses it on the host, which may not have it.
    [[ -e build/tools/dbus-daemon ]] || install -D /usr/bin/dbus-daemon build/tools/dbus-daemon'
  runtime
}

# mpv and FFmpeg are not those of the system: they go next to the program, with whatever the host lacks.
runtime() {
  local stamp="${ROOT}/build/runtime/.image" id
  id="$(podman image inspect --format '{{.Id}}' "${IMAGE}")"
  [[ "$(cat "${stamp}" 2>/dev/null)" != "${id}" ]] || return 0
  rm -rf "${ROOT}/build/runtime"
  in_container bash -c '
    mkdir -p build/runtime
    cp -L /opt/mpv/bin/mpv /opt/mpv/lib/libmpv.so.2 build/runtime/
    ldd /opt/mpv/bin/mpv /opt/mpv/lib/libmpv.so.2 | awk "/=> \\//{print \$3}" | sort -u > build/runtime/.libraries
    xargs -a build/runtime/.libraries cp -L -t build/runtime/'
  # What the host already has is used from there, except for what has to be exactly this.
  local library name
  while read -r library; do
    name="$(basename "${library}")"
    case "${name}" in
      libmpv.* | libplacebo.* | libav* | libsw* | libpostproc.*) ;;
      *) [[ ! -e "/usr/lib64/${name}" ]] || rm -f "${ROOT}/build/runtime/${name}" ;;
    esac
  done <"${ROOT}/build/runtime/.libraries"
  echo "${id}" >"${stamp}"
}

cmd="${1:-help}"
shift || true

case "${cmd}" in
  image) build_image ;;
  fetch) fetch --force ;;
  build) build ;;
  test)  fetch && in_container cargo test --offline --locked --release "$@" ;;
  lint)  fetch && in_container cargo clippy --offline --locked --release --all-targets -- -D warnings ;;
  format) in_container bash -c 'cargo fmt && clang-format -i src/*.cpp src/*.h' ;;
  run)   build && exec "${BIN}" "$@" ;;
  install|uninstall)
    # The container cannot see $HOME: it leaves the files in build/stage and they are copied from here.
    prefix="${1:-${HOME}/.local}"
    build
    in_container bash -c '
      rm -rf build/stage && cmake --install build --strip --prefix /workspace/build/stage >/dev/null
      mkdir -p build/stage/lib64/mediaplayer && cp build/runtime/*.so* build/stage/lib64/mediaplayer/'
    (cd "${ROOT}/build/stage" && find . ! -type d -printf '%P\n') | while read -r file; do
      if [[ "${cmd}" == install ]]; then
        # Out of the way first: writing over a library in use would bring down whoever has it open.
        rm -f "${prefix}/${file}"
        install -D -m "$(stat -c %a "${ROOT}/build/stage/${file}")" "${ROOT}/build/stage/${file}" "${prefix}/${file}"
      else
        rm -f "${prefix}/${file}"
      fi
      echo "${prefix}/${file}"
    done
    [[ "${cmd}" == install ]] || rmdir "${prefix}/lib64/mediaplayer" "${prefix}/share/licenses/mediaplayer" 2>/dev/null || true
    # KWin only lets a program stay on top if its .desktop file asks for it with its full path, which was not
    # known at build time.
    desktop="${prefix}/share/applications/mediaplayer.desktop"
    [[ "${cmd}" == uninstall ]] || sed -i "s,^Exec=[^ ]*,Exec=${prefix}/bin/mediaplayer," "${desktop}"
    ;;
  rpm)
    # Builds separately, from a copy of the files, and runs the tests. The result is in build/rpm/RPMS.
    fetch
    version="$(sed -n 's/^project(mediaplayer VERSION \([0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt")"
    commit() { sed -n "s/^ARG $1=//p" "${ROOT}/.devcontainer/Containerfile" | cut -c1-12; }
    top="${ROOT}/build/rpm"
    rm -rf "${top:?}" && mkdir -p "${top}/SOURCES"
    tar -C "${ROOT}" --owner=0 --group=0 --transform "s,^\.,mediaplayer-${version},S" \
      --exclude=./build --exclude=./.git --exclude=./.cache --exclude=./.claude --exclude='*.user' \
      --exclude=./compile_commands.json -czf "${top}/SOURCES/mediaplayer-${version}.tar.gz" .
    # mpv, libplacebo and the crates come from the image and from what fetch downloaded.
    in_container bash -c '
      set -e
      sources=/workspace/build/rpm/SOURCES
      for name in mpv libplacebo nv-codec-headers; do
        tar -C /src --owner=0 --group=0 --exclude=.git -czf "${sources}/${name}.tar.gz" "${name}"
      done
      cargo vendor --offline --locked --quiet /tmp/crates/vendor >/dev/null
      tar -C /tmp/crates --owner=0 --group=0 -czf "${sources}/mediaplayer-$1-crates.tar.gz" vendor' -- "${version}"
    in_container env -u CARGO_HOME -u CARGO_TARGET_DIR -u PKG_CONFIG_PATH -u LD_LIBRARY_PATH \
      rpmbuild -ba --define '_topdir /workspace/build/rpm' \
      --define "mpv_commit $(commit MPV)" --define "libplacebo_commit $(commit LIBPLACEBO)" packaging/mediaplayer.spec
    find "${top}/RPMS" "${top}/SRPMS" -name '*.rpm' ;;
  shell) in_container /bin/bash ;;
  exec)  in_container "$@" ;;
  *)
    cat <<EOF
Usage: scripts/dev.sh <command>
  image                   Build the devcontainer image (needs the network)
  fetch                   Download the Rust dependencies (needs the network)
  build                   Build in the container
  test [cargo args]       Run the tests of the engine
  lint | format           Clippy | formatting
  run [film]              Build and open the player on the host
  install [prefix]        Install the player for this user only (~/.local), with its own mpv and FFmpeg
  uninstall [prefix]      Remove what install put there
  rpm                     Build the RPM package in build/rpm
  shell | exec <cmd...>   A terminal or a command inside the container

To try things without touching the session, scripts/sandbox.sh.
EOF
    ;;
esac
