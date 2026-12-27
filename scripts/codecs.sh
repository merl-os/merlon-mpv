#!/usr/bin/env bash
# Tests playback, colour handling (HDR10 PQ, HLG, SDR BT.709/BT.601), hardware/software fallback,
# aspect ratio/rotation, and FFmpeg thumbnails across a matrix of real codecs and containers in an
# isolated KWin Wayland session (never touches the user's display settings).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FILMS="${ROOT}/build/films/codecs"
OUT="${ROOT}/build/codecs"
export SANDBOX_FILMS="${FILMS}"
export SANDBOX_SIZE=1920x1080
export SANDBOX_SCALE=1

if [[ ! -e "${FILMS}/.done-v2" ]]; then
  mkdir -p "${FILMS}"
  "${ROOT}/scripts/dev.sh" exec bash -c '
    set -euo pipefail
    cd build/films/codecs
    pq_x265="colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:max-cll=1000,400"
    pq_x265+=":master-display=G(8500,39850)B(6550,2300)R(35400,14600)WP(15635,16450)L(10000000,1)"
    hlg_x265="colorprim=bt2020:transfer=arib-std-b67:colormatrix=bt2020nc"
    sdr_x265="colorprim=bt709:transfer=bt709:colormatrix=bt709"

    # 1. H.264 8-bit SDR BT.709 (MP4 + AAC)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=8,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libx264 -preset ultrafast -pix_fmt yuv420p \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a aac -b:a 128k h264-sdr-8bit.mp4

    # 2. H.264 10-bit High 10 SDR BT.709 (MKV + FLAC + ASS subtitle)
    cat > sub.ass << "ASS"
