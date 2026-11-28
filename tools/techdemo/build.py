#!/usr/bin/env python3
"""Build m0_techdemo: write the .map, compile it, and pack it.

    tools/techdemo/build.py                  # map, bsp, vis, light, pk3
    tools/techdemo/build.py --fast           # rough vis and light, for trying things
    tools/techdemo/build.py --install "/mnt/d/Medal of Honor/orch-test/home/main"

The compilers are MOH:AA's own, from the MOHTools release (Q3map.exe for the
bsp and vis, MOHlight.exe for the light), run through WSL's interop. They read
the game's shaders and textures from the paks in a game folder: every pak in
the game's main, so the map is compiled against the mods that are installed
(their shaders' surface flags and light, their textures' colours). The game
skips what it cannot parse in a shader file, the compilers stop: HRRTM's
scripts/new_opelgray.shader starts with a stray "}". So they get a folder of
their own, hard links to the game's paks (no copy) and one more pak, sorting
last, with a repaired copy of each shader file they would stop at:

    <game>/techdemo-build/main/*.pk3
    <game>/techdemo-build/main/zzzzzzzzzzzzzzzzzzzz-techdemo-shaderfix.pk3

The pk3 (build/techdemo/zzzzzzzzz-opm-techdemo.pk3) holds the bsp, what is in
pak/ (the map's script, its precache, its water) and the benchmark lap's
length (maps/m0_techdemo_bench.scr). Nothing in it is retail or from a mod.

MOHAA_GAME (default /mnt/d/Medal of Honor) is the game folder, MOHTOOLS
(default /mnt/d/MOHTools-master) the tools.
"""

import argparse
import io
import os
import re
import shutil
import subprocess
import sys
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)

import techdemo  # noqa: E402
import ground  # noqa: E402


def retail_image(shader):
    """The picture the game draws a texture with (the texture pack's, where
    it has one), as a PIL image."""
    sys.path.insert(0, os.path.join(REPO, "tools", "lamps"))
    import lamps
    from PIL import Image
    path = lamps.shader_image("textures/" + shader) or ("textures/" + shader)
    base = re.sub(r"\.(tga|jpg)$", "", path, flags=re.I)
    for ext in (".dds", ".tga", ".jpg"):
        data = lamps.read(base + ext)
        if data:
            try:
                return Image.open(io.BytesIO(data))
            except Exception:  # noqa: BLE001
                continue
    return None

GAME = os.environ.get("MOHAA_GAME", "/mnt/d/Medal of Honor")
TOOLS = os.environ.get("MOHTOOLS", "/mnt/d/MOHTools-master")
PAK = "zzzzzzzzz-opm-techdemo.pk3"
SHADERFIX = "zzzzzzzzzzzzzzzzzzzz-techdemo-shaderfix.pk3"
RETAIL = {"Pak0.pk3", "Pak1.pk3", "Pak2.pk3", "Pak3.pk3", "Pak4.pk3", "Pak5.pk3", "Pak6EnUk.pk3"}
IMAGE_EXTS = (".tga", ".jpg", ".dds")
# paks the compilers don't get. The trees pak swaps the static trees and
# bushes for meshes many times denser, and MOHlight lights a static model
# vertex by vertex: 136 of its pines made the light pass 16 minutes longer.
# Lit as the retail trees, as every retail map was, the game draws the new
# trees over them just the same.
COMPILE_WITHOUT = {"zzzzzzzzz-opm-trees.pk3"}


def winpath(p):
    return subprocess.check_output(["wslpath", "-w", p], text=True).strip()


def shader_tokens(text):
    """(start, end, token) of each token, comments skipped, as the compilers read them."""
    for m in re.finditer(r'//[^\n]*|/\*.*?\*/|"[^"]*"|[{}]|[^\s{}]+', text, re.S):
        if not m.group().startswith(("//", "/*")):
            yield m.start(), m.end(), m.group()


def repair_shader(text):
    """The text with the braces the compilers would stop at taken out (a brace
    between shaders), or None when there are none."""
    cut, depth, prev = [], 0, None
    for a, b, t in shader_tokens(text):
        if t == "{":
            if depth == 0 and (prev is None or prev in "{}"):
                cut.append((a, b))
                continue
            depth += 1
        elif t == "}":
            if depth == 0:
                cut.append((a, b))
                continue
            depth -= 1
        prev = t
    for a, b in reversed(cut):
        text = text[:a] + text[b:]
    return text if cut else None


