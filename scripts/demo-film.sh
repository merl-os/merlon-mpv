#!/usr/bin/env bash
# Hace en build/films una película de mentira con de todo: pistas de audio y de subtítulos, capítulos y un
# archivo de subtítulos al lado. Para las pruebas de la interfaz.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "${ROOT}/build/films/demo"
exec "${ROOT}/scripts/dev.sh" exec bash -c '
  set -euo pipefail
  cd build/films/demo
  subtitles() { # idioma
    for i in $(seq 0 59); do
      printf "%d\n00:%02d:%02d,000 --> 00:%02d:%02d,500\n%s %d\n\n" $((i + 1)) $((i * 3 / 60)) $((i * 3 % 60)) $((i * 3 / 60)) $((i * 3 % 60 + 2)) "$1" $((i + 1))
    done
  }
  subtitles "— Esta es la frase número" >es.srt
  subtitles "— This is line number" >en.srt
  subtitles "Cargada desde otro archivo:" >"Montañas de prueba (2026).es.srt"
  {
    echo ";FFMETADATA1"
    names=("La salida" "El valle" "La cumbre" "El regreso")
    for i in 0 1 2 3; do
      printf "[CHAPTER]\nTIMEBASE=1/1\nSTART=%d\nEND=%d\ntitle=%s\n" $((i * 45)) $((i * 45 + 45)) "${names[i]}"
    done
  } >chapters.txt
  # Un paisaje que se mueve despacio, si hay uno; si no, degradados.
  if [[ -e landscape.png ]]; then
    video=(-loop 1 -r 24000/1001 -t 180 -i landscape.png -vf "scale=2400:-1,crop=1920:804:x=(iw-1920)*t/180:y=(ih-804)/2,format=yuv420p10le")
  else
    video=(-f lavfi -i "gradients=s=1920x804:r=24000/1001:d=180:speed=0.01,format=yuv420p10le")
  fi
  tags="colorprim=bt709:transfer=bt709:colormatrix=bt709"
  ffmpeg -v error -y "${video[@]}" -c:v libx265 -preset ultrafast -crf 22 -x265-params "log-level=error:${tags}" video.mkv
  tone() { echo "sine=frequency=$1:sample_rate=48000:duration=180,volume=0.05"; }
  ffmpeg -v error -y -i video.mkv -f lavfi -i "$(tone 220)" -f lavfi -i "$(tone 330)" -f lavfi -i "$(tone 440)" \
    -i es.srt -i en.srt -i chapters.txt -map_metadata 6 \
    -map 0:v -map 1 -map 2 -map 3 -map 4 -map 5 -map 5 -c:v copy \
    -c:a:0 eac3 -ac:a:0 6 -c:a:1 flac -ac:a:1 2 -c:a:2 aac -ac:a:2 2 -c:s:0 srt -c:s:1 srt -c:s:2 ass \
    -metadata:s:a:0 language=spa -metadata:s:a:1 language=eng -metadata:s:a:2 language=eng -metadata:s:a:2 title="Comentarios del director" \
    -metadata:s:s:0 language=spa -metadata:s:s:0 title="Forzados" -disposition:s:0 forced -metadata:s:s:1 language=eng -metadata:s:s:2 language=jpn \
    "Montañas de prueba (2026).mkv"
  ffmpeg -v error -y -i video.mkv -t 20 -c copy "Otra película.mkv"
  rm -f video.mkv es.srt en.srt chapters.txt'
