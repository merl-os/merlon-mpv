#!/usr/bin/env bash
# Looks for new versions of what the player is built with and carries (mpv, libplacebo, FFmpeg and the headers of
# NVIDIA), and moves to them: the recipe of the image, the package and the notes of the patches. It needs the network,
# and neither builds nor commits anything. What comes from Fedora is always the latest there is, without asking.
#
#   scripts/update.sh
#
# In build/update leaves notes.md, what has changed, and held.md, the versions that patches/ does not fit, which are
# left as they were: that is for a person.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RECIPE="${ROOT}/.devcontainer/Containerfile"
OUT="${ROOT}/build/update"
rm -rf "${OUT}" && mkdir -p "${OUT}"
: >"${OUT}/notes.md"
: >"${OUT}/held.md"

pinned() { sed -n "s/^ARG $1=//p" "${RECIPE}"; }
# Only releases: neither release candidates nor developments.
last_tag() { git ls-remote --tags --refs "$1" | sed 's,.*/,,' | grep -E "$2" | sort -V | tail -1; }
move() { sed -i "s/^ARG $1=.*/ARG $1=$2/" "${RECIPE}"; }

# Those that are built from a tag, without patches.
tagged() { # name, ARG, address, what its tags are like
  local old new
  old="$(pinned "$2")"
  new="$(last_tag "$3" "$4")"
  [[ -n "${new}" ]] || { echo "No versions of $1 in $3" >&2; exit 1; }
  if [[ "${old}" == "${new}" || "$(printf '%s\n' "${old}" "${new}" | sort -V | tail -1)" == "${old}" ]]; then
    echo "$1: ${old} is the last one"
    return
  fi
  move "$2" "${new}"
  echo "$1: ${old} -> ${new}"
  echo "| $1 | ${old} | [${new}](${3%.git}/releases/tag/${new}) | [Changes](${3%.git}/compare/${old}...${new}) |" >>"${OUT}/notes.md"
}

# Those with patches, that are built from a commit: often one between two versions. The last version is newer if it
# comes from that commit, or if the commit is that of an older one.
patched() { # name, ARG, address, what its tags are like, the part of the address before "compare"
  local old new commit at="${OUT}/$1" version patch
  old="$(pinned "$2")"
  new="$(last_tag "$3" "$4")"
  [[ -n "${new}" ]] || { echo "No versions of $1 in $3" >&2; exit 1; }
  git clone -q --filter=blob:none --no-checkout "$3" "${at}"
  commit="$(git -C "${at}" rev-parse "${new}^{commit}")"
  version="$(git -C "${at}" tag --points-at "${old}" | grep -E "$4" | sort -V | tail -1 || true)"
  if [[ "${commit}" == "${old}" ]] || { [[ -z "${version}" ]] && ! git -C "${at}" merge-base --is-ancestor "${old}" "${commit}"; }; then
    echo "$1: ${version:-${old:0:12}} is not older than ${new}"
    return
  fi
  git -C "${at}" checkout -q "${commit}"
  for patch in "${ROOT}/patches/$1"/*.patch; do
    if ! git -C "${at}" apply --index "${patch}"; then
      echo "$1: ${new} is out, but ${patch##*/} does not fit"
      echo "- **$1 ${new}** is out, but \`patches/$1/${patch##*/}\` does not fit it." >>"${OUT}/held.md"
      return
    fi
  done
  move "$2" "${commit}"
  sed -i "s/${old}/${commit}/g" "${ROOT}"/patches/*/README.md
  [[ "$1" != mpv ]] || sed -i -E "s/^(%global mpv_version )[0-9.]+/\1${new#v}/" "${ROOT}/packaging/mediaplayer.spec"
  echo "$1: ${version:-${old:0:12}} -> ${new}"
  echo "| $1 | ${version:-\`${old:0:12}\`} | ${new} | [Changes]($5compare/${old}...${new}) |" >>"${OUT}/notes.md"
}

patched libplacebo LIBPLACEBO https://code.videolan.org/videolan/libplacebo.git '^v[0-9]+(\.[0-9]+)+$' https://code.videolan.org/videolan/libplacebo/-/
patched mpv MPV https://github.com/mpv-player/mpv.git '^v[0-9]+(\.[0-9]+)+$' https://github.com/mpv-player/mpv/
tagged FFmpeg FFMPEG https://github.com/FFmpeg/FFmpeg.git '^n[0-9]+(\.[0-9]+)+$'
tagged nv-codec-headers NVCODEC https://github.com/FFmpeg/nv-codec-headers.git '^n[0-9]+(\.[0-9]+)+$'
rm -rf "${OUT}/mpv" "${OUT}/libplacebo"
