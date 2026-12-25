#!/usr/bin/env bash
# The licences of the libraries that go with the player, and what each was made from: they have to go with every
# copy. Used by "scripts/dev.sh install" inside the container; fails if there is a library without its licence.
#
#   scripts/licences.sh <folder of the libraries> <folder for the licences>
set -euo pipefail
# Nothing here may close a pipe before the end ("head", "grep -m1"): with pipefail that is an error, now and then.

libraries="$1" out="$2"
pinned() { sed -n "s/^ARG $1=//p" .devcontainer/Containerfile; }
mkdir -p "${out}"
for library in "${libraries}"/*.so*; do
  name="$(basename "${library}")"
  case "${name%%.so*}" in
    libmpv)      install -m 644 /src/mpv/LICENSE.GPL "${out}/mpv.txt" ;;
    libplacebo)  install -m 644 /src/libplacebo/LICENSE "${out}/libplacebo.txt" ;;
    libavcodec | libavfilter | libavformat | libavutil | libswresample | libswscale)
      install -m 644 /src/ffmpeg/COPYING.GPLv3 "${out}/ffmpeg.txt"
      install -m 644 /src/ffmpeg/LICENSE.md "${out}/ffmpeg-parts.md" ;;
    *)
      # Of Fedora, that puts each licence in the folder of its package.
      path="$(ldconfig -p | awk -v name="${name}" '$1 == name && !found++ { print $NF }')"
      package="$(rpm -qf --qf '%{NAME}' "${path}")"
      source="$(rpm -q --qf '%{SOURCERPM}' "${package}")"
      mapfile -t files < <(rpm -q --licensefiles "${package}" | sort -u)
      ((${#files[@]})) || { echo "No licence for ${name}, of ${package}" >&2; exit 1; }
      for file in "${files[@]}"; do install -m 644 "${file}" "${out}/${package}-$(basename "${file}")"; done
      echo "${name}: ${source}, of Fedora, without changes" >>"${out}/.fedora" ;;
  esac
done
{
  echo "Libraries that go with Merlon Media Player, and what they were made from."
  echo
  echo "FFmpeg $(pinned FFMPEG), without changes, from https://github.com/FFmpeg/FFmpeg"
  echo "  under the GPL version 3 or later (ffmpeg.txt, ffmpeg-parts.md), configured with:"
  strings "${libraries}"/libavutil.so.* | awk '/--prefix=/ && !found++ { print "  " $0 }'
  echo "mpv $(pinned MPV), from https://github.com/mpv-player/mpv"
  echo "  with patches/mpv of the player, under the GPL version 2 or later (mpv.txt)"
  echo "libplacebo $(pinned LIBPLACEBO), from https://code.videolan.org/videolan/libplacebo"
  echo "  with patches/libplacebo of the player, under the LGPL version 2.1 or later (libplacebo.txt)"
  cat "${out}/.fedora" 2>/dev/null || true
  echo
  echo "The patches, and the recipe that builds everything (.devcontainer/Containerfile and scripts/dev.sh), are in"
  echo "the source code of the player."
} >"${out}/LIBRARIES.txt"
rm -f "${out}/.fedora"
