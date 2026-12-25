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
    -e PKG_CONFIG_PATH=/workspace/build/mpv-install/lib/pkgconfig:/opt/mpv/lib/pkgconfig:/usr/lib/pkgconfig \
    -e LD_LIBRARY_PATH=/workspace/build/mpv-install/lib:/opt/mpv/lib \
    -v "${ROOT}:/workspace:z" -w /workspace \
    "${IMAGE}" bash -c 'mkdir -p "$HOME" && exec "$@"' -- "$@"
}

build_image() {
  podman build -t "${IMAGE}" -f "${ROOT}/.devcontainer/Containerfile" "${ROOT}"
}

patches_hash() {
  { echo "mpv-vk-v2"; sha256sum "${ROOT}"/patches/mpv/*.patch; } | sha256sum | awk '{print $1}'
}

# Builds our patched libmpv (vo=gpu-next over Vulkan + Wayland subsurface embed API) from /src/mpv.
build_mpv() {
  local hash stamp="${ROOT}/build/mpv-install/.stamp"
  hash="$(patches_hash)"
  if [[ -f "${stamp}" && "$(cat "${stamp}")" == "${hash}" && -e "${ROOT}/build/mpv-install/lib/libmpv.so.2" ]]; then
    return 0
  fi
  in_container bash -c '
    set -euo pipefail
    rm -rf build/mpv-src build/mpv-build build/mpv-install
    mkdir -p build/mpv-src
    tar -C /src/mpv --exclude=.git -cf - . | tar -C build/mpv-src -xf -
    for p in patches/mpv/*.patch; do
      patch -d build/mpv-src -p1 --silent < "${p}"
    done
    meson setup build/mpv-build build/mpv-src \
      --prefix=/workspace/build/mpv-install --libdir=lib --buildtype=release -Db_ndebug=false \
      -Dlibmpv=true -Dcplayer=true -Dgl=disabled -Degl-wayland=disabled -Dvulkan=enabled -Dwayland=enabled \
      -Dx11=disabled -Dlibavdevice=disabled -Ddvbin=disabled -Dcuda-hwaccel=enabled -Dcuda-interop=enabled \
      -Dpipewire=enabled -Dmanpage-build=disabled
    meson install -C build/mpv-build >/dev/null
  '
  echo "${hash}" >"${stamp}"
}

build() {
  build_mpv
  in_container bash -c '
    set -e
    [[ -f build/build.ninja ]] || cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    ninja -C build
    # sandbox.sh uses it on the host, which may not have it.
    [[ -e build/tools/dbus-daemon ]] || install -D /usr/bin/dbus-daemon build/tools/dbus-daemon'
  runtime
}

# mpv and FFmpeg are not those of the system: they go next to the program, with whatever the host lacks.
runtime() {
  local stamp="${ROOT}/build/runtime/.image" id
  id="$(podman image inspect --format '{{.Id}}' "${IMAGE}"):$(patches_hash):v2"
  [[ "$(cat "${stamp}" 2>/dev/null)" != "${id}" ]] || return 0
  rm -rf "${ROOT}/build/runtime"
  in_container bash -c '
    mkdir -p build/runtime
    cp -L build/mpv-install/bin/mpv build/mpv-install/lib/libmpv.so.2 build/runtime/
    ldd build/mpv-install/lib/libmpv.so.2 | awk "/=> \\//{print \$3}" | sort -u > build/runtime/.libraries
    xargs -a build/runtime/.libraries cp -L -t build/runtime/
    strip --strip-unneeded build/runtime/libmpv.so.2 build/runtime/libplacebo.so.420 build/runtime/mpv 2>/dev/null || true'
  # What the host already has (including /usr/lib64/{samba,pulseaudio,pipewire-0.3/jack}) is used from there,
  # except for our private libmpv, libplacebo.so.420, and container FFmpeg (which adds H.264/HEVC).
  local library name
  while read -r library; do
    name="$(basename "${library}")"
    case "${name}" in
      libmpv.* | libplacebo.so.420 | libavcodec.* | libavformat.* | libavfilter.* | libavutil.* | libswresample.* | libswscale.*) ;;
      *)
        if [[ -e "/usr/lib64/${name}" ]] || [[ -n "$(find /usr/lib64 -maxdepth 3 -name "${name}" -print -quit 2>/dev/null)" ]]; then
          rm -f "${ROOT}/build/runtime/${name}"
        fi
        ;;
    esac
  done <"${ROOT}/build/runtime/.libraries"
  echo "${id}" >"${stamp}"
}

cmd="${1:-help}"
shift || true

case "${cmd}" in
  image) build_image ;;
  build) build ;;
  test)  build && in_container ctest --test-dir build --output-on-failure "$@" ;;
  lint)  in_container bash -c 'clang-format --dry-run --Werror src/*.cpp src/*.h src/engine/*.cpp src/engine/*.h tests/*.cpp tools/poke/*.cpp' ;;
  format) in_container bash -c 'clang-format -i src/*.cpp src/*.h src/engine/*.cpp src/engine/*.h tests/*.cpp tools/poke/*.cpp' ;;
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
    if [[ "${cmd}" == install && -d "${prefix}/lib64/mediaplayer" ]]; then
      # Remove stale libraries from previous installs that are no longer bundled.
      for old in "${prefix}/lib64/mediaplayer"/*; do
        [[ -e "${old}" ]] || continue
        [[ -e "${ROOT}/build/stage/lib64/mediaplayer/$(basename "${old}")" ]] || rm -f "${old}"
      done
    fi
    [[ "${cmd}" == install ]] || rmdir "${prefix}/lib64/mediaplayer" "${prefix}/share/licenses/mediaplayer" 2>/dev/null || true
    # KWin only lets a program stay on top if its .desktop file asks for it with its full path, which was not
    # known at build time.
    desktop="${prefix}/share/applications/mediaplayer.desktop"
    [[ "${cmd}" == uninstall ]] || sed -i "s,^Exec=[^ ]*,Exec=${prefix}/bin/mediaplayer," "${desktop}"
    ;;
  rpm)
    # Builds separately, from a copy of the files, and runs the tests. The result is in build/rpm/RPMS.
    version="$(sed -n 's/^project(mediaplayer VERSION \([0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt")"
    commit() { sed -n "s/^ARG $1=//p" "${ROOT}/.devcontainer/Containerfile" | cut -c1-12; }
    top="${ROOT}/build/rpm"
    rm -rf "${top:?}" && mkdir -p "${top}/SOURCES"
    tar -C "${ROOT}" --owner=0 --group=0 --transform "s,^\.,mediaplayer-${version},S" \
      --exclude=./build --exclude=./.git --exclude=./.cache --exclude=./.claude --exclude='*.user' \
      --exclude=./compile_commands.json -czf "${top}/SOURCES/mediaplayer-${version}.tar.gz" .
    # mpv, libplacebo and nv-codec-headers come from the image; patches/mpv/*.patch is inside Source0.
    in_container bash -c '
      set -e
      sources=/workspace/build/rpm/SOURCES
      for name in mpv libplacebo nv-codec-headers; do
        tar -C /src --owner=0 --group=0 --exclude=.git -czf "${sources}/${name}.tar.gz" "${name}"
      done'
    in_container env -u PKG_CONFIG_PATH -u LD_LIBRARY_PATH \
      rpmbuild -ba --define '_topdir /workspace/build/rpm' \
      --define "mpv_commit $(commit MPV)" --define "libplacebo_commit $(commit LIBPLACEBO)" packaging/mediaplayer.spec
    find "${top}/RPMS" "${top}/SRPMS" -name '*.rpm' ;;
  shell) in_container /bin/bash ;;
  exec)  in_container "$@" ;;
  *)
    cat <<EOF
Usage: scripts/dev.sh <command>
  image                   Build the devcontainer image (needs the network)
  build                   Build patched mpv and the player in the container
  test [ctest args]       Run the unit and translation tests
  lint | format           Check or apply clang-format style
  run [film]              Build and open the player on the host
  install [prefix]        Install the player for this user only (~/.local), with its own mpv and FFmpeg
  uninstall [prefix]      Remove what install put there
  rpm                     Build the RPM package in build/rpm
  shell | exec <cmd...>   A terminal or a command inside the container

To try things without touching the session, scripts/sandbox.sh.
EOF
    ;;
esac
