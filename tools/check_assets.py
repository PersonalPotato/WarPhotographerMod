"""Checks the mod's game resources before they reach Workbench, and can fix resource references.

Plain Python 3.8+, no packages, so it runs in CI, in a cloud session and on the PC. It catches the problems that cost
PR 19 several Workbench round trips:

  * a resource with no .meta (Workbench gives it a new GUID on every checkout, and references to it break);
  * a .meta that doesn't list all six platforms (PC, XBOX_ONE, XBOX_SERIES, PS4, PS5, HEADLESS);
  * a .meta whose Name doesn't match the file it sits next to (moved or copied without re-registering);
  * the same GUID in two .meta files;
  * a source with no built result: an .fbx with no .xob or .anm, a texture with no .edds, a .txa with no .anm;
  * a reference to one of our own files by path only, with no {GUID} (the material renders black), or with a GUID that
    belongs to another file;
  * a model .meta for an FBX with bones that lacks ExportSkinning 1 / ExportSceneHierarchy 1 (the bones are dropped);
  * collider SurfaceProperties that aren't a .physmat (Workbench's default, material/metal.gamemat, doesn't exist).

Usage:
  python tools/check_assets.py                 check the whole addon (exit 1 on any error)
  python tools/check_assets.py --fix-refs      also rewrite path-only and stale references to our own files with the
                                               GUID from their .meta (run after registering textures, before models)
  python tools/check_assets.py --fix-platforms  add the missing platforms to a .meta whose PC configuration is empty
                                               (prefabs, configs, materials); others must be re-registered
  python tools/check_assets.py --fix-meta       set ExportSkinning/ExportSceneHierarchy on models with bones and replace
                                               non-.physmat collider surfaces with --physmat (default metal); the
                                               model must be rebuilt afterwards (tools/ingest.ps1 does that)
  python tools/check_assets.py --root <addon>  check another checkout or worktree

Vanilla references ({GUID}path where the path isn't in this addon) are left alone: their GUIDs come from the game.
"""

import argparse
import os
import re
import sys

PLATFORMS = ("PC", "XBOX_ONE", "XBOX_SERIES", "PS4", "PS5", "HEADLESS")

# Folders that hold game resources. tools/, docs/ and scripts/ are not resources (scripts are compiled, not registered).
RESOURCE_DIRS = ("Assets", "Anims", "Configs", "Prefabs", "UI", "Sounds", "Language", "worlds", "Worlds", "Missions")

# Source files Workbench imports into another file. They don't get a .meta of their own; the built file does.
#   source extension -> built extensions (any one of them is enough)
SOURCES = {
    ".fbx": (".xob", ".anm"),
    ".png": (".edds",),
    ".tga": (".edds",),
    ".tif": (".edds",),
    ".tiff": (".edds",),
    ".dds": (".edds",),
    ".txa": (".anm",),
}
# Intermediate or editor files that sit next to sources and need nothing.
IGNORED = (".txo", ".blend", ".blend1", ".md", ".txt", ".jpg", ".jpeg", ".py")

# Text resources whose references are checked (and fixed by --fix-refs). .meta files are included for MaterialAssigns.
TEXT_RESOURCES = (".emat", ".et", ".conf", ".asi", ".ast", ".agr", ".aw", ".layout", ".imageset", ".ent", ".meta",
                  ".physmat", ".pap", ".siga", ".afx", ".acp", ".ptc", ".bt", ".asy")

GUID_NAME = re.compile(r'^\s*Name\s+"\{([0-9A-F]{16})\}([^"]+)"', re.M)
# A quoted resource reference: optional {GUID}, then a relative path with a known resource extension.
REF = re.compile(r'"(\{([0-9A-Fa-f]{16})\})?([A-Za-z0-9_][A-Za-z0-9_ ./-]*\.(?:edds|emat|xob|et|conf|anm|asi|ast|agr|aw|'
                 r'physmat|layout|imageset|ent|pap|siga|afx|acp|ptc|bt|asy|gamemat))"')
