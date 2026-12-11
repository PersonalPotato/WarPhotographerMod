"""Moving versions of the KE-100 carry hold: the game's own pistol locomotion clips (walk, run, sprint, turn, stance
changes) with their legs and hips kept frame by frame, and our approved carry upper body (Spine1 and everything above
it: torso, head, arms, hands, camera prop) put on top.

The upper body's rotation is held fixed relative to the character (EntityPosition), not to the hips, so the camera
doesn't sway with the pistol walk: each frame Spine1's local rotation is solved so it matches the carry pose's. Its
position stays on the hips, so the walk's bob is kept. Stance
changes (GoCrouch, GoProne, GoErect...) blend from the start stance's hold to the end stance's across the clip.

Inputs: the vanilla .anm files (read with tools/anim/anm_decode.py from the game's pak, extracted to a folder you
give), Anims/WarPhotographer/KE100/WP_KE100_<Stance>_carry.txa, and the Locomotion/IdleTurn lines of
Anims/WarPhotographer/WP_Camera_Player.asi. Output: Anims/WarPhotographer/KE100/Loco/WP_KE100_Loco_<clip>.txa plus
a list (Loco/lines.txt) of which asi line gets which clip.

Usage (repo root): python tools/anim/ke100/make_ke100_locomotion.py <folder holding the extracted vanilla anims/>
"""
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.dirname(HERE))
import anm_decode  # noqa: E402

KE = os.path.join(ROOT, "Anims", "WarPhotographer", "KE100")
OUT = os.path.join(KE, "Loco")
ASI = os.path.join(ROOT, "Anims", "WarPhotographer", "WP_Camera_Player.asi")
STANCE_FILE = {"Erc": "Stand", "Cro": "Crouch", "Pne": "Prone"}
SKIP = re.compile(r"ADS|Aim|Lean|LookFullbody|ADD|Additive|BackPne|Evade")


# ------------------------------------------------------------------ quaternion / transform maths (row vectors)
def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]


def qinv(q):
    return [-q[0], -q[1], -q[2], q[3]]


def qrot(q, v):
    p = qmul(qmul(q, [v[0], v[1], v[2], 0.0]), qinv(q))
    return p[:3]


def qslerp(a, b, t):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b = [-x for x in b]
        d = -d
    if d > 0.9995:
        v = [x + (y - x) * t for x, y in zip(a, b)]
    else:
        th = math.acos(d)
        s = math.sin(th)
        v = [(x * math.sin((1 - t) * th) + y * math.sin(t * th)) / s for x, y in zip(a, b)]
    n = math.sqrt(sum(x * x for x in v))
    return [x / n for x in v]


# Child world = parent world composed with the child's local key. ORDER (which side the parent goes on) is checked
# at start-up against the carry pose itself: the head has to end up at head height.
ORDER = None


def compose(parent, local):
    (pt, pq), (lt, lq) = parent, local
    if ORDER == "parent_first":
        return [a + b for a, b in zip(pt, qrot(pq, lt))], qmul(pq, lq)
    return [a + b for a, b in zip(lt, qrot(lq, pt))], qmul(lq, pq)


def relative(parent, world):
    """local such that compose(parent, local) == world"""
    (pt, pq), (wt, wq) = parent, world
    if ORDER == "parent_first":
        lq = qmul(qinv(pq), wq)
        return qrot(qinv(pq), [a - b for a, b in zip(wt, pt)]), lq
    lq = qmul(wq, qinv(pq))
    return [a - b for a, b in zip(wt, qrot(lq, pt))], lq


# ------------------------------------------------------------------ txa in/out
def parse_txa(path):
    """[(name, depth, t, q)] in file order; t/q None when the node has no key of that kind"""
    nodes = []
    cur = None
    for line in open(path, encoding="utf-8"):
        s = line.strip()
        if s.startswith("$node "):
            depth = (len(line) - len(line.lstrip(" ")))
            cur = [s.split('"')[1], depth, None, None]
            nodes.append(cur)
        elif s.startswith("#t ") and cur:
            cur[2] = [float(x) for x in s.split()[1:]]
        elif s.startswith("#q ") and cur:
            cur[3] = [float(x) for x in s.split()[1:]]
    return nodes


def write_txa(path, nodes, nframes, fps, keys):
    """nodes: parse_txa structure (hierarchy). keys[name] = list per frame of (t, q), or a single (t, q)."""
    out = ['$animation "" {', " #version 2", " #fps %d" % fps, " #numFrames %d" % (nframes - 1)]
    stack = []
    for name, depth, _, _ in nodes:
        while stack and stack[-1] >= depth:
            out.append(" " * stack.pop() + "}")
        pad = " " * depth
        out.append(pad + '$node "%s" {' % name)
        out.append(pad + " $keys t q {")
        k = keys.get(name)
        if k is None or not isinstance(k, list):
            out.append(pad + "  $frame 0 %d {" % (nframes - 1))
            if k is not None:
                out.append(pad + "   #t %.7f %.7f %.7f" % tuple(k[0]))
                out.append(pad + "   #q %.8f %.8f %.8f %.8f" % tuple(k[1]))
            out.append(pad + "  }")
        else:
            for f, (t, q) in enumerate(k):
                out.append(pad + "  $frame %d {" % f)
                out.append(pad + "   #t %.7f %.7f %.7f" % tuple(t))
                out.append(pad + "   #q %.8f %.8f %.8f %.8f" % tuple(q))
                out.append(pad + "  }")
        out.append(pad + " }")
        stack.append(depth)
    while stack:
        out.append(" " * stack.pop() + "}")
    out.append("}")
    open(path, "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")


