#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verifies multi-codec HDR/HLG/SDR playback captures, reports, and thumbnails.

  codecs.py frame FILE.ppm EXPECT_KIND [MIN_W MIN_H]
      EXPECT_KIND:
        bars-sdr   SMPTE/RGB vertical bars rendered in SDR (non-black, high saturation & contrast)
        bars-hdr   SMPTE/RGB vertical bars rendered in PQ HDR (distinct R/G/B/white regions, proper PQ range)
        portrait   90-degree rotated bars (pillarboxed inside landscape frame, black sidebars + colored centre)
        two-layers Dolby Vision 7: the second layer raises the top right quarter and lowers the bottom right one
        anamorphic 16:9 anamorphic SD video filling a 16:9 frame (no 5:4 sidebars)

  codecs.py report REPORT.json EXPECT_TRANSFER EXPECT_PRIMARIES EXPECT_OUTPUT_TRC [EXPECT_HDR_OUT]
      Checks zero dropped frames, non-zero presented frames, expected transfer/primaries, chosen output curve,
      and RSS / private anonymous memory ceilings.

  codecs.py thumb FILE.jpg EXPECT_ORIENTATION
      Checks that the generated JPEG thumbnail exists, is non-empty, has expected orientation
      (landscape|portrait), and is neither all-black nor flat.