PLATFORM_LINE = re.compile(r'^\s*\w+ResourceClass\s+(\w+)', re.M)


class Report:
    def __init__(self):
        self.errors = []
        self.warnings = []
        self.fixed = []

    def error(self, path, msg):
        self.errors.append("%s: %s" % (path, msg))

    def warn(self, path, msg):
        self.warnings.append("%s: %s" % (path, msg))


def rel(root, path):
    return os.path.relpath(path, root).replace(os.sep, "/")


def walk_resources(root):
    for top in RESOURCE_DIRS:
        base = os.path.join(root, top)
        if not os.path.isdir(base):
            continue
        for dirpath, _, files in os.walk(base):
            for name in files:
                yield os.path.join(dirpath, name)


def read_text(path):
    with open(path, "r", encoding="utf-8", errors="replace", newline="") as f:
        return f.read()


SIMPLE_PC = re.compile(r'^( *)(\w+ResourceClass) PC \{\r?\n *\}\r?\n', re.M)


def add_platforms(text, missing):
    """Adds "<Class> <platform> : PC {}" for each missing platform, when the PC configuration is empty. Returns the new
    text, or None if the .meta is not that simple (a model or texture meta has per-platform settings)."""
    m = SIMPLE_PC.search(text)
    if not m or "Common" in text:
        return None
    indent, cls = m.group(1), m.group(2)
    newline = "\r\n" if "\r\n" in text else "\n"
    lines = "".join("%s%s %s : PC {%s%s}%s" % (indent, cls, p, newline, indent, newline) for p in missing)
    # Insert after the last existing configuration, keeping platform order for the ones already there.
    end = text.rfind(newline + indent[:-1] + "}" + newline + "}")
    if end < 0:
        return None
    return text[:end + len(newline)] + lines + text[end + len(newline):]


def load_metas(root, report, fix_platforms=False):
    """Returns {guid: relpath} and {relpath_lower: guid} from every .meta under the resource folders."""
    by_guid = {}
    by_path = {}
    for path in walk_resources(root):
        if not path.endswith(".meta"):
            continue
        rpath = rel(root, path)
        target = rpath[:-len(".meta")]
        text = read_text(path)
        m = GUID_NAME.search(text)
        if not m:
            report.error(rpath, "no Name \"{GUID}path\" line")
            continue
        guid, name = m.group(1), m.group(2)
        if name.lower() != target.lower():
            report.error(rpath, "Name points at %s, but the file is %s (moved or copied without re-registering?)"
                         % (name, target))
        if guid in by_guid:
            report.error(rpath, "GUID {%s} is also used by %s" % (guid, by_guid[guid]))
        by_guid[guid] = target
        by_path[target.lower()] = guid

        platforms = set(PLATFORM_LINE.findall(text))
        missing = [p for p in PLATFORMS if p not in platforms]
        if missing and fix_platforms:
            fixed = add_platforms(text, missing)
            if fixed is not None:
                with open(path, "w", encoding="utf-8", newline="") as f:
                    f.write(fixed)
                report.fixed.append("%s: added %s" % (rpath, ", ".join(missing)))
                missing = []
        if missing:
            report.error(rpath, "missing platform configurations: %s (every .meta needs all six; run --fix-platforms, "
                                "or re-register it in Workbench if it has per-platform settings)" % ", ".join(missing))
    return by_guid, by_path