def parents(nodes):
    par, stack = {}, []
    for name, depth, _, _ in nodes:
        while stack and stack[-1][1] >= depth:
            stack.pop()
        par[name] = stack[-1][0] if stack else None
        stack.append((name, depth))
    return par


def subtree(nodes, root):
    par = parents(nodes)
    out = set()
    for name, _, _, _ in nodes:
        n = name
        while n:
            if n == root:
                out.add(name)
                break
            n = par[n]
    return out


# ------------------------------------------------------------------ main
def stance_of(line):
    m = re.search(r"\.(Erc|Cro|Pne)(Adj)?(Ras|Low)?\.|\.(Adj|CroAdj)(Ras|Low)\.", line)
    if not m:
        return None
    if m.group(1):
        return m.group(1)
    return "Cro" if m.group(4) == "CroAdj" else "Erc"


def target_of(line, start):
    clip = line.split(".")[-1]
    for key, st in (("GoErect", "Erc"), ("GoCrouch", "Cro"), ("GoProne", "Pne")):
        if clip.startswith(key):
            return st
    return start


def main():
    global ORDER
    vanilla = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    carry = {s: parse_txa(os.path.join(KE, "WP_KE100_%s_carry.txa" % f)) for s, f in STANCE_FILE.items()}
    ref = carry["Erc"]
    par = parents(ref)
    upper = subtree(ref, "Spine1")

    # pick the composition order: the carry pose's head must sit 1.4-1.9 m above EntityPosition when standing
    loc = {n: (t or [0, 0, 0], q or [0, 0, 0, 1]) for n, _, t, q in ref}
    for order in ("parent_first", "child_first"):
        ORDER = order
        world = {}
        for n, _, _, _ in ref:
            p = par[n]
            world[n] = loc[n] if (p is None or p == "Scene_Root" or n == "EntityPosition") else compose(world[p], loc[n])
        h = world["Head"][0]
        hips = world["Hips"][0]
        dist = math.sqrt(sum((a - b) ** 2 for a, b in zip(h, hips)))
        print("order %s: head %.3f m from hips" % (order, dist))
        if 0.45 < dist < 0.75:
            break
    else:
        raise SystemExit("couldn't settle the transform order")

    # Spine1 frame relative to EntityPosition, per stance (Hips is EntityPosition's child)
    target = {}
    for s, nodes in carry.items():
        l = {n: (t or [0, 0, 0], q or [0, 0, 0, 1]) for n, _, t, q in nodes}
        target[s] = (compose(l["Hips"], l["Spine1"]), l)

    lines = []
    for raw in open(ASI, encoding="utf-8").read().split("AnimSetInstanceSource_Line ")[1:]:
        m = re.match(r'"([^"]+)" \{\s*Resource "\{[0-9A-F]+\}([^"]+)"', raw)
        if not m:
            continue
        line, res = m.groups()
        if not line.startswith(("Locomotion.", "IdleTurn.")) or SKIP.search(line) or "KE100" in res:
            continue
        lines.append((line, res))

    made = {}
    listing = []
    for line, res in lines:
        st = stance_of(line)
        if not st:
            print("skip (stance?)", line)
            continue
        en = target_of(line, st)
        src = os.path.join(vanilla, res)
        if not os.path.exists(src):
            print("missing", res)
            continue
        key = (res.lower(), st, en)
        if key not in made:
            nf, fps, order, tracks = anm_decode.read(src)
            keys = {}
            for n, _, t, q in ref:
                if n in upper:
                    continue
                if n in tracks:
                    keys[n] = [anm_decode.sample(tracks[n], f) for f in range(nf)]
                else:
                    keys[n] = (target[st][1][n][0], target[st][1][n][1])
            # upper body: carry locals, Spine1 re-solved against this clip's hips every frame
            for n in upper:
                if n == "Spine1":
                    continue
                a, b = target[st][1][n], target[en][1][n]
                if st == en:
                    keys[n] = (a[0], a[1])
                else:
                    keys[n] = [([x + (y - x) * (f / (nf - 1.0)) for x, y in zip(a[0], b[0])], qslerp(a[1], b[1], f / (nf - 1.0))) for f in range(nf)]
            hips = keys["Hips"] if isinstance(keys["Hips"], list) else [keys["Hips"]] * nf
            sp = []
            for f in range(nf):
                w = f / (nf - 1.0) if nf > 1 else 0.0
                ta, tb = target[st][0], target[en][0]
                want = ([x + (y - x) * w for x, y in zip(ta[0], tb[0])], qslerp(ta[1], tb[1], w))
                # rotation held to the carry pose; position stays on the hips (keeps the walk's bob, no waist stretch)
                lt = [x + (y - x) * w for x, y in zip(target[st][1]["Spine1"][0], target[en][1]["Spine1"][0])]
                sp.append((lt, relative(hips[f], want)[1]))
            keys["Spine1"] = sp
            base = os.path.splitext(os.path.basename(res))[0]
            tag = "" if st == "Erc" and en == "Erc" else "_%s%s" % (st, "" if en == st else "To" + en)
            name = "WP_KE100_Loco_%s%s" % (base, tag)
            write_txa(os.path.join(OUT, name + ".txa"), ref, nf, fps, keys)
            made[key] = name
        listing.append("%s %s" % (line, made[key]))
    open(os.path.join(OUT, "lines.txt"), "w", newline="\n").write("\n".join(listing) + "\n")
    print("%d clips for %d lines" % (len(made), len(listing)))


if __name__ == "__main__":
    main()