"""
import array
import json
import struct
import sys


def load_ppm10(path):
    with open(path, "rb") as file:
        magic = file.readline()
        assert magic == b"P6\n", f"not P6 PPM: {magic!r}"
        line = file.readline()
        while line.startswith(b"#"):
            line = file.readline()
        width, height = map(int, line.split())
        maxval = int(file.readline())
        assert maxval == 1023, f"expected 10-bit PPM (1023), got {maxval}"
        pixels = array.array("H", file.read())
    pixels.byteswap()
    assert len(pixels) == width * height * 3, f"truncated PPM: {len(pixels)} != {width * height * 3}"
    return width, height, pixels


def sample_box(pixels, width, height, fx, fy, radius=8):
    cx, cy = int(width * fx), int(height * fy)
    totals = [0.0, 0.0, 0.0]
    count = 0
    for y in range(max(0, cy - radius), min(height, cy + radius + 1), 2):
        for x in range(max(0, cx - radius), min(width, cx + radius + 1), 2):
            idx = (y * width + x) * 3
            totals[0] += pixels[idx]
            totals[1] += pixels[idx + 1]
            totals[2] += pixels[idx + 2]
            count += 1
    return tuple(t / max(1, count) for t in totals)


def check_frame(path, kind):
    width, height, pixels = load_ppm10(path)
    # Sample 6 evenly spaced horizontal columns across the middle row (matches FFmpeg testsrc2/smptebars/rgb bars).
    cols = [sample_box(pixels, width, height, (i + 0.5) / 6.0, 0.42) for i in range(6)]
    lumas = [0.2126 * r + 0.7152 * g + 0.0722 * b for r, g, b in cols]
    brightest = max(max(c) for c in cols)
    spread = max(lumas) - min(lumas)
    # Also check chromaticity (difference between channels) to ensure colour, not greyscale/green-screen.
    chroma = max(max(c) - min(c) for c in cols)

    if kind == "portrait":
        # A 9:16 portrait video inside a 16:9 screen must have black pillarboxes on the far left/right
        # and bright coloured video in the centre.
        left = sample_box(pixels, width, height, 0.05, 0.5)
        right = sample_box(pixels, width, height, 0.95, 0.5)
        center_top = sample_box(pixels, width, height, 0.5, 0.25)
        center_mid = sample_box(pixels, width, height, 0.5, 0.50)
        center_bot = sample_box(pixels, width, height, 0.5, 0.75)
        edge_max = max(max(left), max(right))
        center_max = max(max(center_top), max(center_mid), max(center_bot))
        center_chroma = max(max(c) - min(c) for c in (center_top, center_mid, center_bot))
        ok = edge_max < 25 and center_max > 250 and center_chroma > 150
        print(f"frame {width}x{height} portrait: edge={edge_max:.1f} center={center_max:.1f} chroma={center_chroma:.1f}")
        return ok

    if kind == "anamorphic":
        # A 16:9 anamorphic SD video must fill the 16:9 frame edge-to-edge (no 5:4 black pillarboxes).
        left = sample_box(pixels, width, height, 0.04, 0.42)
        right = sample_box(pixels, width, height, 0.96, 0.42)
        ok = max(left) > 250 and max(right) > 250 and chroma > 200 and spread > 80
        print(
            f"frame {width}x{height} anamorphic: left={[round(v, 1) for v in left]} "
            f"right={[round(v, 1) for v in right]} chroma={chroma:.1f}"
        )
        return ok

    if kind == "two-layers":
        # The film is flat; the residual of the second layer is 100 codes: (100 - 0.5) * 2048 / 2^23, which the matrix
        # of its metadata turns into 0.0284 of PQ, 29 levels of 1023. The left half has none.
        base = sample_box(pixels, width, height, 0.25, 0.25)[1]
        left, up, down = (sample_box(pixels, width, height, x, y)[1] - base for x, y in ((0.25, 0.75), (0.75, 0.25), (0.75, 0.75)))
        ok = base > 300 and abs(left) < 1 and abs(up - 29) < 1.5 and abs(down + 29) < 1.5
        print(f"frame {width}x{height} two layers: base={base:.1f}/1023 left={left:+.1f} up={up:+.1f} down={down:+.1f}")
        return ok

    if kind == "bars-hdr":
        # PQ 1000-nit testsrc2/bars should have distinct saturated hues in PQ code values (~200-800/1023).
        ok = brightest > 350 and chroma > 200 and spread > 60
        print(f"frame {width}x{height} hdr: peak={brightest:.1f}/1023 chroma={chroma:.1f} spread={spread:.1f}")
        return ok

    # bars-sdr
    ok = brightest > 400 and chroma > 200 and spread > 80
    print(f"frame {width}x{height} sdr: peak={brightest:.1f}/1023 chroma={chroma:.1f} spread={spread:.1f}")
    return ok


def check_report(path, expected_transfer, expected_primaries, expected_out_trc, expected_hdr_out=None):
    with open(path, encoding="utf-8") as file:
        r = json.load(file)
    film = r.get("film") or {}
    pres = r.get("presentation") or {}
    mpv = r.get("mpv") or {}
    out = r.get("output") or []
    decoder = r.get("decoder") or "cpu"
    drops = sum(float(mpv.get(k, 0) or 0) for k in ("frame-drop-count", "decoder-frame-drop-count"))
    frames = int(pres.get("frames", 0))
    transfer = film.get("transfer") or ""
    primaries = film.get("primaries") or ""
    out_trc = out[0] if out else ""
    out_prim = out[1] if len(out) > 1 else ""

    ok = True
    reasons = []
    if frames <= 0:
        ok = False
        reasons.append("no frames presented")
    if drops > 1:
        ok = False
        reasons.append(f"dropped={drops}")
    if expected_transfer != "*" and transfer != expected_transfer:
        ok = False
        reasons.append(f"transfer={transfer!r} != {expected_transfer!r}")
    if expected_primaries != "*" and primaries != expected_primaries:
        ok = False
        reasons.append(f"primaries={primaries!r} != {expected_primaries!r}")
    if expected_out_trc != "*" and out_trc != expected_out_trc:
        ok = False
        reasons.append(f"out_trc={out_trc!r} != {expected_out_trc!r}")
    if expected_hdr_out == "hdr" and out_prim != "bt.2020":
        ok = False
        reasons.append(f"expected bt.2020 output, got {out_prim!r}")
    if expected_hdr_out == "sdr" and out_prim != "bt.709":
        ok = False
        reasons.append(f"expected bt.709 output, got {out_prim!r}")

    mem = r.get("memory") or {}
    rss = float(mem.get("rssMiB", 0) or 0)
    peak = float(mem.get("peakMiB", 0) or 0)
    anon = float(mem.get("anonMiB", 0) or 0)
    threads = int(mem.get("threads", 0) or 0)
    # Guard against driver/CUDA context leaks or unbounded software-decoder thread pools.
    if rss > 450.0:
        ok = False
        reasons.append(f"rss={rss:.0f}MiB > 450MiB")
    if anon > 230.0:
        ok = False
        reasons.append(f"anon={anon:.0f}MiB > 230MiB")

    mem_str = f" rss={rss:.0f}MiB(peak={peak:.0f},anon={anon:.0f},thr={threads})" if rss > 0 else ""
    print(
        f"report decoder={decoder} size={film.get('size')} {transfer}/{primaries} -> "
        f"{out_trc}/{out_prim} frames={frames} drops={int(drops)} cpu={r.get('processor', 0) * 100:.1f}%{mem_str}"
        + (f" [{', '.join(reasons)}]" if reasons else "")
    )
    return ok


def jpeg_dimensions(path):
    with open(path, "rb") as file:
        data = file.read()
    assert data[:2] == b"\xff\xd8", "not a JPEG file"
    i = 2
    while i + 4 < len(data):
        if data[i] != 0xFF:
            break
        marker = data[i + 1]
        i += 2
        if marker in (0xD8, 0xD9, 0x01) or (0xD0 <= marker <= 0xD7):
            continue
        length = struct.unpack(">H", data[i:i + 2])[0]
        if marker in (0xC0, 0xC1, 0xC2):
            height, width = struct.unpack(">HH", data[i + 3:i + 7])
            return width, height, len(data)
        i += length
    raise AssertionError("SOF marker not found in JPEG")


def check_thumb(path, orientation):
    width, height, size_bytes = jpeg_dimensions(path)
    # A solid-black 400x225 JPEG at quality 88 is < 1500 bytes; real coloured content is > 2500 bytes.
    ok = width > 0 and height > 0 and size_bytes > 2000
    if orientation == "landscape":
        ok = ok and width > height
    elif orientation == "portrait":
        ok = ok and height > width
    elif orientation == "wide":
        # 16:9 anamorphic must produce ~16:9 thumbnail (ratio > 1.6), not 5:4 (1.25).
        ok = ok and (width / max(1, height)) > 1.6
    print(f"thumb {width}x{height} ({size_bytes} B, ratio={width / max(1, height):.2f}) expect={orientation}")
    return ok


if __name__ == "__main__":
    cmd, *args = sys.argv[1:] or ["help"]
    if cmd == "frame":
        sys.exit(0 if check_frame(args[0], args[1]) else 1)
    elif cmd == "report":
        sys.exit(0 if check_report(*args) else 1)
    elif cmd == "thumb":
        sys.exit(0 if check_thumb(args[0], args[1]) else 1)
    else:
        sys.exit(__doc__)
