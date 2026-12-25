#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A chart of 144 patches with known values, and what came out of it.

  chart.py draw 2020|709 TOP                one frame, yuv420p10le, to the standard output
  chart.py check 2020|709 TOP FILE.ppm      fails if any patch is not what the film says
  chart.py cadence REPORT.json              fails if any frame was not shown when it had to be

TOP is the brightest code value, from 0 to 1.
"""
import array
import json
import statistics
import sys

SIZE, COLUMNS, ROWS = 120, 16, 9
# In levels of 10 bits. Half a level is lost each time that mpv keeps its work in half floats, which NVIDIA
# cuts instead of rounding, and it does that twice when it enlarges the film. The rest is our rounding.
TOLERANCE = 1.2
LUMA = {"2020": (0.2627, 0.0593), "709": (0.2126, 0.0722)}


def colours(top):
    greys = [(top * i / 47,) * 3 for i in range(48)]
    hues = [(1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 1, 1), (1, 0, 1), (1, 1, 0)]
    return greys + [tuple(top * i / 16 * part for part in hue) for hue in hues for i in range(1, 17)]


def encode(rgb, red, blue):
    luma = red * rgb[0] + (1 - red - blue) * rgb[1] + blue * rgb[2]
    return (round(64 + 876 * luma), round(512 + 896 * (rgb[2] - luma) / (2 * (1 - blue))),
            round(512 + 896 * (rgb[0] - luma) / (2 * (1 - red))))


def decode(yuv, red, blue):
    luma, cb, cr = (yuv[0] - 64) / 876, (yuv[1] - 512) / 896, (yuv[2] - 512) / 896
    r, b = luma + 2 * (1 - red) * cr, luma + 2 * (1 - blue) * cb
    return r, (luma - red * r - blue * b) / (1 - red - blue), b


def draw(matrix, top):
    patches = [encode(colour, *LUMA[matrix]) for colour in colours(top)]
    for plane, size in enumerate((SIZE, SIZE // 2, SIZE // 2)):
        for row in range(ROWS):
            line = [value[plane] for value in patches[row * COLUMNS:(row + 1) * COLUMNS] for _ in range(size)]
            sys.stdout.buffer.write(array.array("H", line).tobytes() * size)


def check(matrix, top, path):
    with open(path, "rb") as file:
        assert file.readline() == b"P6\n"
        width, height = map(int, file.readline().split())
        assert int(file.readline()) == 1023
        pixels = array.array("H", file.read())
    pixels.byteswap()
    size = width // COLUMNS
    if (width, height) != (COLUMNS * size, ROWS * size):
        print(f"{width}x{height} is not a whole number of pixels per patch: the picture has been scaled")
        return False
    results = []
    for number, colour in enumerate(colours(top)):
        # What the film says after its rounding, and not what was asked for.
        wanted = [min(max(value, 0), 1) * 1023 for value in decode(encode(colour, *LUMA[matrix]), *LUMA[matrix])]
        x, y = number % COLUMNS * size + size // 2, number // COLUMNS * size + size // 2
        # The average of an area, because of the dithering.
        area = [((y + dy) * width + x + dx) * 3 for dy in range(-24, 24, 3) for dx in range(-24, 24, 3)]
        got = [statistics.mean(pixels[at + channel] for at in area) for channel in range(3)]
        results.append((max(abs(a - b) for a, b in zip(wanted, got)), number, wanted, got))
    results.sort(reverse=True)
    error, number, wanted, got = results[0]
    print(f"{width}x{height}, worst patch {number}: {error:.2f} levels of 1023, "
          f"{[round(v, 1) for v in wanted]} became {[round(v, 1) for v in got]}")
    return error <= TOLERANCE


def cadence(path):
    with open(path, encoding="utf-8") as file:
        report = json.load(file)
    seen = report["presentation"]
    print(f"{report['decoder']}, {seen['refreshRate']:.3f} Hz, {seen['frames']} frames, "
          f"{seen['framesOffCadence']} off cadence, {seen['gaps']} gaps, {seen['refreshesPerFrame']}")
    return seen["frames"] > 0 and seen["framesOffCadence"] == 0 and seen["gaps"] == 0


if __name__ == "__main__":
    order, *arguments = sys.argv[1:] or ["help"]
    if order == "draw":
        draw(arguments[0], float(arguments[1]))
    elif order == "check":
        sys.exit(not check(arguments[0], float(arguments[1]), arguments[2]))
    elif order == "cadence":
        sys.exit(not cadence(arguments[0]))
    else:
        sys.exit(__doc__)