def check_files(root, by_path, report):
    existing = {rel(root, p).lower() for p in walk_resources(root)}
    for path in walk_resources(root):
        rpath = rel(root, path)
        stem, ext = os.path.splitext(rpath)
        ext = ext.lower()
        if ext == ".meta" or ext in IGNORED:
            continue
        if ext in SOURCES:
            built = [stem + b for b in SOURCES[ext]]
            have = [b for b in built if b.lower() in existing]
            if not have:
                report.error(rpath, "not imported: no %s next to it. Register it in Workbench (tools/ingest.ps1) and "
                                    "commit what it builds" % " or ".join(os.path.basename(b) for b in built))
            continue
        if rpath.lower() not in by_path:
            report.error(rpath, "no .meta: register it in Workbench and commit the .meta, or every checkout gets a "
                                "new GUID")


def check_refs(root, by_guid, by_path, report, fix):
    for path in walk_resources(root):
        rpath = rel(root, path)
        if os.path.splitext(path)[1].lower() not in TEXT_RESOURCES:
            continue
        text = read_text(path)
        changed = [False]

        def repl(m):
            guid, ref_path = m.group(2), m.group(3)
            ours = by_path.get(ref_path.lower())
            own_file = os.path.exists(os.path.join(root, ref_path))
            if guid:
                guid = guid.upper()
                if guid in by_guid:
                    if by_guid[guid].lower() != ref_path.lower():
                        report.error(rpath, "{%s} is %s, not %s" % (guid, by_guid[guid], ref_path))
                    return m.group(0)
                if ours and ours != guid:
                    if fix:
                        changed[0] = True
                        report.fixed.append("%s: %s -> {%s}" % (rpath, ref_path, ours))
                        return '"{%s}%s"' % (ours, ref_path)
                    report.error(rpath, "stale GUID {%s} for %s; its .meta says {%s} (run --fix-refs)"
                                 % (guid, ref_path, ours))
                elif own_file and not ours:
                    report.error(rpath, "%s is in this addon but has no .meta" % ref_path)
                return m.group(0)
            # Path only, no GUID.
            if ours:
                if fix:
                    changed[0] = True
                    report.fixed.append("%s: %s -> {%s}" % (rpath, ref_path, ours))
                    return '"{%s}%s"' % (ours, ref_path)
                report.error(rpath, "%s is referenced by path only; it needs its GUID ({%s}, run --fix-refs)"
                             % (ref_path, ours))
            elif own_file or ref_path.lower().startswith(own_prefixes(root)):
                report.error(rpath, "%s is referenced by path only and has no .meta yet: register it first, then run "
                                    "--fix-refs" % ref_path)
            else:
                report.warn(rpath, "%s is referenced by path only; if it is a vanilla file, copy its {GUID} from "
                                   "Workbench or Arma-Reforger-Samples" % ref_path)
            return m.group(0)

        new_text = REF.sub(repl, text)
        if fix and changed[0]:
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(new_text)


_prefix_cache = {}


def own_prefixes(root):
    """Path prefixes that belong to this addon (Assets/Items/WarPhotographer/ and the like), lower case."""
    if root not in _prefix_cache:
        prefixes = set()
        for path in walk_resources(root):
            parts = rel(root, path).split("/")
            for i, part in enumerate(parts):
                if part == "WarPhotographer":
                    prefixes.add("/".join(parts[:i + 1]).lower() + "/")
                    break
        _prefix_cache[root] = tuple(sorted(prefixes)) or ("\0",)
    return _prefix_cache[root]


DEFAULT_PHYSMAT = "{439C1A3B5A3C7EE6}Common/Materials/Physics/metal.physmat"
PC_FBX = re.compile(r'^( *)FBXResourceClass PC \{\r?\n', re.M)
SURFACE = re.compile(r'(SurfaceProperties \{\s*\n\s*)"([^"]*)"')


def fbx_has_bones(path):
    """True if a binary or ASCII FBX has skeleton nodes (bones). Cheap: looks for the LimbNode attribute type."""
    try:
        with open(path, "rb") as f:
            return b"LimbNode" in f.read()
    except OSError:
        return False