def shader_images(text):
    """{shader name: [the images it names]} for a shader file."""
    out, name, depth, key = {}, None, 0, None
    for _, _, t in shader_tokens(text):
        if t == "{":
            depth += 1
        elif t == "}":
            depth = max(depth - 1, 0)
        elif depth == 0:
            name = t.lower()
            out[name] = []
        elif key:
            if name and not t.startswith("$"):
                out[name].append(t.lower())
            key = None
        else:
            key = t.lower() in ("qer_editorimage", "map", "clampmap")
    return out


def gamedir(used, extra=None):
    """The compilers' own game folder: the game's paks, and one more pak that
    sorts last with what the compilers need instead of the mods' files.

    Shader files the compilers stop at are repaired. And the retail image goes
    in for each of the map's textures a mod replaces: the compilers turn a
    face's texture scale into coordinates by the image's size, so a texture
    pack's images four times the size would make the textures four times as
    big. Compiled against the retail sizes, as every retail map was, the
    game draws the mod's images at the retail scale, only sharper."""
    d = os.path.join(GAME, "techdemo-build")
    main = os.path.join(d, "main")
    os.makedirs(os.path.join(main, "maps"), exist_ok=True)
    paks = sorted((p for p in os.listdir(os.path.join(GAME, "main"))
                   if p.lower().endswith(".pk3") and p != PAK and p.lower() not in COMPILE_WITHOUT), key=str.lower)
    for p in os.listdir(main):
        if p.lower().endswith(".pk3") and p not in paks and p != SHADERFIX:
            os.remove(os.path.join(main, p))
    shaders, images, images_of = {}, {}, {}
    for p in paks:
        src, dst = os.path.join(GAME, "main", p), os.path.join(main, p)
        if not os.path.exists(dst) or os.stat(dst).st_ino != os.stat(src).st_ino:
            if os.path.exists(dst):
                os.remove(dst)
            os.link(src, dst)
        with zipfile.ZipFile(src) as z:
            for n in z.namelist():
                base, ext = os.path.splitext(n.lower())
                if base.startswith("scripts/") and ext == ".shader":
                    text = z.read(n).decode("latin-1")
                    # a later pak's file of the same name is the one read
                    shaders[n.lower()] = (p, n, repair_shader(text))
                    images_of.update(shader_images(text))
                elif base.startswith("textures/") and ext in IMAGE_EXTS:
                    images.setdefault(base, []).append((p, n, ext))
    want = set()
    for t in used:
        t = "textures/" + t.lower()
        want.add(t)
        want.update(os.path.splitext(i)[0] for i in images_of.get(t, []))
    with zipfile.ZipFile(os.path.join(main, SHADERFIX), "w", zipfile.ZIP_DEFLATED) as z:
        # the map's own shaders and pictures (the ground's decals): the
        # compilers need their surface flags and sizes
        for path, data in (extra or {}).items():
            z.writestr(path, data)
        for p, n, text in shaders.values():
            if text is not None:
                print("  repaired for the compilers: %s (%s)" % (n, p))
                z.writestr(n, text.encode("latin-1"))
        swapped = 0
        for base in sorted(want):
            have = images.get(base, [])
            retail = [(p, n, e) for p, n, e in have if p in RETAIL]
            mods = {e: n for p, n, e in have if p not in RETAIL}
            if not retail or not mods:
                continue
            by_ext = {e: (p, n) for p, n, e in retail}
            for ext, n in mods.items():
                if ext in by_ext:
                    p, rn = by_ext[ext]
                    with zipfile.ZipFile(os.path.join(GAME, "main", p)) as r:
                        z.writestr(n, r.read(rn))
                elif ext != ".dds":
                    p, rn = next((by_ext[e] for e in (".tga", ".jpg") if e in by_ext), (None, None))
                    if p:
                        from PIL import Image
                        with zipfile.ZipFile(os.path.join(GAME, "main", p)) as r:
                            im = Image.open(io.BytesIO(r.read(rn)))
                        buf = io.BytesIO()
                        im.convert("RGBA" if ext == ".tga" else "RGB").save(buf, "TGA" if ext == ".tga" else "JPEG", quality=95)
                        z.writestr(n, buf.getvalue())
            swapped += 1
    print("compiling against %d paks; %d of the map's textures at their retail size" % (len(paks), swapped))
    return d


