"""Points the camera's player anim set (Anims/WarPhotographer/WP_Camera_Player.asi) at the merged KE-100 locomotion
clips listed in Anims/WarPhotographer/KE100/Loco/lines.txt (made by make_ke100_locomotion.py and registered in
Workbench, so each .anm has a .meta with its GUID). Lines whose clip isn't built yet are left alone.

Usage (repo root): python tools/anim/ke100/apply_ke100_locomotion.py
"""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
LOCO = os.path.join(ROOT, "Anims", "WarPhotographer", "KE100", "Loco")
ASI = os.path.join(ROOT, "Anims", "WarPhotographer", "WP_Camera_Player.asi")

s = open(ASI, encoding="utf-8", newline="").read()
done = missing = 0
for row in open(os.path.join(LOCO, "lines.txt"), encoding="utf-8"):
    if not row.strip():
        continue
    line, clip = row.split()
    meta = os.path.join(LOCO, clip + ".anm.meta")
    if not os.path.exists(os.path.join(LOCO, clip + ".anm")) or not os.path.exists(meta):
        missing += 1
        continue
    guid = re.search(r"\{[0-9A-F]{16}\}", open(meta, encoding="utf-8").read()).group(0)
    res = "%sAnims/WarPhotographer/KE100/Loco/%s.anm" % (guid, clip)
    pat = re.compile(r'(AnimSetInstanceSource_Line "' + re.escape(line) + r'" \{\r?\n\s*Resource ")[^"]*(")')
    s, n = pat.subn(lambda m: m.group(1) + res + m.group(2), s)
    done += n
open(ASI, "w", encoding="utf-8", newline="").write(s)
print("pointed %d lines at merged clips, %d not built yet" % (done, missing))
