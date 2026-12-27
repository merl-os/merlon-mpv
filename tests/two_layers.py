#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Joins two HEVC streams into one of Dolby Vision profile 7, as in a Blu-ray. See tests/README.md.

  two_layers.py BASE.hevc SECOND.hevc METADATA.bin OUT.hevc
"""
import re
import sys

ACCESS_UNIT = 35


def units(path):
    """The NAL units of each frame, which start with an access unit delimiter."""
    with open(path, "rb") as file:
        data = file.read()
    starts = [m.start() for m in re.finditer(b"\0\0\1", data)] + [len(data)]
    frames = []
    for start, end in zip(starts, starts[1:]):
        nal = data[start + 3:end]
        if end != len(data):
            nal = nal.rstrip(b"\0")
        if nal[0] >> 1 & 63 == ACCESS_UNIT:
            frames.append([])
        frames[-1].append(nal)
    return frames


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    base, second = units(sys.argv[1]), units(sys.argv[2])
    assert len(base) == len(second), f"{len(base)} frames and {len(second)}"
    with open(sys.argv[3], "rb") as file:
        metadata = b"\x7c\x01" + file.read().lstrip(b"\0")[1:]  # NAL unit of type 62
    with open(sys.argv[4], "wb") as out:
        for first, other in zip(base, second):
            other = [b"\x7e\x01" + nal for nal in other if nal[0] >> 1 & 63 != ACCESS_UNIT]  # of type 63
            out.write(b"".join(b"\0\0\0\1" + nal for nal in [*first, *other, metadata]))
