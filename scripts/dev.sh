#!/usr/bin/env bash
# Compila y prueba dentro del devcontainer (Podman, sin red) y ejecuta en el host.
# El contenedor solo ve este repositorio: ni $HOME, ni D-Bus, ni Wayland.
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

# Las dependencias de Rust, con las versiones de Cargo.lock. Es lo único que usa la red.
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
    # Lo que usa el programa como una persona en las pruebas.
    cargo build --release --locked --offline --quiet --package poke
    install -D build/cargo/release/poke build/tools/poke
    # sandbox.sh lo usa en el host, que puede no tenerlo.
    [[ -e build/tools/dbus-daemon ]] || install -D /usr/bin/dbus-daemon build/tools/dbus-daemon'
  runtime
}

# mpv y FFmpeg no son los del sistema: van al lado del programa, con lo que el host no tenga.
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
  # Lo que el host ya tiene se usa de allí, menos lo que tiene que ser justo esto.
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
  shell) in_container /bin/bash ;;
  exec)  in_container "$@" ;;
  *)
    cat <<EOF
Uso: scripts/dev.sh <orden>
  image                   Construye la imagen del devcontainer (necesita red)
  fetch                   Descarga las dependencias de Rust (necesita red)
  build                   Compila en el contenedor
  test [args de cargo]    Pasa las pruebas del motor
  lint | format           Clippy | formato
  run [archivo]           Compila y abre el reproductor en el host
  shell | exec <cmd...>   Terminal u orden dentro del contenedor

Para probar sin tocar la sesión, scripts/sandbox.sh.
EOF
    ;;
esac
