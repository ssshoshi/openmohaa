"""The maps' hedges as leaves (tools/flora/flora.py; code/renderergl2/tr_hedges.c).

A hedge in the maps is a wall with a picture of leaves on it. The renderer stands
these along it: stretches of hedge a little over WIDTH wide, one tall model each,
of the few heights in HEIGHTS (scaled to what the wall is) and several SHAPES of each,
so that none stands near another of its own.
The wall's own picture stays behind them, the dark inside of the hedge.

A stretch is lumps: rounded masses of growth standing out from the wall by
different amounts, less at a man's height, where the lane is, than over his head.
Close on the wall lies a layer of dense dark clusters; over the lumps stand sprays,
stem in and tip up and out, lit as the lump they are on; along the top loose shoots
stand up out of it. Far off (r_floraLod) fewer, larger ones do.

A field wall's top with leaves painted on it (the bocage's) gets caps instead: leaves
lying on the stone and hanging over its edges, with a sprig here and there no more than
CAP_RISE high, for the player and the enemy see and shoot over it.

Model space: x along the wall, y out from it, z up, the foot at the origin.

The leaves' texture is made from the bush pack's spray atlas when the player has it
(packs.py: read in place, never committed), else from the scanned leaves (paint.py):
four clusters of many sprays laid over each other, the under ones darker, so a card
is a mass of leaves and not a twig; from one for the hollows to one for the lumps' crests.
"""

import math
import os

import numpy as np
from PIL import Image
from scipy import ndimage

import packs
import paint

HEIGHTS = (176, 232, 304, 400, 500)
SHAPES = "abcdef"
WIDTH = 128.0
LOD = 1000.0
CAP_WIDTH = 56.0  # a stretch of what creeps over a field wall's top
CELL = 512  # the atlas: four shades of cluster across, TONES of green down
TONES = 2

RULES = """// OPM (tools/flora/hedges.py): the maps' hedges, walls with a picture of leaves on them,
// that the GL2 renderer stands leaves along (code/renderergl2/tr_hedges.c, r_hedges).
//
//   heights <h>...                     the models there are: bush_hedge_<h><shape>.tik
//   shapes <letters>
//   width <w>                          the stretch of wall one is for
//   hedge <shader> <share>             a hedge, and how much of its height the picture's
//                                      leaves fill (over them it is cut out)
//   capwidth <w>                       the stretch of wall top one of bush_hedgecap_<shape>.tik is for
//   cap <shader>                       a wall's top, for those
// A shader may end in *; the first line that fits counts.

heights %s
shapes %s
width %g
capwidth %g

hedge textures/wilderness/m3l3hedgerow* 0.88
hedge textures/misc_outside/hedgerowsml* 0.88
hedge textures/misc_outside/hedgerow 0.88
hedge textures/misc_outside/hedgerow_culled* 0.88
hedge textures/tanatural/ta_hedgerow* 0.88

cap textures/misc_outside/bocage_fencetop
"""


# --------------------------------------------------------------------------- shape

