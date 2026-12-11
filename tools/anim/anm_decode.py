"""Reads every key of an Enfusion .anm (FORM/ANIMSET7), multi-frame included, into per-frame local transforms.

Layout, as far as this needs it (worked out against our own .txa sources; byte counts match exactly):
- HEAD: uint16 frames, fps, track count, names size; names (NUL separated); per track 8 flag bytes and six floats
  (t min, t step, r min, r step, s min, s step). flags[0] = translation key count, flags[2] = rotation key count,
  flags[6] bit 0x10 / 0x20 = translation / rotation keyed on every frame (no frame numbers stored).
- DATA: per track, the translation block then the rotation block. A block with one key or with frame numbers
  stores the frame numbers first (one uint16 per key), then the keys; an every-frame block stores only keys.
  A key is 3 (translation) or 4 (quaternion x y z w) uint16, each value = min + step * u.
Between keys the value is interpolated (translation linearly, rotation by nlerp); before the first and after the
last key it holds.

Usage: python anm_decode.py <file.anm> [track]   -> prints frames, fps and the keys of one track (or a summary)
"""
import math
import struct
import sys


def read(path):
    d = open(path, "rb").read()
    pos = 20
    size = struct.unpack(">I", d[pos + 4:pos + 8])[0]
    head = d[pos + 8:pos + 8 + size]
    nf, fps, count, ns = struct.unpack("<4H", head[:8])
    names = [n.decode() for n in head[8:8 + ns].split(b"\0")][:count]
    tr = head[8 + ns:]
    dpos = pos + 8 + size
    if d[dpos:dpos + 4] != b"DATA":
        raise ValueError("no DATA chunk")
    dsize = struct.unpack(">I", d[dpos + 4:dpos + 8])[0]
    data = d[dpos + 8:dpos + 8 + dsize]
    u = struct.unpack("<%dH" % (len(data) // 2), data)
    i = 0
    tracks = {}
    order = []
    for k, name in enumerate(names):
        fl = tr[k * 32:k * 32 + 8]
        q = struct.unpack("<6f", tr[k * 32 + 8:k * 32 + 32])
        out = []
        for cnt, comps, bit, mn, st in ((fl[0], 3, 0x10, q[0], q[1]), (fl[2], 4, 0x20, q[2], q[3])):
            every = cnt > 1 and (fl[6] & bit)
            if every:
                frames = list(range(cnt))
            else:
                frames = list(u[i:i + cnt])
                i += cnt
            keys = []
            for _ in range(cnt):
                keys.append([mn + st * x for x in u[i:i + comps]])
                i += comps
            out.append((frames, keys))
        tracks[name] = out
        order.append(name)
    if i != len(u):
        raise ValueError("decoded %d of %d values: layout not understood for %s" % (i, len(u), path))
    return nf, fps, order, tracks


def _sample(frames, keys, f, quat):
    if f <= frames[0]:
        return list(keys[0])
    if f >= frames[-1]:
        return list(keys[-1])
    for a in range(len(frames) - 1):
        if frames[a] <= f <= frames[a + 1]:
            t = (f - frames[a]) / float(frames[a + 1] - frames[a])
            ka, kb = keys[a], keys[a + 1]
            if quat and sum(x * y for x, y in zip(ka, kb)) < 0:
                kb = [-x for x in kb]
            v = [x + (y - x) * t for x, y in zip(ka, kb)]
            if quat:
                n = math.sqrt(sum(x * x for x in v)) or 1.0
                v = [x / n for x in v]
            return v
    return list(keys[-1])


def sample(track, f):
    """(t xyz, q xyzw) of one decoded track at frame f."""
    (tf, tk), (rf, rk) = track
    return _sample(tf, tk, f, False), _sample(rf, rk, f, True)


if __name__ == "__main__":
    nf, fps, order, tracks = read(sys.argv[1])
    print("frames %d fps %d tracks %d" % (nf, fps, len(order)))
    if len(sys.argv) > 2:
        (tf, tk), (rf, rk) = tracks[sys.argv[2]]
        print("t frames", tf)
        print("r frames", rf)
        for f in range(nf):
            t, r = sample(tracks[sys.argv[2]], f)
            print(f, " ".join("%.7f" % x for x in t), "|", " ".join("%.8f" % x for x in r))