[Script Info]
ScriptType: v4.00+
PlayResX: 1920
PlayResY: 1080
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Noto Sans,48,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,0,0,0,0,100,100,0,0,1,2,1,2,20,20,30,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:08.00,Default,,0,0,0,,Codec test subtitle
ASS
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=8,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" -i sub.ass \
      -c:v libx264 -preset ultrafast -pix_fmt yuv420p10le \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a flac -c:s ass h264-sdr-10bit.mkv
    rm -f sub.ass

    # 3. HEVC 8-bit SDR BT.709 (MKV + AC-3 5.1)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=8" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libx265 -preset ultrafast -pix_fmt yuv420p -x265-params "log-level=error:${sdr_x265}" \
      -c:a ac3 -ac 6 -b:a 384k hevc-sdr-8bit.mkv

    # 4. HEVC 10-bit HDR10 PQ BT.2020 (MKV + E-AC-3, lossless chart for exact 10-bit check)
    python3 -I ../../../tests/chart.py draw 2020 0.7518 |
      ffmpeg -v error -y -f rawvideo -pix_fmt yuv420p10le -s 1920x1080 -r 24000/1001 -i - \
      -f lavfi -i "sine=f=440:r=48000:d=8" -vf loop=191:1 -shortest \
      -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le \
      -x265-params "log-level=error:lossless=1:range=limited:${pq_x265}" \
      -c:a eac3 -ac 6 -b:a 384k hevc-hdr10-pq.mkv

    # 5. HEVC 10-bit HLG BT.2020 (MKV + AAC)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=25:d=8" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le -x265-params "log-level=error:${hlg_x265}" \
      -c:a aac -b:a 128k hevc-hlg-10bit.mkv

    # 6. VP9 8-bit SDR BT.709 (WebM + Opus)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1280x720:r=30:d=8,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -pix_fmt yuv420p \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a libopus -b:a 96k vp9-sdr-8bit.webm

    # 7. VP9 Profile 2 10-bit HDR PQ BT.2020 (WebM + Opus)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=8,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libvpx-vp9 -profile:v 2 -deadline realtime -cpu-used 8 -pix_fmt yuv420p10le \
      -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -color_range tv \
      -c:a libopus -b:a 96k vp9-hdr-10bit.webm

    # 8. AV1 8-bit SDR BT.709 (MP4 + Opus, SVT-AV1)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1280x720:r=24000/1001:d=8,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libsvtav1 -preset 10 -pix_fmt yuv420p \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a libopus -b:a 96k av1-sdr-8bit.mp4

    # 9. AV1 10-bit HDR10 PQ BT.2020 (MKV + Opus, SVT-AV1)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=24000/1001:d=8,setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libsvtav1 -preset 10 -pix_fmt yuv420p10le \
      -svtav1-params "color-primaries=9:transfer-characteristics=16:matrix-coefficients=9:content-light=1000,400:mastering-display=G(0.17,0.797)B(0.131,0.046)R(0.708,0.292)WP(0.3127,0.329)L(1000,0.0001)" \
      -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -color_range tv \
      -c:a libopus -b:a 96k av1-hdr10-10bit.mkv

    # 10. MPEG-2 SD PAL 576p Anamorphic 16:9 BT.601 (MKV + AC-3)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=720x576:r=25:d=8,setsar=64/45,setparams=color_primaries=bt470bg:color_trc=bt709:colorspace=bt470bg:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v mpeg2video -q:v 4 -pix_fmt yuv420p \
      -color_primaries bt470bg -color_trc bt709 -colorspace bt470bg \
      -c:a ac3 -b:a 192k mpeg2-pal-bt601.mkv

    # 11. H.264 8-bit SDR Portrait rotated 90 degrees (MP4 + AAC)
    ffmpeg -v error -y -noautorotate -display_rotation 90 -f lavfi -i "testsrc2=s=1280x720:r=30:d=8,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libx264 -preset ultrafast -pix_fmt yuv420p \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a aac -b:a 128k h264-portrait-rot90.mp4

    # 12. H.264 1080i interlaced SDR BT.709 (MKV + AC-3)
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=1920x1080:r=50:d=8,tinterlace=interleave_top,setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv" \
      -f lavfi -i "sine=f=440:r=48000:d=8" \
      -c:v libx264 -preset ultrafast -flags +ildct+ilme -pix_fmt yuv420p \
      -color_primaries bt709 -color_trc bt709 -colorspace bt709 \
      -c:a ac3 -b:a 192k h264-interlaced-1080i.mkv

    # Verify critical HDR and rotation tags made it into the bitstreams/containers.
    [[ "$(ffprobe -v error -select_streams v:0 -show_entries stream=color_transfer,color_primaries -of csv=p=0 hevc-hdr10-pq.mkv)" == smpte2084,bt2020 ]]
    [[ "$(ffprobe -v error -select_streams v:0 -show_entries stream=color_transfer,color_primaries -of csv=p=0 hevc-hlg-10bit.mkv)" == arib-std-b67,bt2020 ]]
    [[ "$(ffprobe -v error -select_streams v:0 -show_entries stream=color_transfer,color_primaries -of csv=p=0 vp9-hdr-10bit.webm)" == smpte2084,bt2020 ]]
    [[ "$(ffprobe -v error -select_streams v:0 -show_entries stream=color_transfer,color_primaries -of csv=p=0 av1-hdr10-10bit.mkv)" == smpte2084,bt2020 ]]
    ffprobe -v error -select_streams v:0 -show_entries stream_side_data=rotation -of csv=p=0 h264-portrait-rot90.mp4 | grep -q "90"
    touch .done-v2'
fi

failed=0
mkdir -p "${OUT}"
cp "${ROOT}/tests/dolby-vision-7.mkv" "${FILMS}/"