class Lumps:
    """How far out the hedge stands at (x, z), and which way it faces there."""

    def __init__(self, rng, height):
        self.h = height
        self.c = []
        # scattered, of every size, no rows: each as far from the others as it can be of a
        # few tries; each lump one tone of green, as if another shrub grew there
        for _ in range(int(round(height * WIDTH / 2900.0)) + 2):
            tries = [(rng.uniform(-WIDTH * 0.68, WIDTH * 0.68), rng.uniform(0.0, height)) for _ in range(5)]
            x, z = max(tries, key=lambda t: min([math.hypot(t[0] - c[0], t[1] - c[1]) - c[2] * 0.5 for c in self.c] or [0]))
            self.c.append((x, z, rng.uniform(26, 78), rng.uniform(0.45, 1.3), int(rng.random() < 0.38)))

    def reach(self, z):
        """The most it may stand out: at the foot some, at a man's height little, above more,
        drawn in again to the top."""
        pts = ((0, 24), (30, 22), (70, 19), (105, 32), (150, 52), (max(self.h * 0.75, 160), 54), (max(self.h, 180), 30))
        return float(np.interp(z, [p[0] for p in pts], [p[1] for p in pts]))

    def at(self, x, z):
        best, n, tone = 0.12, np.array([0.0, 1.0, 0.15]), 0
        for cx, cz, r, k, own in self.c:
            dx, dz = (x - cx) / r, (z - cz) / r
            d2 = dx * dx + dz * dz
            if d2 < 1.0:
                y = math.sqrt(1.0 - d2) * k
                if y > best:
                    best, n, tone = y, np.array([dx, max(math.sqrt(1.0 - d2), 0.2), dz]), own
        # (how far up the lumps, too: 0 in a hollow between them, 1 on the crest of one)
        return best * self.reach(z), n / np.linalg.norm(n), min(best, 1.0) + float(np.interp(z, (60, 150), (0.22, 0.0))), tone


def card(mesh, base, d, side, length, width, cell, nrm, droop, bend=1):
    """One cluster: from base along d, across side, its tip drooping. cell: of the atlas."""
    u0, v0, du, dv = (cell & 3) * 0.25, (cell >> 2) / TONES, 0.25, 1.0 / TONES
    verts, tris = [], []
    m = 0.012
    for i in range(bend + 1):
        t = i / bend
        p = base + d * (length * t) - np.array([0, 0, 1.0]) * (droop * length * t * t)
        for s in (-1.0, 1.0):
            n = nrm + side * (0.35 * s)
            verts.append((p + side * (width * 0.5 * s), n / np.linalg.norm(n),
                          (u0 + du * (m + (1 - 2 * m) * (0.5 + 0.5 * s)), v0 + dv * (m + (1 - 2 * m) * (1.0 - t)))))
    for i in range(bend):
        a = i * 2
        tris += [(a, a + 2, a + 1), (a + 1, a + 2, a + 3)]
    mesh.add(verts, tris)


def _norm(v):
    return v / max(np.linalg.norm(v), 1e-9)


def shade(rng, crest):
    """The cluster of the texture for so far up a lump: they go from dark to light."""
    c = crest + rng.normal(0.0, 0.16)
    return 3 if c < 0.34 else 0 if c < 0.62 else 1 if c < 0.88 else 2


def _layer(mesh, rng, lumps, height, step, size, kind, bend):
    """A layer over the whole stretch, a card about every step units, jittered."""
    rows = max(2, int(round(height / step)))
    # (on past its own width to either side, in among the next one's: no seam between them)
    span = WIDTH * 1.3
    cols = max(2, int(round(span / step)))
    for r in range(rows):
        for c in range(cols):
            x = (c + rng.uniform(0.1, 0.9) + (0.5 if r & 1 else 0.0)) / cols * span - span * 0.5
            x = (x + span * 0.5) % span - span * 0.5
            z = (r + rng.uniform(0.05, 0.95)) / rows * height * 0.97
            y, n, crest, tone = lumps.at(x, z)
            s = size * rng.uniform(0.75, 1.35)
            if kind == "inner":
                # flat on the wall, any way up, dark
                a = rng.uniform(-1.0, 1.0)
                d = np.array([math.sin(a), 0.12, math.cos(a)])
                side = _norm(np.cross(d, np.array([0.0, 1.0, 0.0])))
                base = np.array([x, min(4.0 + 0.3 * y, 9.0), z]) - d * s * 0.5
                card(mesh, base, _norm(d), side, s, s, 3 + 4 * tone, _norm(n * 0.5 + np.array([0, 0.8, 0.2])), 0.0, bend)
                continue
            # stem in, tip up and out over the lump: turned a little to every side
            a = rng.normal(0.0, 0.8)
            lean = rng.uniform(0.15, 0.55)
            d = _norm(np.array([math.sin(a), 0.0, math.cos(a)]) + n * lean)
            face = _norm(n + rng.normal(0.0, 0.30, 3))
            side = _norm(np.cross(d, face))
            base = np.array([x, max(y - 0.30 * s * lean - 3.0, 2.0), z]) - d * s * 0.42
            lit = _norm(n * 0.8 + np.array([0.0, 0.25, 0.35]))
            card(mesh, base, d, side, s, s * rng.uniform(0.85, 1.05), shade(rng, crest) + 4 * tone, lit, rng.uniform(0.05, 0.3), bend)


