#!/usr/bin/env bash
# The licences of the Rust crates that end up inside the program: each one asks to go with every copy.
#
#   packaging/crate-licenses.sh <folder of cargo vendor> > rust-crates.txt
set -euo pipefail

vendor="$1"
# Without what is only used while building.
cargo tree --offline --locked --package engine --edges normal --prefix none --format '{p}|{l}' |
  sed 's/ (\*)$//; s/ (proc-macro)//' | sort -u | while IFS='|' read -r crate license; do
  name="${crate%% v*}"
  version="${crate##* v}"
  [[ "${name}" != engine ]] || continue
  folder=""
  for candidate in "${vendor}/${name}-${version}" "${vendor}/${name}"; do
    if grep -qs "^version = \"${version}\"" "${candidate}/Cargo.toml"; then
      folder="${candidate}"
      break
    fi
  done
  [[ -n "${folder}" ]] || { echo "Not in ${vendor}: ${crate}" >&2; exit 1; }
  printf '%s\n%s %s — %s\n%s\n\n' "$(printf '=%.0s' {1..80})" "${name}" "${version}" "${license}" "$(printf '=%.0s' {1..80})"
  find "${folder}" -maxdepth 1 -type f \( -iname 'LICEN*' -o -iname 'COPYING*' \) -print0 | sort -z | xargs -0r cat
  echo
done
