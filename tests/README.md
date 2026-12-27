# The film with two layers

`dolby-vision-7.mkv` is a film of Dolby Vision profile 7, as in a Blu-ray, with an enhancement layer that has something
to add (FEL): 8 s at 24 fps, a flat 4K picture of luma 400 and a second layer of 1080p. The left half of the second layer
is neutral (512), the top right quarter is 612 and the bottom right one, 412. If mpv adds it, those two quarters go up
and down by 0.0284 in PQ; if not, the picture is flat. `scripts/codecs.sh` checks it.

It is in the repository because it needs MKVToolNix, which is not in the image of the build. This is how it was made:

    x265="aud=1:repeat-headers=1:bframes=0:keyint=192:min-keyint=192:open-gop=0:qp=4:ctu=64"
    pq="-frames:v 192 -pix_fmt yuv420p10le -c:v libx265 -preset medium -color_primaries bt2020 -color_trc smpte2084
        -colorspace bt2020nc -color_range tv"
    ffmpeg -f lavfi -i "color=s=3840x2160:r=24,format=yuv420p10le,geq=lum=400:cb=512:cr=512" \
      $pq -x265-params "$x265" base.hevc
    ffmpeg -f lavfi -i "color=s=1920x1080:r=24,format=yuv420p10le,geq=lum='if(lt(X,960),512,if(lt(Y,540),612,412))':cb=512:cr=512" \
      $pq -x265-params "$x265" second.hevc
    tests/two_layers.py base.hevc second.hevc fel_orig.bin film.hevc
    mkvmerge -o tests/dolby-vision-7.mkv --default-duration 0:24fps film.hevc

The metadata of each frame are `assets/tests/fel_orig.bin` of [dovi_tool](https://github.com/quietvoid/dovi_tool),
by quietvoid, with the MIT licence.