def _top(mesh, rng, rise, height, step, size, bend):
    """The crown: clusters over the edge to both sides of the wall, and shoots up out of it."""
    n = max(3, int(round(WIDTH / step)))
    for k in range(n * 3):
        x = (k / 3.0 + rng.uniform(0, 0.33)) / n * WIDTH - WIDTH * 0.5
        t = (x / WIDTH + 0.5) * (len(rise) - 1)
        up = float(np.interp(t, range(len(rise)), rise))
        shoot = k % 3 == 2
        out = rng.uniform(-14.0, 20.0)
        s = size * (rng.uniform(0.7, 1.0) if shoot else rng.uniform(0.95, 1.25))
        yaw = rng.uniform(0, math.pi) if shoot else rng.normal(0.0, 0.7)
        side = np.array([math.cos(yaw), math.sin(yaw), 0.0])
        d = _norm(np.array([rng.normal(0, 0.3), 0.02 * out, 1.0]))
        side = _norm(side - d * side.dot(d))
        base = np.array([x, out, height + up - s * (0.35 if shoot else 0.62)])
        card(mesh, base, d, side, s, s * (0.75 if shoot else 1.0), int(rng.integers(1, 3)) + 4 * int(rng.random() < 0.38),
             _norm(np.array([0.0, 0.25 + 0.02 * out, 0.9])), 0.12, bend)


CAP_RISE = 14.0
UP = np.array([0.0, 0.0, 1.0])


def build_cap(shape, new_mesh):
    """One strip of a wall's top (they lie in pairs, some 20 units wide each, down from
    the ridge), its leaves over both its edges: those on the inner go into the stone."""
    rng = np.random.default_rng(4000 + SHAPES.index(shape))
    meshes = []
    for name, every, size, bend in (("leaves", 1, 25.0, 2), ("leaves_far", 3, 40.0, 1)):
        mesh = new_mesh(name)
        for k in range(0, 30, every):  # lying on it
            a = rng.uniform(0, 2 * math.pi)
            d = _norm(np.array([math.cos(a), math.sin(a), rng.uniform(0.0, 0.3)]))
            up = _norm(np.array([rng.normal(0, 0.4), rng.normal(0, 0.4), 1.0]))
            s = size * rng.uniform(0.75, 1.2)
            p = np.array([(k + rng.uniform(0, 1)) / 30 * CAP_WIDTH * 1.25 - CAP_WIDTH * 0.625,
                          rng.uniform(-8, 8), rng.uniform(1.0, 4.0)])
            card(mesh, p - d * s * 0.5, d, _norm(np.cross(d, up)), s, s, int(rng.choice((0, 1, 1, 2, 3))) + 4 * int(rng.random() < 0.3),
                 up, 0.12, bend)
        for k in range(0, 26, every):  # over its edges, some a long way down
            out = 1.0 if k & 1 else -1.0
            d = _norm(np.array([rng.normal(0, 0.45), out * rng.uniform(0.25, 0.6), -1.0]))
            n = _norm(np.array([rng.normal(0, 0.2), out, 0.4]))
            s = size * rng.uniform(0.6, 1.35)
            p = np.array([(k + rng.uniform(0, 1)) / 26 * CAP_WIDTH * 1.2 - CAP_WIDTH * 0.6, out * rng.uniform(8, 12), rng.uniform(2, 6)])
            card(mesh, p, d, _norm(np.cross(d, n)), s, s, int(rng.choice((0, 0, 1, 2, 3))) + 4 * int(rng.random() < 0.3), n, 0.0, bend)
        for k in range(0, 8, every):  # and up
            s = rng.uniform(0.8, 1.2) * 18.0
            yaw = rng.uniform(0, math.pi)
            d = _norm(np.array([rng.normal(0, 0.4), rng.normal(0, 0.4), 1.0]))
            side = np.array([math.cos(yaw), math.sin(yaw), 0.0])
            p = np.array([rng.uniform(-0.5, 0.5) * CAP_WIDTH, rng.uniform(-7, 7), rng.uniform(0.5, 1.0) * CAP_RISE - s])
            card(mesh, p, d, _norm(side - d * side.dot(d)), s, s, int(rng.integers(1, 3)), UP, 0.1, bend)
        meshes.append(mesh)
    return meshes


