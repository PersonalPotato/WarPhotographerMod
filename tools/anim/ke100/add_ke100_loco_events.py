"""Copies the animation events (foot down/up sync markers and footstep sounds) from each vanilla locomotion clip into
the KE-100 carry clip built from it (Anims/WarPhotographer/KE100/Loco/*.anm).

Why: the .txa files that make_ke100_locomotion.py writes carry no events, so the built clips have none. The movement
blends sync their clips on LFootDown/RFootDown, and without them the legs don't play in game (upper body fine).

An .anm is FORM / ANIMSET7 holding HEAD, DATA and, in vanilla clips, an EVN3 block (the events, by frame number). This
appends the vanilla clip's EVN3 to the built clip (replacing one already there) and fixes the two sizes, only when both
clips have the same frame count. Rebuilding a clip in Workbench drops its events again: run this after any rebuild.

The vanilla clip for each anim set line comes from the anim set as it was before the KE-100 lines were pointed
(git show <ref>:Anims/WarPhotographer/WP_Camera_Player.asi, default upstream/main).

Usage (repo root): python tools/anim/ke100/add_ke100_loco_events.py <folder holding the extracted vanilla anims/> [git ref]
"""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
ASI = "Anims/WarPhotographer/WP_Camera_Player.asi"


def lines_of(text):
    out = {}
    for raw in text.split("AnimSetInstanceSource_Line ")[1:]:
        m = re.match(r'"([^"]+)" \{\s*Resource "\{[0-9A-F]+\}([^"]+)"', raw)
        if m:
            out[m.group(1)] = m.group(2)
    return out


def blocks(data):
    """[(tag, start, end)] of the blocks inside ANIMSET7."""
    if data[:4] != b"FORM" or data[8:16] != b"ANIMSET7":
        raise ValueError("not an ANIMSET7 .anm")
    out = []
    i = 20
    while i + 8 <= len(data):
        size = struct.unpack(">I", data[i + 4:i + 8])[0]
        out.append((data[i:i + 4], i, i + 8 + size))
        i += 8 + size
    return out


def frames_of(data):
    head = next(b for b in blocks(data) if b[0] == b"HEAD")
    return struct.unpack_from("<H", data, head[1] + 8)[0]


def main():
    vanilla = sys.argv[1]
    ref = sys.argv[2] if len(sys.argv) > 2 else "upstream/main"
    before = lines_of(subprocess.check_output(["git", "show", "%s:%s" % (ref, ASI)], cwd=ROOT).decode("utf-8"))
    now = lines_of(open(os.path.join(ROOT, ASI), encoding="utf-8").read())

    done, skipped = {}, []
    for line, res in sorted(now.items()):
        if "KE100/Loco/" not in res or line not in before:
            continue
        dst = os.path.join(ROOT, res)
        if dst in done:
            continue
        src = os.path.join(vanilla, before[line])
        if not os.path.exists(src) or not os.path.exists(dst):
            skipped.append("%s: missing %s" % (line, before[line] if not os.path.exists(src) else res))
            continue
        s = open(src, "rb").read()
        d = open(dst, "rb").read()
        evn = [b for b in blocks(s) if b[0] == b"EVN3"]
        if not evn:
            done[dst] = "no events in vanilla"
            continue
        if frames_of(s) != frames_of(d):
            skipped.append("%s: %d frames, vanilla %d" % (res, frames_of(d), frames_of(s)))
            continue
        keep = b"".join(d[a:b] for tag, a, b in blocks(d) if tag != b"EVN3")
        body = keep + s[evn[0][1]:evn[0][2]]
        out = b"FORM" + struct.pack(">I", 8 + 4 + len(body)) + b"ANIMSET7" + struct.pack(">I", len(body)) + body
        open(dst, "wb").write(out)
        done[dst] = "events added"
    n = sum(1 for v in done.values() if v == "events added")
    print("%d clips got events, %d have none in vanilla, %d skipped" % (n, len(done) - n, len(skipped)))
    for s in skipped:
        print("SKIP", s)


if __name__ == "__main__":
    main()
