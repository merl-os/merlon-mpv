#!/usr/bin/env bash
# Only for .github/workflows/updates.yml: turns what scripts/update.sh found, already built and tested, into a pull
# request with a package to try. There is only one at a time, which is brought up to date.
#
#   scripts/propose.sh <folder of the changes> <folder of the packages>
#
# With DRY_RUN=1 it commits in the current folder, but only tells what it would do outside it.
set -euo pipefail

changes="$1" packages="$2"
base="$(git rev-parse --abbrev-ref HEAD)"
bot="github-actions[bot]"
outside() { if [[ -n "${DRY_RUN:-}" ]]; then echo "would run: $*"; else "$@"; fi; }

# Nothing but the versions can change.
while read -r file; do
  case "${file}" in
    .devcontainer/Containerfile | packaging/mediaplayer.spec | patches/mpv/README.md | patches/libplacebo/README.md) ;;
    *) echo "It should not change ${file}" >&2; exit 1 ;;
  esac
done < <(git apply --numstat "${changes}/changes.patch" | cut -f3)

git switch -q -c "${BRANCH}"
git apply --index "${changes}/changes.patch"
if git rev-parse -q --verify "origin/${BRANCH}" >/dev/null; then
  if git log --format=%an "origin/${base}..origin/${BRANCH}" | grep -vxF "${bot}"; then
    echo "::error::Somebody has worked on ${BRANCH}: it is left as it is"
    exit 1
  fi
  if git diff --cached --quiet "origin/${BRANCH}" && [[ -n "$(gh pr list --head "${BRANCH}" --state open --json number --jq '.[].number')" ]]; then
    echo "The pull request is already up to date."
    exit 0
  fi
fi

names="$(sed -E 's/^\| ([^ ]+) .*/\1/' "${changes}/notes.md" | paste -sd, | sed 's/,/, /g; s/\(.*\), /\1 and /')"
title="Update ${names}"
git -c user.name="${bot}" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" commit -q -m "${title}"
outside git push -q --force-with-lease origin "${BRANCH}"

release="${GITHUB_SERVER_URL}/${GITHUB_REPOSITORY}/releases/tag/${RELEASE}"
body="${RUNNER_TEMP:-/tmp}/body.md"
{
  echo "| | Now | New | |"
  echo "| --- | --- | --- | --- |"
  cat "${changes}/notes.md"
  echo
  if [[ -s "${changes}/held.md" ]]; then
    echo "Not included, because our patches have to be adapted first:"
    echo
    cat "${changes}/held.md"
    echo
  fi
  echo "The patches fit. It builds, passes the tests, and the package installs and starts on Kinoite:"
  echo "[the run](${GITHUB_SERVER_URL}/${GITHUB_REPOSITORY}/actions/runs/${GITHUB_RUN_ID})."
  echo
  echo "**[Package to try](${release})**, with its source code. It uses the FFmpeg of the system: a new FFmpeg only"
  echo "gets into what \`scripts/dev.sh install\` builds."
  echo
  echo "Still to be done, on a computer with a graphics card, which GitHub does not have:"
  echo
  echo "- [ ] \`scripts/dev.sh image && scripts/dev.sh build\`"
  echo "- [ ] \`scripts/fidelity.sh\`: values and cadence"
  echo "- [ ] \`scripts/codecs.sh\`: formats and memory"
} >"${body}"
[[ -z "${DRY_RUN:-}" ]] || cat "${body}"

outside gh release delete "${RELEASE}" --cleanup-tag --yes 2>/dev/null || true
outside gh release create "${RELEASE}" --prerelease --target "$(git rev-parse HEAD)" --title "To try: ${title}" \
  --notes "Built by itself from the pull request of ${BRANCH}, to try it before merging. It is not a version of the player." \
  "${packages}"/*.rpm

number="$(gh pr list --head "${BRANCH}" --state open --json number --jq '.[].number')"
if [[ -n "${number}" ]]; then
  outside gh pr edit "${number}" --title "${title}" --body-file "${body}"
else
  outside gh pr create --base "${base}" --head "${BRANCH}" --title "${title}" --body-file "${body}"
fi