def check_model_metas(root, report, fix, physmat):
    """Model .meta settings Workbench's defaults get wrong. Returns the FBX files whose .meta was changed."""
    changed = []
    for path in walk_resources(root):
        if not path.endswith(".xob.meta"):
            continue
        rpath = rel(root, path)
        fbx = path[:-len(".xob.meta")] + ".fbx"
        text = read_text(path)
        new = text
        newline = "\r\n" if "\r\n" in text else "\n"

        pc = PC_FBX.search(new)
        if pc and os.path.exists(fbx) and fbx_has_bones(fbx):
            block_end = new.find(newline + pc.group(1) + "}", pc.end())
            block = new[pc.end():block_end if block_end > 0 else len(new)]
            missing = [k for k in ("ExportSkinning", "ExportSceneHierarchy")
                       if not re.search(r'^\s*%s 1\s*$' % k, block, re.M)]
            if missing:
                if fix:
                    indent = pc.group(1) + " "
                    for k in missing:
                        new = re.sub(r'^\s*%s \d\s*\r?\n' % k, "", new, count=1, flags=re.M)
                    pc = PC_FBX.search(new)
                    lines = "".join("%s%s 1%s" % (indent, k, newline) for k in ("ExportSkinning", "ExportSceneHierarchy")
                                    if k in missing)
                    new = new[:pc.end()] + lines + new[pc.end():]
                    report.fixed.append("%s: set %s" % (rpath, ", ".join(k + " 1" for k in missing)))
                else:
                    report.error(rpath, "the FBX has bones but the PC configuration lacks %s, so the bones are dropped "
                                        "(run --fix-meta, then rebuild)" % ", ".join(k + " 1" for k in missing))

        def surface(m):
            value = m.group(2)
            if value.lower().endswith(".physmat"):
                return m.group(0)
            if fix:
                report.fixed.append("%s: collider surface %s -> %s" % (rpath, value or "(empty)", physmat))
                return m.group(1) + '"%s"' % physmat
            report.error(rpath, "collider surface %s is not a .physmat (Workbench's default doesn't exist; run "
                                "--fix-meta, then rebuild)" % (value or "(empty)"))
            return m.group(0)

        new = SURFACE.sub(surface, new)
        if fix and new != text:
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(new)
            changed.append(rel(root, fbx))
    return changed


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                        help="addon folder (the one with addon.gproj); default: this checkout")
    parser.add_argument("--fix-refs", action="store_true",
                        help="rewrite path-only and stale references to our own files with their GUID")
    parser.add_argument("--fix-platforms", action="store_true",
                        help="add missing platform configurations to simple .meta files (empty PC configuration)")
    parser.add_argument("--fix-meta", action="store_true",
                        help="fix model .meta settings (skinning on models with bones, .physmat collider surfaces)")
    parser.add_argument("--physmat", default=DEFAULT_PHYSMAT,
                        help="collider surface for --fix-meta (default: %(default)s)")
    parser.add_argument("--changed-list", help="with --fix-meta: write the FBX files whose .meta changed to this file")
    parser.add_argument("--quiet", action="store_true", help="print errors only")
    args = parser.parse_args(argv)

    root = os.path.abspath(args.root)
    report = Report()
    by_guid, by_path = load_metas(root, report, args.fix_platforms)
    check_files(root, by_path, report)
    check_refs(root, by_guid, by_path, report, args.fix_refs)
    changed = check_model_metas(root, report, args.fix_meta, args.physmat)
    if args.changed_list:
        with open(args.changed_list, "w", encoding="utf-8") as f:
            f.write("".join(c + "\n" for c in changed))

    for line in report.fixed:
        print("FIXED   " + line)
    if not args.quiet:
        for line in report.warnings:
            print("WARNING " + line)
    for line in report.errors:
        print("ERROR   " + line)
    print("check_assets: %d errors, %d warnings, %d fixed, %d .meta files"
          % (len(report.errors), len(report.warnings), len(report.fixed), len(by_guid)))
    return 1 if report.errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