def build(height, shape, new_mesh):
    rng = np.random.default_rng(1000 + height * 7 + SHAPES.index(shape))
    lumps = Lumps(rng, height)
    near, far = new_mesh("leaves"), new_mesh("leaves_far")
    # (one top for near and far, or it would change as they do)
    rise = [rng.uniform(-0.12, 0.10) * min(height, 340.0) for _ in range(5)]
    _layer(near, rng, lumps, height, 36.0, 64.0, "inner", 1)
    _layer(near, rng, lumps, height, 21.0, 46.0, "outer", 2)
    _top(near, rng, rise, height, 30.0, 50.0, 2)
    _layer(far, rng, lumps, height, 40.0, 82.0, "outer", 1)
    _top(far, rng, rise, height, 52.0, 70.0, 1)
    return [near, far]


# --------------------------------------------------------------------------- texture

def _sprays(tex):
    """[(rgba float, normal float -1..1)] of single sprays, stem at the foot."""
    f = os.path.join(tex, "bushpack_leaves.tga")
    if os.path.exists(f):
        im = np.asarray(Image.open(f).convert("RGBA"), np.float32)
        im[..., :3] *= 1.25 / packs.BUSH_TONE  # (the tones below are the hedges' own, whatever the bushes')
        nm = np.asarray(Image.open(f[:-4] + "_n.tga").convert("RGB").resize(im.shape[1::-1]), np.float32) / 127.5 - 1.0
        h = im.shape[0] // 2
        # (the top two grow in from the sides, the bottom two up from the foot)
        return [_turn(im[:h, :h], nm[:h, :h], 90), _turn(im[:h, h:], nm[:h, h:], -90),
                (im[h:, :h], nm[h:, :h]), (im[h:, h:], nm[h:, h:])]
    rgba, n = paint.leaf_atlas("LeafSet001", (0.50, 0.62, 0.38), (70, 58, 46), 71, leaf_len=0.17, density=3)
    im, nm = np.asarray(rgba.convert("RGBA"), np.float32), np.asarray(n.convert("RGB"), np.float32) / 127.5 - 1.0
    h = im.shape[0] // 2
    return [(im[y:y + h, x:x + h], nm[y:y + h, x:x + h]) for y in (0, h) for x in (0, h)]


def _turn(rgba, nm, deg):
    """An image and its normal map turned deg counterclockwise, the normals with it."""
    im = Image.fromarray(rgba.clip(0, 255).astype(np.uint8), "RGBA").rotate(deg, Image.BICUBIC)
    n = np.stack([np.asarray(Image.fromarray(nm[..., c]).rotate(deg, Image.BILINEAR)) for c in range(3)], -1)
    a = math.radians(deg)
    # (green is down the image: turning the picture ccw turns (x, down) the same way)
    x, y = n[..., 0].copy(), n[..., 1].copy()
    n[..., 0], n[..., 1] = x * math.cos(a) + y * math.sin(a), -x * math.sin(a) + y * math.cos(a)
    return np.asarray(im, np.float32), n