# Runs a single sandboxed session that measures playback (report.json), captures a 10-bit PPM frame,
# and verifies that the FFmpeg thumbnailer generated a valid cover JPEG.
check_case() {
  local name="$1" film="$2" frame_kind="$3" exp_trc="$4" exp_prim="$5" exp_out_trc="$6" exp_hdr="$7" thumb_orient="$8"
  shift 8
  local dir="${OUT}/${name}"
  rm -rf "${dir}"
  echo "=== ${name} (${film}) ==="
  timeout 60 "${ROOT}/scripts/sandbox.sh" "${dir}" bash -c '
    set -euo pipefail
    film="$1"; shift
    rm -f /var/home/sandbox/.cache/mediaplayer/faces/*.jpg
    timeout 20 /tmp/app/build/bin/mediaplayer --fullscreen --controls never -o ao=null "$@" --capture --to /tmp/out/frame.ppm "/tmp/films/${film}" >/tmp/out/capture.log 2>&1 || true
    timeout 20 /tmp/app/build/bin/mediaplayer --fullscreen --controls never -o ao=null "$@" --measure 1.5 --to /tmp/out/report.json "/tmp/films/${film}" >/tmp/out/measure.log 2>&1 || true
    cp /var/home/sandbox/.cache/mediaplayer/faces/*.jpg /tmp/out/thumb.jpg 2>/dev/null || true
  ' -- "${film}" "$@" >"${dir}.log" 2>&1 || true

  local ok=1
  if [[ "${frame_kind}" == "chart-pq" ]]; then
    python3 -I "${ROOT}/tests/chart.py" check 2020 0.7518 "${dir}/frame.ppm" || ok=0
  else
    python3 -I "${ROOT}/tests/codecs.py" frame "${dir}/frame.ppm" "${frame_kind}" || ok=0
  fi
  python3 -I "${ROOT}/tests/codecs.py" report "${dir}/report.json" "${exp_trc}" "${exp_prim}" "${exp_out_trc}" "${exp_hdr}" || ok=0
  if [[ "${thumb_orient}" != "skip" ]]; then
    python3 -I "${ROOT}/tests/codecs.py" thumb "${dir}/thumb.jpg" "${thumb_orient}" || ok=0
  fi

  if [[ "${ok}" == 1 ]]; then
    echo "  good"
  else
    echo "  BAD"
    cat "${dir}/capture.log" "${dir}/measure.log" 2>/dev/null | head -n 20 || true
    failed=1
  fi
}

# SDR codecs
check_case h264-sdr-8bit      h264-sdr-8bit.mp4       bars-sdr   bt.1886 bt.709  bt.1886  sdr landscape
check_case h264-sdr-10bit     h264-sdr-10bit.mkv      bars-sdr   bt.1886 bt.709  bt.1886  sdr landscape
check_case hevc-sdr-8bit      hevc-sdr-8bit.mkv       bars-sdr   bt.1886 bt.709  bt.1886  sdr landscape
check_case vp9-sdr-8bit       vp9-sdr-8bit.webm       bars-sdr   bt.1886 bt.709  bt.1886  sdr landscape
check_case av1-sdr-8bit       av1-sdr-8bit.mp4        bars-sdr   bt.1886 bt.709  bt.1886  sdr landscape
check_case mpeg2-pal-bt601    mpeg2-pal-bt601.mkv     anamorphic bt.1886 bt.601-625 bt.1886 sdr wide
check_case h264-portrait      h264-portrait-rot90.mp4 portrait   bt.1886 bt.709  bt.1886  sdr portrait
check_case h264-interlaced    h264-interlaced-1080i.mkv bars-sdr bt.1886 bt.709  bt.1886  sdr landscape -o deinterlace=yes

# HDR10 PQ codecs: both HDR passthrough (pretend-peak=1000) and HDR->SDR tone-mapping
check_case hevc-hdr10-hdr     hevc-hdr10-pq.mkv       chart-pq   pq      bt.2020 pq       hdr landscape -o pretend-peak=1000
check_case hevc-hdr10-sdr     hevc-hdr10-pq.mkv       bars-sdr   pq      bt.2020 gamma2.2 sdr skip
check_case vp9-hdr-hdr        vp9-hdr-10bit.webm      bars-hdr   pq      bt.2020 pq       hdr landscape -o pretend-peak=1000
check_case vp9-hdr-sdr        vp9-hdr-10bit.webm      bars-sdr   pq      bt.2020 gamma2.2 sdr skip
check_case av1-hdr10-hdr      av1-hdr10-10bit.mkv     bars-hdr   pq      bt.2020 pq       hdr landscape -o pretend-peak=1000
check_case av1-hdr10-sdr      av1-hdr10-10bit.mkv     bars-sdr   pq      bt.2020 gamma2.2 sdr skip

# Dolby Vision of a Blu-ray, with its second layer (what is in the film: tests/README.md)
check_case dolby-vision-7     dolby-vision-7.mkv      two-layers pq      bt.2020 pq       hdr skip -o pretend-peak=1000

# HLG HDR codec: both HDR screen and SDR tone-mapping
check_case hevc-hlg-hdr       hevc-hlg-10bit.mkv      bars-hdr   hlg     bt.2020 pq       hdr landscape -o pretend-peak=1000
check_case hevc-hlg-sdr       hevc-hlg-10bit.mkv      bars-sdr   hlg     bt.2020 gamma2.2 sdr skip

exit "${failed}"
