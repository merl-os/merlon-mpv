#!/usr/bin/env bash
# Checks what the player promises, without touching the session: that the values of the film get to the
# compositor untouched and that each frame is seen when it is due. It takes about a minute.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FILMS="${ROOT}/build/films"
OUT="${ROOT}/build/fidelity"
PLAYER=/tmp/app/build/bin/mediaplayer
export SANDBOX_FILMS="${FILMS}"

# The tags go inside the video: given only as options of FFmpeg they get lost, and PQ ends up as BT.1886.
if [[ ! -e "${FILMS}/.done" ]]; then
  mkdir -p "${FILMS}"
  "${ROOT}/scripts/dev.sh" exec bash -c '
    set -euo pipefail
    cd build/films
    pq="colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:max-cll=1000,400"
    pq+=":master-display=G(8500,39850)B(6550,2300)R(35400,14600)WP(15635,16450)L(10000000,1)"
    sdr="colorprim=bt709:transfer=bt709:colormatrix=bt709"
    x265=(-c:v libx265 -preset ultrafast -pix_fmt yuv420p10le)
    python3 -I ../../tests/chart.py draw 2020 0.7518 |
      ffmpeg -v error -y -f rawvideo -pix_fmt yuv420p10le -s 1920x1080 -r 24000/1001 -i - -vf loop=239:1 \
        "${x265[@]}" -x265-params "log-level=error:lossless=1:range=limited:${pq}" chart-pq.mkv
    python3 -I ../../tests/chart.py draw 709 1 |
      ffmpeg -v error -y -f rawvideo -pix_fmt yuv420p10le -s 1920x1080 -r 24000/1001 -i - -vf loop=239:1 \
        "${x265[@]}" -x265-params "log-level=error:lossless=1:range=limited:${sdr}" chart-sdr.mkv
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=3840x2160:r=24000/1001:d=30" \
      "${x265[@]}" -crf 30 -x265-params "log-level=error:${pq}" film-pq.mkv
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=30" \
      "${x265[@]}" -crf 24 -x265-params "log-level=error:${sdr}" film-sdr.mkv
    for film in *-pq.mkv; do
      [[ "$(ffprobe -v error -show_entries stream=color_transfer,color_primaries -of csv=p=0 "${film}")" == smpte2084,bt2020 ]]
    done
    touch .done'
fi

failed=0
report() { if "$@"; then echo "  good"; else echo "  BAD"; failed=1; fi; }
play() { # output folder, options...
  local out="${OUT}/$1"
  shift
  rm -rf "${out}"
  timeout 60 "${ROOT}/scripts/sandbox.sh" "${out}" "${PLAYER}" --fullscreen -o ao=null "$@" >"${out}.log" 2>&1 || true
}
mkdir -p "${OUT}"

export SANDBOX_SIZE=3840x2160 SANDBOX_SCALE=1.7
echo "HDR on a screen that can do it all: the values do not change"
play chart --controls never -o pretend-peak=1000 --capture --to /tmp/out/chart.ppm /tmp/films/chart-pq.mkv
report python3 -I "${ROOT}/tests/chart.py" check 2020 0.7518 "${OUT}/chart/chart.ppm"

echo "SDR: the values do not change"
play chart-sdr --controls never --capture --to /tmp/out/chart.ppm /tmp/films/chart-sdr.mkv
report python3 -I "${ROOT}/tests/chart.py" check 709 1 "${OUT}/chart-sdr/chart.ppm"

for controls in never always; do
  echo "Cadence in 4K, controls: ${controls}"
  play "cadence-${controls}" --controls "${controls}" --measure 10 --to /tmp/out/report.json /tmp/films/film-pq.mkv
  report python3 -I "${ROOT}/tests/chart.py" cadence "${OUT}/cadence-${controls}/report.json"
done
exit "${failed}"