def _cluster(sprays, rng, count, dark, size):
    """Many sprays over each other, fanned from the foot, the last on top and lightest."""
    rgb, alpha = np.zeros((size, size, 3), np.float32), np.zeros((size, size), np.float32)
    nrm = np.zeros((size, size, 3), np.float32)
    nrm[..., 2] = 1.0
    for k in range(count):
        depth = k / max(count - 1, 1)
        im, nm = sprays[int(rng.integers(0, len(sprays)))]
        s = int(size * rng.uniform(0.56, 0.74))
        im = np.asarray(Image.fromarray(im.clip(0, 255).astype(np.uint8), "RGBA").resize((s, s), Image.LANCZOS), np.float32)
        nm = np.stack([np.asarray(Image.fromarray(nm[..., c]).resize((s, s), Image.BILINEAR)) for c in range(3)], -1)
        im, nm = _turn(im, nm, float(np.clip(rng.normal(0, 34), -75, 75)))
        cx = size * (0.5 + rng.uniform(-0.15, 0.15))
        cy = size * (0.5 + rng.uniform(-0.14, 0.15))
        x0, y0 = int(cx - s / 2), int(cy - s / 2)
        ax, ay, bx, by = max(x0, 0), max(y0, 0), min(x0 + s, size), min(y0 + s, size)
        a = im[ay - y0:by - y0, ax - x0:bx - x0, 3:4] / 255.0
        c = im[ay - y0:by - y0, ax - x0:bx - x0, :3]
        tint = np.array([1 + rng.uniform(-.10, .12), 1 + rng.uniform(-.06, .06), 1 + rng.uniform(-.12, .05)], np.float32)
        shade = (0.42 + 0.58 * depth) * dark
        # (a soft shadow of this one on those under it)
        if k:
            soft = ndimage.gaussian_filter(a[..., 0], size / 90.0)
            rgb[ay:by, ax:bx] *= (1.0 - 0.45 * soft)[..., None]
        rgb[ay:by, ax:bx] = rgb[ay:by, ax:bx] * (1 - a) + c * tint * shade * a
        nrm[ay:by, ax:bx] = nrm[ay:by, ax:bx] * (1 - a) + nm[ay - y0:by - y0, ax - x0:bx - x0] * a
        alpha[ay:by, ax:bx] = np.maximum(alpha[ay:by, ax:bx], a[..., 0])
    # nothing at the cell's edge, which the next cell's mips would show
    m = max(4, size // 64)
    alpha[:m], alpha[-m:], alpha[:, :m], alpha[:, -m:] = 0, 0, 0, 0
    nrm /= np.maximum(np.linalg.norm(nrm, axis=2, keepdims=True), 1e-6)
    return rgb, alpha * 255.0, nrm


def textures(tex, far_leaves):
    sprays = _sprays(tex)
    # the wall's own picture's green, as dark as it (measured on screen, r_hedges 0 beside 1):
    # much darker than the open bushes'; and another shrub's among it, a little yellower
    _atlas(tex, far_leaves, sprays, "hedge_leaves", ((0.48, 0.56, 0.46), (0.54, 0.59, 0.46)), (0.58, 0.94, 1.44, 0.28))
    # the moss of the wall tops is a good deal lighter than any hedge
    _atlas(tex, far_leaves, sprays, "hedge_cap", ((0.80, 0.92, 0.70), (0.95, 1.00, 0.66)), (0.75, 1.0, 1.35, 0.50))


def _atlas(tex, far_leaves, sprays, name, tones, darks):
    rng = np.random.default_rng(5)
    h = CELL
    out, nout = np.zeros((TONES * h, 4 * h, 4), np.float32), np.zeros((TONES * h, 4 * h, 3), np.float32)
    for row, tone in enumerate(np.array(tones, np.float32)):
        for col, (count, dark) in enumerate(zip((9, 8, 7, 16), darks)):
            rgb, a, n = _cluster(sprays, rng, count, dark, h)
            rgb = paint.bleed(rgb * tone, a, 8)
            out[row * h:(row + 1) * h, col * h:(col + 1) * h] = np.dstack([rgb, a])
            nout[row * h:(row + 1) * h, col * h:(col + 1) * h] = n
    save = lambda arr, mode, end, size=None: _save(arr, mode, os.path.join(tex, name + end + ".tga"), size)  # noqa: E731
    save(out, "RGBA", "")
    save((nout + 1.0) * 127.5, "RGB", "_n")
    save(far_leaves(out), "RGBA", "_far", (1024, 512))
    Image.new("RGB", (64, 64), (128, 128, 255)).save(os.path.join(tex, name + "_far_n.tga"))


def _save(arr, mode, path, size=None):
    im = Image.fromarray(arr.clip(0, 255).astype(np.uint8), mode)
    (im.resize(size, Image.LANCZOS) if size else im).save(path)


# --------------------------------------------------------------------------- files

SHADER = """opm_flora/%(t)s%(f)s
{
	qer_editorimage textures/opm/flora/%(t)s%(f)s.tga
	cull none
	surfaceparm foliage
	{
		map textures/opm/flora/%(t)s%(f)s.tga
		depthWrite
		alphaFunc GE128
		rgbGen vertex
		alphaGen %(gen)s %(lod)d %(range)d
%(dull)s	}
}
"""

# leaves that lie flat would each shine whole, like a tile, at a low light
DULL = """		specularReflectance 0.005
		gloss 0.05
"""

TIK = """TIKI
setup
{
	scale 1
	path models/static/natural
	skelmodel opm_hedge%(n)s.skd
	lod_scale 100
	surface leaves shader opm_flora/%(t)s
	surface leaves_far shader opm_flora/%(t)s_far
}

animations
{
	idle     opm_hedge%(n)s.skc
}
"""


def make(out, new_mesh, to_skd, write, with_textures, far_leaves):
    """Every hedge model, its rules and (in `out`, after the bushes' own) its texture; its shaders returned."""
    class Kind:
        bone = "Box01"
    for h in (0,) + HEIGHTS:
        for s in SHAPES:
            n = "_%d%s" % (h, s) if h else "cap_" + s
            meshes = build(h, s, new_mesh) if h else build_cap(s, new_mesh)
            model, anim, lo, hi = to_skd("hedge" + n, Kind, meshes)
            write(os.path.join(out, "models/static/natural/opm_hedge%s.skd" % n), model)
            write(os.path.join(out, "models/static/natural/opm_hedge%s.skc" % n), anim)
            write(os.path.join(out, "models/static/bush_hedge%s.tik" % n), TIK % {"n": n, "t": "hedge_leaves" if h else "hedge_cap"})
            print("hedge%-7s %s  %.0f x %.0f x %.0f" % (n, "  ".join(
                "%s %d (%d)" % (m.name, m.count(), len(m.surfaces)) for m in meshes), *(hi - lo)))
    write(os.path.join(out, "models/static/opm_hedges.txt"), RULES % (" ".join(map(str, HEIGHTS)), SHAPES, WIDTH, CAP_WIDTH))
    if with_textures:
        os.makedirs(os.path.join(out, "textures/opm/flora"), exist_ok=True)
        textures(os.path.join(out, "textures/opm/flora"), far_leaves)
    return "".join(SHADER % dict(t=t, dull=DULL if t == "hedge_cap" else "", f=f, gen=g, lod=LOD, range=LOD * 0.25)
                   for t in ("hedge_leaves", "hedge_cap") for f, g in
                   (("", "distFade"), ("_far", "oneMinusDistFade")))
