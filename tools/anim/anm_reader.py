"""Reads the keys of a single-frame Enfusion .anm (such as a weapon's IK pose) into text.

Layout as far as this needs it: a FORM/ANIMSET7 file with a HEAD chunk (version, fps, track count, names, then per
track 8 bytes of flags and three (min, step) float pairs for translation, rotation and scale) and a DATA chunk with,
per track, nine uint16: [?, tx, ty, tz, ?, qx, qy, qz, qw], each value = min + step * u. Values are local to the
track's parent, in the same row-vector space as the game's bone matrices.

Usage: python anm_reader.py <file.anm>   -> prints "name tx ty tz qx qy qz qw" per track
"""

import struct
import sys


def read(path):
    data = open(path, "rb").read()
    pos = 20
    size = struct.unpack(">I", data[pos + 4:pos + 8])[0]
    head = data[pos + 8:pos + 8 + size]
    _, _, count, names_size = struct.unpack("<4H", head[:8])
    names = [n.decode() for n in head[8:8 + names_size].split(b"\0")[:count]]
    tracks = head[8 + names_size:]
    dpos = pos + 8 + size
    if data[dpos:dpos + 4] != b"DATA":
        raise ValueError("no DATA chunk")

    keys = data[dpos + 8:]
    out = []
    for i, name in enumerate(names):
        flags = tracks[i * 32:i * 32 + 8]
        if flags[0] != 1 or flags[2] != 1:
            raise ValueError("%s has more than one key: only single-frame files are supported" % name)

        q = struct.unpack("<6f", tracks[i * 32 + 8:i * 32 + 32])
        u = struct.unpack("<9H", keys[i * 18:(i + 1) * 18])
        t = [q[0] + q[1] * x for x in u[1:4]]
        r = [q[2] + q[3] * x for x in u[5:9]]
        out.append((name, t, r))
    return out


if __name__ == "__main__":
    for name, t, r in read(sys.argv[1]):
        print(name, " ".join("%.6f" % x for x in t + r))