def big_mohlight(d):
    """A copy of MOHlight.exe in the compilers' folder with room for 256
    lightmaps instead of 170 (mohlight_patch.py); the biomes need more."""
    import mohlight_patch
    src = os.path.join(TOOLS, "MOHlight.exe")
    dst = os.path.join(d, "MOHlight_bigmap.exe")
    if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
        mohlight_patch.patch(src, dst)
        print("  made %s (room for 256 lightmaps)" % dst)
    return dst


PATCH_RE = re.compile(r"// brush \d+\n\{\n patchDef2\n.*?\n \}\n\}\n", re.S)


def light_starts(d, mapfile, fast):
    """Whether MOHlight gets past its start on this map: compiled (bsp and
    vis), then MOHlight stopped at 1%. False if it stops with 'Mesh lightmap
    miscount' (it and Q3map size some patch's lightmap differently)."""
    wg, wm = winpath(d) + "\\", winpath(mapfile)
    p = subprocess.Popen([big_mohlight(d), "-nocurveshadows"] + fast + ["-gamedir", wg, wm],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    buf, ok = "", True
    while True:
        c = p.stdout.read(64)
        if not c:
            break
        buf += c.decode("latin1")
        if "miscount" in buf:
            ok = False
            break
        done = re.findall(r"(\d+)% complete", buf)
        if done and int(done[-1]) >= 1:
            break
    subprocess.run(["taskkill.exe", "/IM", os.path.basename(big_mohlight(d)), "/F"], capture_output=True)
    p.kill()
    return ok


NAME_PROBE = "m0_tdprobe"


def patch_key(block):
    """A patch's shader and first row of points: names it across builds."""
    ls = block.split("\n")
    return ls[4].strip() + " " + ls[7].strip()


def drop_known_patches(text, known):
    """The map text less the patches an earlier build found MOHlight can't
    light (saves the half-hour hunt when the same decal comes out again)."""
    if not os.path.exists(known):
        return text
    bad = set(l.rstrip("\n") for l in open(known) if l.strip())
    out, last = [], 0
    for m_ in PATCH_RE.finditer(text):
        if patch_key(text[m_.start():m_.end()]) in bad:
            out.append(text[last:m_.start()])
            last = m_.end()
            print("  left out a patch an earlier build found MOHlight can't light")
    out.append(text[last:])
    return "".join(out)


def drop_bad_patches(d, text, fast, log, known=None):
    """The map text less any patch MOHlight can't light ('Mesh lightmap
    miscount', which stops the whole light pass): found by halving the
    patches on a probe copy until one is left. A ground decal now and then
    (2026-11-28: a splat on a steep slope); losing one is nothing."""
    probe = os.path.join(d, "main", "maps", NAME_PROBE + ".map")
    wg = winpath(d) + "\\"

    def ok_with(keep, spans):
        out, last = [], 0
        for i, (a, b) in enumerate(spans):
            if i not in keep:
                out.append(text[last:a])
                last = b
        out.append(text[last:])
        with open(probe, "w") as f:
            f.write("".join(out))
        wm = winpath(probe)
        subprocess.run([os.path.join(TOOLS, "Q3map.exe"), "-nomerge", "-gamedir", wg, wm], capture_output=True)
        subprocess.run([os.path.join(TOOLS, "Q3map.exe"), "-vis", "-fast", "-gamedir", wg, wm], capture_output=True)
        return light_starts(d, probe, fast)

    while True:
        spans = [(m_.start(), m_.end()) for m_ in PATCH_RE.finditer(text)]
        if ok_with(set(range(len(spans))), spans):
            return text
        cand = list(range(len(spans)))
        while len(cand) > 1:
            half = cand[:len(cand) // 2]
            cand = cand[len(cand) // 2:] if ok_with(set(half), spans) else half
        a, b = spans[cand[0]]
        msg = "dropped a patch MOHlight can't light: " + text[a:b].split("\n")[4].strip() + " " + text[a:b].split("\n")[7][:60]
        print("  " + msg)
        with open(log, "a") as f:
            f.write(msg + "\n")
        if known:
            with open(known, "a") as f:
                f.write(patch_key(text[a:b]) + "\n")
        text = text[:a] + text[b:]


def run(exe, args, log):
    t = time.time()
    p = subprocess.run([exe if os.path.isabs(exe) else os.path.join(TOOLS, exe)] + args, capture_output=True, text=True, errors="replace")
    out = p.stdout + p.stderr
    with open(log, "a") as f:
        f.write("==== %s %s\n%s\n" % (exe, " ".join(args), out))
    # progress lines are carriage-return soup; keep the rest
    lines = [l for l in out.replace("\r", "\n").split("\n") if l.strip() and "% complete" not in l and not l.startswith("entering ")]
    bad = [l for l in lines if re.search(r"ERROR|LEAK|leaked|WARNING|not found|couldn't", l, re.I)]
    print("  %s %s: %.0f s" % (exe, args[0] if args[0].startswith("-") else "", time.time() - t))
    for l in bad[:25]:
        print("    " + l)
    if p.returncode != 0 or any("ERROR" in l for l in bad):
        sys.exit("%s failed; the log is %s" % (exe, log))
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fast", action="store_true", help="rough vis and light")
    ap.add_argument("--no-light", action="store_true", help="skip the light pass (fullbright test)")
    ap.add_argument("--install", help="copy the pk3 into this main folder")
    ap.add_argument("--out", default=os.path.join(REPO, "build", "techdemo"))
    a = ap.parse_args()

    os.makedirs(a.out, exist_ok=True)
    log = os.path.join(a.out, "compile.log")
    open(log, "w").close()

    name = techdemo.NAME
    m = techdemo.build()
    text = m.text()
    known = os.path.join(a.out, "bad_patches.txt")
    text = drop_known_patches(text, known)
    # a face line ends in: ) texture xoff yoff rot xscale yscale ...
    print("making the ground's decal pictures from the game's textures")
    made = ground.make_textures(retail_image)
    d = gamedir(set(re.findall(r"\) (\S+) -?[\d.]+ -?[\d.]+ ", text)), made)
    mapfile = os.path.join(d, "main", "maps", name + ".map")
    with open(mapfile, "w") as f:
        f.write(text)
    shutil.copy(mapfile, os.path.join(a.out, name + ".map"))
    print("%s: %d entities, %d world brushes" % (name, len(m.ents), len(m.world.brushes)))

    wg, wm = winpath(d) + "\\", winpath(mapfile)
    fast = ["-fast"] if a.fast else []
    # -nomerge: merged coplanar faces (a flat stretch of ground) came out as
    # faces the compiler couldn't triangulate, and dropped (holes)
    run("Q3map.exe", ["-v", "-nomerge", "-gamedir", wg, wm], log)
    run("Q3map.exe", ["-vis", "-v"] + fast + ["-gamedir", wg, wm], log)
    if not a.no_light:
        if not light_starts(d, mapfile, fast):
            text = drop_bad_patches(d, text, fast, log, known)
            with open(mapfile, "w") as f:
                f.write(text)
            shutil.copy(mapfile, os.path.join(a.out, name + ".map"))
            run("Q3map.exe", ["-v", "-nomerge", "-gamedir", wg, wm], log)
            run("Q3map.exe", ["-vis", "-v"] + fast + ["-gamedir", wg, wm], log)
        # -nocurveshadows: the only patches are the ground's decals, whose
        # see-through squares would otherwise shadow the ground under them
        run(big_mohlight(d), ["-v", "-nocurveshadows"] + fast + ["-gamedir", wg, wm], log)

    bsp = os.path.join(d, "main", "maps", name + ".bsp")
    pk3 = os.path.join(a.out, PAK)
    with zipfile.ZipFile(pk3, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(bsp, "maps/%s.bsp" % name)
        z.writestr("maps/%s_bench.scr" % name, techdemo.bench_script(m.bench_lap))
        for path, data in made.items():
            z.writestr(path, data)
        pak = os.path.join(HERE, "pak")
        for root, _, files in os.walk(pak):
            for fn in files:
                p = os.path.join(root, fn)
                z.write(p, os.path.relpath(p, pak).replace(os.sep, "/"))
    print("%s (%.1f MB)" % (pk3, os.path.getsize(pk3) / 1e6))
    if a.install:
        dst = os.path.join(a.install, PAK)
        shutil.copy(pk3, dst)
        print("installed: " + dst)


if __name__ == "__main__":
    main()
