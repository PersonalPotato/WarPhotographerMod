"""Arms-only copies of the KE-100 carry holds, for playing over walking and running.

Vanilla gesture clips (e.g. p_erc_gest_halt.anm) animate only the upper body, so the legs keep coming from locomotion.
This keeps the keys of Spine1 and everything above it (spine, neck, head, both arms, hands, props, IK helpers) from
Anims/WarPhotographer/KE100/WP_KE100_<Stance>_carry.txa and drops every other node's keys, writing
WP_KE100_<Stance>_carryArms.txa. The node hierarchy is kept as is.

Usage (repo root): python tools/anim/ke100/make_ke100_arms_txa.py
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
KE = os.path.join(ROOT, "Anims", "WarPhotographer", "KE100")
KEEP_ROOTS = ("Spine1",)  # like vanilla gesture clips: spine, neck, head and both arms; legs and hips from locomotion


def filter_txa(src, dst):
    out, stack, skip_depth, kept, dropped = [], [], None, 0, 0
    for line in open(src, encoding="utf-8").read().splitlines():
        s = line.strip()
        indent = len(line) - len(line.lstrip(" "))
        if skip_depth is not None:
            if s == "}" and indent == skip_depth:
                skip_depth = None
            continue
        if s.startswith("$node "):
            name = s.split('"')[1]
            while stack and stack[-1][1] >= indent:
                stack.pop()
            stack.append((name, indent))
        elif s.startswith("$keys"):
            while stack and stack[-1][1] >= indent:
                stack.pop()
            if not any(n in KEEP_ROOTS for n, _ in stack):
                skip_depth = indent
                dropped += 1
                continue
            kept += 1
        out.append(line)
    open(dst, "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
    return kept, dropped


for stance in ("Stand", "Crouch", "Prone"):
    src = os.path.join(KE, "WP_KE100_%s_carry.txa" % stance)
    dst = os.path.join(KE, "WP_KE100_%s_carryArms.txa" % stance)
    k, d = filter_txa(src, dst)
    print("%s: kept %d nodes' keys, dropped %d" % (os.path.relpath(dst, ROOT), k, d))
