"""Shape the animals and trees that stand beside the way, and save them in Content/Models/Models.bin.
Run: blender -b --factory-startup -P make_models.py [-- picture.png [names]]
Everything is made here from simple solids, melted together and shaded where light can't reach.
Metres. X is ahead, Y to the side and Z up. Vertex: 3 floats, then bytes: normal, part, colour, sway, how much light reaches it, and three unused."""
import bpy, bmesh, math, random, struct, sys, os
from mathutils import Vector, noise, Matrix
from mathutils.bvhtree import BVHTree

V = Vector
Models = {}

def mesh_of(parts, name='part'):
    """Join bmeshes into one object."""
    bm = bmesh.new()
    for p in parts:
        me = bpy.data.meshes.new('t'); p.to_mesh(me); p.free(); bm.from_mesh(me); bpy.data.meshes.remove(me)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(ob)
    return ob

def ball(c, r, turn=None, seg=20):
    bm = bmesh.new(); bmesh.ops.create_uvsphere(bm, u_segments=seg, v_segments=seg // 2 + 2, radius=1)
    r = (r, r, r) if isinstance(r, (int, float)) else r
    m = Matrix.Translation(V(c)) @ (turn.to_4x4() if turn else Matrix()) @ Matrix.Diagonal((*r, 1))
    bmesh.ops.transform(bm, matrix=m, verts=bm.verts); return bm

def limb(points, seg=14):
    """Balls along a line, each with its own thickness: (x, y, z, r)."""
    out = []
    for a, b in zip(points, points[1:]):
        n = max(2, int((V(a[:3]) - V(b[:3])).length / (min(a[3], b[3]) * .45)))
        out += [ball([a[k] + (b[k] - a[k]) * i / n for k in range(3)], a[3] + (b[3] - a[3]) * i / n, seg=seg) for i in range(n + 1)]
    return out

def tube(points, sides=5):
    """A thin tapering tube, closed at its end."""
    bm = bmesh.new(); rings = []; u = None
    P = [V(p[:3]) for p in points]
    for i, p in enumerate(P):
        d = (P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)]).normalized()
        u = (d.orthogonal() if u is None else u - d * u.dot(d)).normalized(); v = d.cross(u); r = points[i][3]
        rings.append([bm.verts.new(p + (u * math.cos(a) + v * math.sin(a)) * r) for a in [math.tau * k / sides for k in range(sides)]])
    for a, b in zip(rings, rings[1:]):
        for k in range(sides): bm.faces.new((a[k], a[(k + 1) % sides], b[(k + 1) % sides], b[k]))
    bm.faces.new(rings[-1]); return bm

def melt(parts, voxel, smooth, faces, push=None, pieces=1):
    """One skin around all the parts. It must come out in as many pieces as it is meant to have."""
    ob = mesh_of(parts)
    bpy.context.view_layer.objects.active = ob; ob.select_set(True)
    m = ob.modifiers.new('r', 'REMESH'); m.mode = 'VOXEL'; m.voxel_size = voxel
    m = ob.modifiers.new('s', 'SMOOTH'); m.iterations = smooth; m.factor = .5
    bpy.ops.object.modifier_apply(modifier='r'); bpy.ops.object.modifier_apply(modifier='s')
    if push:
        for v in ob.data.vertices: v.co += v.normal * push(v.co, v.normal)
    n = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    m = ob.modifiers.new('d', 'DECIMATE'); m.ratio = min(1, faces / n); bpy.ops.object.modifier_apply(modifier='d')
    ob.select_set(False)
    # Nothing may float loose.
    bm = bmesh.new(); bm.from_mesh(ob.data); left = set(bm.verts); apart = []
    while left:
        todo = [left.pop()]; apart.append([])
        while todo:
            apart[-1].append(todo.pop())
            for e in apart[-1][-1].link_edges:
                for v in e.verts:
                    if v in left: left.remove(v); todo.append(v)
    found = [(len(q), [round(sum(v.co[k] for v in q) / len(q), 2) for k in range(3)]) for q in apart]; bm.free()
    if len(found) != pieces: raise SystemExit(f'A model came out in {len(found)} pieces: {found}')
    return ob

def add(name, layers, reach=.5, dark=.75):
    """layers: (object, part, paint, sway, flat). Paint and sway take a place and a normal."""
    tree_v, tree_f = [], []
    for ob, *_ in layers:
        base = len(tree_v); tree_v += [v.co.copy() for v in ob.data.vertices]; tree_f += [[base + i for i in p.vertices] for p in ob.data.polygons]
    bvh = BVHTree.FromPolygons(tree_v, tree_f)
    rng = random.Random(5); rays = []
    while len(rays) < 40:
        d = V((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1))).normalized(); rays.append(d)
    verts, index = [], []
    for ob, part, paint, sway, flat in layers:
        me = ob.data; me.calc_loop_triangles()
        seen = {}; shade = {}
        def light(p, n):
            hit = tot = 0
            for d in rays:
                w = d.dot(n)
                if w < .05: continue
                w *= .6 + .4 * d.z + .3; tot += w
                if bvh.ray_cast(p + n * .012 * reach * 2, d, reach)[0] is not None: hit += w
            return 1 - dark * hit / max(tot, 1e-6)
        for t in me.loop_triangles:
            for i in t.vertices:
                co = me.vertices[i].co; n = t.normal if flat else me.vertices[i].normal
                key = (i, t.index if flat else -1)
                if key not in seen:
                    c = paint(co, n); s = sway(co, n) if sway else 0
                    if i not in shade: shade[i] = light(co, me.vertices[i].normal)
                    seen[key] = len(verts); verts.append((co.copy(), n.copy(), part, [min(1, max(0, x)) for x in c], min(1, max(0, s)), shade[i]))
                index.append(seen[key])
    Models[name] = (verts, index); print(name, len(index) // 3, 'triangles')
    for ob, *_ in layers: bpy.data.objects.remove(ob)

def rgb(h):
    f = lambda c: c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4
    return V([f((h >> s & 255) / 255) for s in (16, 8, 0)])
def mix(a, b, t): t = min(1, max(0, t)); return a + (b - a) * t
def step(a, b, x): t = min(1, max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t)
def fuzz(p, f, o=2): return noise.fractal(p * f, 1, 2, o)
def both(points): return [[(x, y * s, z, r) for x, y, z, r in points] for s in (-1, 1)]

# --- Deer ---
def deer(name, neck, head, antlers, fawn=1.):
    nx, nz = head[0][0], head[0][2]
    P = [ball((-.42, 0, .99), (.25, .165, .21)), ball((-.06, 0, .955), (.42, .165, .195)), ball((.27, 0, .95), (.22, .16, .235)), ball((.20, 0, 1.10), (.20, .075, .10)), ball((-.10, 0, .86), (.30, .14, .16))]
    P += limb(neck + head[:1]) + limb(head)  # The neck runs into the head, so that they melt into one.
    for s in (-1, 1):
        P += limb([(.27, .085 * s, .95, .125), (.22, .10 * s, .72, .072), (.275, .098 * s, .45, .040), (.265, .092 * s, .40, .034), (.262, .09 * s, .15, .025), (.275, .09 * s, .10, .031), (.30, .09 * s, .035, .030)], 12)
        P += limb([(-.44, .075 * s, .97, .165), (-.33, .105 * s, .74, .115), (-.50, .10 * s, .52, .052), (-.545, .098 * s, .47, .044), (-.515, .092 * s, .16, .028), (-.505, .09 * s, .10, .033), (-.475, .09 * s, .035, .031)], 12)
    P += limb([(-.64, 0, 1.05, .045), (-.70, 0, .95, .045), (-.70, 0, .86, .022)], 10)
    body = melt(P, .016, 5, 1000 if antlers else 820)
    h0, h1 = V(head[0][:3]), V(head[-1][:3]); d = (h1 - h0).normalized(); up = V((0, 1, 0)).cross(d) * -1
    if up.z < 0 and abs(d.z) < .8: up = -up
    if abs(d.z) >= .8: up = V((1, 0, .2)).normalized() if d.z < 0 else up
    up = (up - d * up.dot(d)).normalized()
    ears = []
    for s in (-1, 1):
        out = (V((0, s, 0)) * .82 + up * .42 - d * .38).normalized(); root = h0 - d * .02 + up * .045 + V((0, s * .055, 0)); face = d.cross(out).normalized()
        ears.append(ball(root + out * .095, (.115, .045, .016), Matrix((out, face, out.cross(face))).transposed(), 8))
    ear = mesh_of(ears)
    eyes = mesh_of([ball(h0 + d * .075 + up * .022 + V((0, s * .062, 0)), .0165, seg=8) for s in (-1, 1)])
    coat, back, pale, nose, sock = rgb(0xb07f58), rgb(0x7d553c), rgb(0xf0e2cf), rgb(0x2a1c1a), rgb(0x6d4c3a)
    top = h1 + d * .035
    def paint(p, n):
        c = mix(coat, back, step(1.02, 1.16, p.z) * step(.62, .30, p.x) + .35 * step(.70, .25, p.z))
        c = mix(c, pale, step(-.35, -.75, n.z) * step(.62, .70, p.z) * step(1.0, .85, p.z))
        c = mix(c, pale, step(-.56, -.66, p.x) * step(.80, .90, p.z))
        t = (p - h0).dot(d); under = (p - h0).dot(up)
        if t > -.35 and (p - h0).length < .45:
            c = mix(c, pale, step(-.02, -.06, under) * step(-.30, -.05, t) * step(.15, -.45, n.dot(up) if t < 0 else -1) * .9)
            c = mix(c, back, step(.02, .07, under) * step(-.05, .10, t) * .6)
            c = mix(c, nose, step(.065, .03, (p - top).length))
        c = mix(c, sock, step(.50, .20, p.z) * .7) if p.z < .5 and (p - h0).length > .4 else c
        if p.z < .052 and (p - h0).length > .4: c = nose
        return c * (.88 + .24 * (.5 + .5 * fuzz(p, 14)))
    # The head moves, and the neck bends with it.
    nod = (lambda p, n: step(1.08, 1.45, p.z)) if h0.z > 1 else (lambda p, n: step(.40, .74, p.x))
    layers = [(body, 0, paint, nod, False), (ear, 0, lambda p, n: mix(back, pale, step(-.1, .5, n.dot(d))), nod, False), (eyes, 1, lambda p, n: rgb(0x120c10), nod, False)]
    if antlers:
        T = []
        for s in (-1, 1):
            f = lambda a, b, c, r: (*(h0 + d * a + up * c + V((0, s * b, 0))), r)
            beam = [f(-.01, .035, .07, .021), f(-.07, .10, .20, .019), f(-.13, .20, .33, .017), f(-.12, .29, .47, .014), f(-.04, .33, .60, .010), f(.03, .32, .70, .004)]
            T.append(tube(beam, 6))
            for a, b in ((1, ((.10, .11, .24), (.19, .12, .34))), (2, ((.02, .24, .44), (.07, .25, .55))), (3, ((-.20, .33, .56), (-.24, .35, .67))), (4, ((-.08, .40, .68), (-.10, .43, .76)))):
                T.append(tube([beam[a], f(*b[0], .012), f(*b[1], .003)], 5))
        layers.append((mesh_of(T), 1, lambda p, n: mix(rgb(0x6b4e3c), rgb(0xe8d8bc), step(.12, .62, (p - h0).dot(up))), nod, False))
    add(name, layers, .45)
deer('Stag', [(.30, 0, 1.07, .155), (.44, 0, 1.24, .115), (.55, 0, 1.44, .088)], [(.58, 0, 1.55, .083), (.68, 0, 1.545, .066), (.79, 0, 1.505, .047), (.86, 0, 1.48, .040)], True)
deer('Doe', [(.30, 0, 1.04, .135), (.46, 0, 1.18, .092), (.60, .04, 1.32, .070)], [(.64, .05, 1.41, .076), (.74, .06, 1.40, .060), (.84, .07, 1.365, .043), (.90, .075, 1.345, .036)], False)
deer('Graze', [(.32, 0, .98, .145), (.52, 0, .80, .095), (.68, 0, .56, .072)], [(.76, 0, .40, .076), (.82, 0, .30, .060), (.875, 0, .19, .044), (.90, 0, .12, .037)], False)

# --- Pines ---
def pine(name, seed, tiers, boughs, stations):
    rng = random.Random(seed); bm = bmesh.new(); far = {}
    for j in range(tiers):
        u = j / (tiers - 1); z = .15 + .80 * u ** .92; reach = .275 * (1 - u) ** .80 + .035; n = max(4, round(boughs * (1 - .55 * u))); turn = rng.random() * 6.3
        for k in range(n):
            a = turn + math.tau * (k + rng.uniform(-.22, .22)) / n; L = reach * rng.uniform(.80, 1.14); w = min(.13, L * math.pi / n * 1.6)
            out = V((math.cos(a), math.sin(a), 0)); side = V((-out.y, out.x, 0)); droop = rng.uniform(.30, .46) * (1 - .55 * u)
            at = lambda t: out * L * t + V((0, 0, z + .055 * (1 - u) * math.sin(t * 2.2) - droop * L * t * t * 1.5))
            # Each bough is a ridge with edges that hang lower, cut into fingers.
            rows = []
            for i in range(stations + 1):
                t = .06 + .94 * i / stations; ww = w * (.35 + .9 * math.sin(min(1, t * 1.15) * 2.3)) * (1 if i < stations else 0); jag = 1.18 if i % 2 else .78
                m = bm.verts.new(at(t)); far[m] = t
                if i == stations: rows.append([m]); break
                e = [bm.verts.new(at(t) + side * s * ww * jag + out * (.035 if i % 2 else -.01) + V((0, 0, -ww * .55))) for s in (-1, 1)]
                for q in e: far[q] = min(1, t + .25)
                rows.append([e[0], m, e[1]])
            for A, B in zip(rows, rows[1:]):
                if len(B) == 3:
                    for q in (0, 1): bm.faces.new((A[q], A[q + 1], B[q + 1], B[q]))
                else:
                    for q in (0, 1): bm.faces.new((A[q], A[q + 1], B[0]))
    # A leader at the very top.
    t = bmesh.ops.create_cone(bm, segments=5, radius1=.03, radius2=0, depth=.09, matrix=Matrix.Translation((0, 0, .985)))
    for v in t['verts']: far[v] = .7
    bm.verts.ensure_lookup_table(); bm.verts.index_update(); sway = {v.index: far.get(v, .5) for v in bm.verts}
    bm.normal_update()
    me = bpy.data.meshes.new(name); bm.to_mesh(me); ob = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(ob); bm.free()
    where = {tuple(round(c, 5) for c in v.co): sway[v.index] for v in me.vertices}
    trunk = mesh_of([tube([(0, 0, -.03, .026), (.003, 0, .2, .019), (0, 0, .9, .006)], 6)])
    # Leaves are lit as part of the whole tree, not one by one.
    add(name, [(ob, 0, lambda p, n: rgb(0x3f9088) * (.85 + .3 * noise.noise(p * 9)), lambda p, n: where.get(tuple(round(c, 5) for c in p), .5), False), (trunk, 1, lambda p, n: rgb(0x5a4a58), None, False)], .16, .50)
    vs, ix = Models[name]
    Models[name] = ([(p, (V((p.x, p.y, 0)).normalized() * .80 + V((0, 0, .25)) + (n if n.z > 0 else -n) * .60).normalized() if part == 0 else n, part, c, s, a) for p, n, part, c, s, a in vs], ix)
pine('Pine0', 1, 10, 9, 3); pine('Pine1', 2, 12, 8, 3); pine('PineFar', 3, 9, 7, 2)

# --- Trees with a round crown ---
def tree(name, seed, faces, clumps, trunk_sides, twist=1., lumpy=.055):
    rng = random.Random(seed); T = []; tips = []
    def grow(p, d, L, r, depth):
        q = p + d * L * .5 + V((rng.uniform(-1, 1), rng.uniform(-1, 1), .3)) * L * .10 * twist; e = p + d * L
        T.append(tube([(*p, r), (*q, r * .84), (*e, r * .68)], trunk_sides if depth == 2 else max(3, trunk_sides - 2)))
        if depth == 0: tips.append(e); return
        a0 = rng.random() * 6.3; n = 3
        for i in range(n):
            a = a0 + math.tau * i / n + rng.uniform(-.3, .3); lean = rng.uniform(.55, .85)
            grow(e - d * L * .04, (d * .75 + V((math.cos(a), math.sin(a), .22)) * lean).normalized(), L * rng.uniform(.58, .74), r * .62, depth - 1)
    grow(V((0, 0, -.02)), V((.06, .03, 1)).normalized(), .40, .040, 2)
    # Roots spread at its foot.
    for i in range(5):
        a = i * 1.257 + rng.uniform(-.2, .2); T.append(tube([(.012 * math.cos(a), .012 * math.sin(a), .07, .024), (.05 * math.cos(a), .05 * math.sin(a), .015, .018), (.10 * math.cos(a), .10 * math.sin(a), -.02, .006)], 4))
    C = []
    for e in tips + [t + V((rng.uniform(-.12, .12), rng.uniform(-.12, .12), rng.uniform(.02, .10))) for t in tips[:clumps]]:
        r = rng.uniform(.085, .13); C.append(ball(e + V((0, 0, .02)), (r * 1.2, r * 1.2, r * .82), seg=12))
    crown = melt(C, .014, 2, faces, lambda p, n: lumpy * (abs(noise.noise(p * 13 + V((seed, 0, 0)))) * 1.3 + .5 * abs(noise.noise(p * 29)) - .35))
    low = min(v.co.z for v in crown.data.vertices); high = max(v.co.z for v in crown.data.vertices)
    def leaves(p, n): return V((1, 1, 1)) * (.62 + .42 * step(low, high, p.z)) * (.90 + .2 * noise.noise(p * 11))
    add(name, [(mesh_of(T), 1, lambda p, n: rgb(0x7a5a52) * (.85 + .3 * noise.noise(p * 30)), None, False), (crown, 0, leaves, lambda p, n: .2 + .5 * (p.z - low) / (high - low), False)], .22, .85)
tree('Tree0', 3, 620, 9, 6); tree('Tree1', 8, 620, 7, 6, 1.6); tree('TreeFar', 5, 260, 5, 4)

def cypress(name):
    crown = melt([ball((0, 0, .18 + .72 * i / 14), (.145 * math.sin(math.pi * (.12 + .80 * (i / 14) ** .8)) ** .8 + .012,) * 2 + (.09,), seg=14) for i in range(15)], .014, 2, 420, lambda p, n: .05 * (abs(noise.noise(V((p.x * 16, p.y * 16, p.z * 5)))) - .3))
    add(name, [(crown, 0, lambda p, n: V((1, 1, 1)) * (.7 + .4 * p.z), lambda p, n: .3 * p.z, False), (mesh_of([tube([(0, 0, 0, .03), (0, 0, .2, .025)], 6)]), 1, lambda p, n: rgb(0x7a5a52), None, False)], .15, .8)
cypress('Cypress')

# --- The sea ---
def turtle():
    shell = melt([ball((0, 0, .02), (.60, .50, .22), seg=36), ball((-.30, 0, .0), (.36, .33, .13), seg=24), ball((.22, 0, .02), (.36, .42, .17), seg=24)], .022, 3, 520)
    # Plates: a row along the back, one to each side, and small ones around the rim.
    seeds = [V((x, 0, 0)) for x in (.42, .20, -.04, -.27, -.46)] + [V((x, y * s, 0)) for s in (-1, 1) for x, y in ((.33, .27), (.10, .31), (-.13, .29), (-.33, .22))]
    def plates(p, n):
        q = V((p.x, p.y, 0)); d = sorted((q - s).length for s in seeds); edge = d[1] - d[0]; rim = (p.x / .60) ** 2 + (p.y / .50) ** 2
        c = mix(rgb(0x3a2a18), mix(rgb(0xb0803a), rgb(0x6a4a24), step(.02, .12, d[0])), step(.008, .045, edge))
        if rim > .80: c = mix(rgb(0x3a2a18), rgb(0xa88848), step(-.6, .1, math.sin(math.atan2(p.y, p.x) * 24)))
        return mix(c, rgb(0xe8d8a0), step(-.05, -.35, n.z))
    skin = lambda p, n: mix(rgb(0x5f7a4a), rgb(0xd8d8a8), step(.02, .06, abs(noise.noise(p * 16))) * .55 + .4 * step(0, -.5, n.z))
    head = melt(limb([(.50, 0, .01, .10), (.66, 0, .04, .088), (.78, 0, .055, .098), (.86, 0, .035, .070), (.90, 0, .02, .045)]), .016, 3, 200)
    F = []
    for s in (-1, 1):
        for i in range(18):
            t = i / 17; F.append(ball((.40 - .06 * t - .52 * t ** 2.2, s * (.34 + .78 * t), .0 - .03 * t), (.110 * (1 - t) ** .6 + .045, .075, .032 * (1 - .3 * t)), Matrix.Rotation(-s * (.2 + 1.0 * t), 3, 'Z'), 10))
        for i in range(6):
            t = i / 5; F.append(ball((-.44 - .20 * t, s * (.24 + .20 * t), -.01), (.10 * (1 - t) + .04, .06, .024), Matrix.Rotation(s * .8, 3, 'Z'), 10))
    fins = melt(F, .013, 2, 460, pieces=4)
    beat = lambda p, n: min(1, max(0, (abs(p.y) - .30) / .85) ** 1.5) if p.x > -.42 else .12 * max(0, abs(p.y) - .2)
    add('Turtle', [(shell, 0, plates, None, False), (head, 0, skin, None, False), (fins, 0, skin, beat, False), (mesh_of([ball((.80, .083 * s, .075), .018, seg=8) for s in (-1, 1)]), 1, lambda p, n: rgb(0x101010), None, False)], .4, .6)
turtle()

def ray():
    bm = bmesh.new(); grid = []
    R, C = 24, 14
    for i in range(R + 1):
        y = -1 + 2 * i / R; a = abs(y); row = []
        lead = .52 - .30 * a ** 1.4 - .42 * a ** 5; trail = -.42 + .40 * a ** .75 - .38 * a ** 5
        if a > .999: trail = lead - .012
        for side in (1, -1):
            for j in range(C + 1):
                if side < 0 and j in (0, C): continue
                t = j / C; x = lead + (trail - lead) * t; thick = (.115 * math.exp(-(a * 3.6) ** 2) + .030 * (1 - a) + .003) * math.sin(math.pi * t ** .62) ** .8
                row.append(((x, y * 1.05, side * thick * (1 if side > 0 else .75) + .05 * a * a), side, j))
        grid.append([(bm.verts.new(p), s, j) for p, s, j in row])
    top = lambda r, j: [v for v, s, k in r if s == 1 and k == j][0]
    low = lambda r, j: top(r, j) if j in (0, C) else [v for v, s, k in r if s == -1 and k == j][0]
    for A, B in zip(grid, grid[1:]):
        for j in range(C):
            bm.faces.new((top(A, j), top(B, j), top(B, j + 1), top(A, j + 1))); bm.faces.new((low(A, j), low(A, j + 1), low(B, j + 1), low(B, j)))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    body = mesh_of([bm])
    extra = mesh_of([tube([(.44, .15 * s, .01, .045), (.58, .17 * s, 0, .034), (.68, .13 * s, -.02, .012)], 7) for s in (-1, 1)] + [tube([(-.36, 0, .01, .026), (-.80, 0, .02, .014), (-1.5, .05, .0, .003)], 5)])
    def paint(p, n):
        c = mix(rgb(0x2a4468), rgb(0x4a78a8), step(.0, .5, fuzz(p, 4)))
        for x, y in ((.22, .34), (.10, .52), (.0, .30), (-.12, .44), (.05, .72), (.28, .20), (-.16, .20)): c = mix(c, rgb(0xd8f0ff), step(.050, .030, (V((p.x - x, abs(p.y) - y, 0))).length))
        return mix(c, rgb(0xe8f4f8), step(.0, -.25, n.z))
    add('Ray', [(body, 0, paint, lambda p, n: abs(p.y / 1.05) ** 2, False), (extra, 0, paint, None, False)], .3, .4)
ray()

def fish():
    bm = bmesh.new(); X = [.50, .40, .24, .04, -.16, -.32, -.42]; H = [.012, .10, .19, .225, .17, .085, .050]; W = [.010, .050, .078, .080, .052, .026, .014]; rings = []
    for x, h, w in zip(X, H, W): rings.append([bm.verts.new((x, math.sin(a) * w, math.cos(a) * h * (1 if math.cos(a) > 0 else .92))) for a in [math.tau * k / 8 for k in range(8)]])
    for a, b in zip(rings, rings[1:]):
        for k in range(8): bm.faces.new((a[k], b[k], b[(k + 1) % 8], a[(k + 1) % 8]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    fins = bmesh.new()
    def fan(ps):
        v = [fins.verts.new(p) for p in ps]
        for i in range(1, len(v) - 1): fins.faces.new((v[0], v[i], v[i + 1]))
    fan([(-.40, 0, 0), (-.52, 0, .12), (-.74, .01, .27), (-.60, 0, .06), (-.57, 0, 0), (-.60, 0, -.06), (-.74, .01, -.27), (-.52, 0, -.12)])
    fan([(.20, 0, .17), (.08, 0, .34), (-.10, 0, .36), (-.26, 0, .27), (-.24, 0, .10)]); fan([(.02, 0, -.19), (-.10, 0, -.33), (-.24, 0, -.28), (-.24, 0, -.10)])
    for s in (-1, 1): fan([(.16, .072 * s, -.03), (.02, .17 * s, -.12), (-.06, .15 * s, -.03), (.03, .09 * s, .03)])
    eye = mesh_of([ball((.35, .052 * s, .035), (.026, .012, .026), seg=6) for s in (-1, 1)])
    def paint(p, n):
        c = V((1, 1, 1)) * (.95 if abs(p.x - .27) > .03 and abs(p.x + .12) > .035 else .0) + V((0, 0, 0)); bright = V((1, 1, 1)) * (.75 + .25 * step(.1, -.15, p.z))
        return bright if c.x > .5 else V((.16, .16, .24))
    late = lambda p, n: (.5 - p.x) / 1.25
    add('Fish', [(mesh_of([bm]), 0, paint, late, False), (mesh_of([fins]), 0, lambda p, n: V((.82, .82, .82)), late, True), (eye, 1, lambda p, n: V((.01, .01, .02)), late, False)], .1, .2)
fish()

def ribbon(bm, sway, spine, width, side, high):
    """A leaf along a line of points, folded a little down its middle."""
    rows = []
    for i, p in enumerate(spine):
        t = i / (len(spine) - 1); w = width * math.sin(math.pi * min(1, .10 + .9 * t)) ** .7 if i < len(spine) - 1 else 0
        s = side(t); q = [p] if w == 0 else [p - s * w, p + s.cross(V((0, 0, 1))) * w * .3, p + s * w]
        rows.append([bm.verts.new(x) for x in q])
        for v in rows[-1]: sway[v] = high(v.co)
    for A, B in zip(rows, rows[1:]):
        for k in range(2): bm.faces.new((A[k], A[k + 1], B[k + 1], B[k]) if len(B) == 3 else (A[k], A[k + 1], B[0]))

def leaves(name, bm, paint, others=(), height=1.):
    me = bpy.data.meshes.new(name); bm.normal_update(); bm.to_mesh(me); bm.free(); ob = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(ob)
    add(name, [(ob, 0, paint, lambda p, n: p.z / height, False), *others], .10, .5)

def kelp(name, seed, joints):
    rng = random.Random(seed); bm = bmesh.new(); sway = {}; turn = rng.random() * 6.3
    at = lambda u: V((.018 * math.sin(u * 7 + turn), .022 * math.sin(u * 5 + turn * 2), u))
    floats = []
    for i in range(joints):
        u = .05 + .93 * i / (joints - 1); a = turn + i * 2.4; out = V((math.cos(a), math.sin(a), 0)); L = (.27 - .14 * u) * rng.uniform(.8, 1.2); p = at(u); curl = rng.uniform(.6, 1.3)
        spine = [p + out * L * t * .85 + V((0, 0, L * (.95 * t - curl * t * t * .85))) + V((-out.y, out.x, 0)) * .010 * math.sin(t * 9 + i) for t in (0, .3, .65, 1)]
        ribbon(bm, sway, spine, L * .15, lambda t: (V((-out.y, out.x, 0)) + V((0, 0, .5 * math.sin(t * 8 + i)))).normalized(), lambda p: p.z)
        if i % 3 == 0: floats.append(ball(p + out * .010 + V((0, 0, .006)), .0075, seg=4))
    stalk = mesh_of([tube([(*at(k / 5), .0050 * (1.2 - k / 5)) for k in range(6)], 3)] + floats)
    leaves(name, bm, lambda p, n: V((1, 1, 1)) * (.62 + .5 * p.z + .22 * noise.noise(p * 30)), [(stalk, 0, lambda p, n: V((.75, .6, .4)), lambda p, n: p.z, False)])
kelp('Kelp0', 4, 17); kelp('Kelp1', 9, 15)

def tuft(name, seed, count):
    rng = random.Random(seed); bm = bmesh.new(); sway = {}
    for i in range(count):
        a = i * 2.4 + rng.uniform(-.3, .3); r = .03 + .10 * math.sqrt(i / count); out = V((math.cos(a), math.sin(a), 0)); L = rng.uniform(.6, 1.0) * (1 - .3 * i / count); lean = rng.uniform(.15, .55)
        ribbon(bm, sway, [out * r + out * L * lean * t * t + V((0, 0, L * (t - .25 * lean * t * t))) for t in (0, .35, .7, 1)], .035, lambda t: V((-out.y, out.x, 0)), lambda p: p.z)
    leaves(name, bm, lambda p, n: V((1, 1, 1)) * (.45 + .75 * p.z))
tuft('Tuft', 2, 9)

# --- Stones and sponges ---
def stone(name, seed, faces, tall):
    rng = random.Random(seed)
    P = [ball((rng.uniform(-.35, .35), rng.uniform(-.35, .35), rng.uniform(0, .5) * tall), (rng.uniform(.45, .75), rng.uniform(.45, .75), rng.uniform(.35, .6) * tall), Matrix.Rotation(rng.uniform(-.5, .5), 3, 'X'), 18) for _ in range(5)]
    def push(p, n):
        q = p + V((seed * 3.7, 0, 0)); layer = abs((p.z * 4.5 + .8 * noise.noise(q * 1.4)) % 1 - .5)
        return .16 * noise.noise(q * 2.2) + .10 * abs(noise.noise(q * 5)) - .07 * step(.10, .0, layer) - .03
    add(name, [(melt(P, .045, 2, faces, push), 0, lambda p, n: V((1, 1, 1)) * (.85 + .3 * noise.noise(p * 5)), None, False)], .6, .85)
stone('Rock0', 1, 420, .9); stone('Rock1', 6, 420, 1.35); stone('Rock2', 11, 260, .75)

def sponge(name):
    rng = random.Random(3); P = []
    for j in range(7):
        a = j * 2.4; o = 0 if j == 0 else .17 + .022 * j; h = rng.uniform(.5, .95) * (1.25 if j == 0 else .85); r = rng.uniform(.085, .125); lean = V((math.cos(a), math.sin(a), 0)) * .16 * (j > 0)
        bm = bmesh.new(); R = []
        for q, z in ((.70, -.1), (1.0, .45), (1.22, .93), (1.16, 1.0), (.92, 1.0), (.72, .90), (.50, .45)):
            c = V((math.cos(a) * o, math.sin(a) * o, 0)) + lean * z * h + V((0, 0, z * h)); R.append([bm.verts.new(c + V((math.cos(b), math.sin(b), 0)) * r * q * (1 + .10 * math.sin(b * 3 + j + z * 4))) for b in [math.tau * k / 8 for k in range(8)]])
        for A, B in zip(R, R[1:]):
            for k in range(8): bm.faces.new((A[k], A[(k + 1) % 8], B[(k + 1) % 8], B[k]))
        bm.faces.new(R[-1]); P.append(bm)
    ob = mesh_of(P)
    for p in ob.data.polygons: p.use_smooth = True
    add(name, [(ob, 0, lambda p, n: V((1, 1, 1)) * (.70 + .5 * p.z), None, False)], .35, .92)
sponge('Sponge')

# --- A dove ---
def dove():
    body = melt([ball((0, 0, 0), (.15, .062, .058)), ball((.09, 0, .012), (.075, .055, .055))] + limb([(.12, 0, .03, .042), (.17, 0, .055, .036)], 12), .008, 3, 180)
    bm = bmesh.new()
    def fan(ps):
        v = [bm.verts.new(p) for p in ps]
        for i in range(1, len(v) - 1): bm.faces.new((v[0], v[i], v[i + 1]))
    for i in range(5):
        a = (i - 2) * .20; fan([(-.10, 0, .01), (-.30 * math.cos(a), -.30 * math.sin(a) - .025, .004 * i), (-.33 * math.cos(a), -.33 * math.sin(a), .004 * i), (-.30 * math.cos(a), -.30 * math.sin(a) + .025, .004 * i)])
    for s in (-1, 1):
        lead = lambda t: V((.07 + .09 * math.sin(t * 2.6) - .10 * t * t, s * (.04 + .40 * t), .03 + .05 * math.sin(t * 3)))
        for k in range(6):
            t0, t1 = k / 6, (k + 1) / 6; fan([lead(t0), lead(t1), lead(t1) + V((-.13 - .02 * math.sin(k), s * .01, -.01)), lead(t0) + V((-.15, 0, -.01))])
        for k in range(7):
            t = .42 + .58 * k / 6; ang = .15 + 1.0 * (k / 6) ** 1.3; r = lead(t) + V((-.05, 0, 0)); d = V((-math.cos(ang), s * math.sin(ang), -.02)); L = .17 + .05 * math.sin(k / 6 * 3); e = V((d.y, -d.x, 0)) * .021
            fan([r - e, r + d * L * .7 - e, r + d * L, r + d * L * .7 + e, r + e])
    beak = mesh_of([tube([(.195, 0, .055, .012), (.225, 0, .045, .002)], 5)])
    beat = lambda p, n: min(1, max(0, abs(p.y) - .05) / .55)
    add('Dove', [(body, 0, lambda p, n: V((1, 1, 1)), None, False), (mesh_of([bm]), 0, lambda p, n: V((1, 1, 1)) * mix(.80, 1., step(.45, .2, abs(p.y) - p.x)), beat, True), (beak, 0, lambda p, n: rgb(0xe09a70), None, False)], .08, .3)
dove()

# --- A scooter in the street ---
def scooter():
    P = limb([(-.62, 0, .46, .10), (-.40, 0, .50, .17), (-.18, 0, .46, .16)]) + [ball((-.42, 0, .42), (.36, .19, .20))]
    P += [ball((.10, 0, .235), (.36, .15, .035))] + limb([(.36, 0, .28, .060), (.44, 0, .55, .075), (.50, 0, .82, .085)], 12) + [ball((.42, 0, .56), (.035, .17, .27), Matrix.Rotation(.25, 3, 'Y')), ball((.53, 0, .88), (.10, .10, .085)), ball((.60, 0, .30), (.21, .070, .11))]
    body = melt(P, .016, 3, 480)
    dark = [ball((-.36, 0, .69), (.34, .125, .055), Matrix.Rotation(.04, 3, 'Y'), 14)]
    dark += [tube([(.47, 0, .80, .02), (.44, 0, .95, .02)], 6), tube([(.47, -.30, .98, .018), (.44, 0, .955, .018), (.47, .30, .98, .018)], 6), tube([(-.55, .16, .24, .035), (-.85, .18, .26, .045), (-.92, .18, .27, .03)], 8)]
    for x in (.62, -.60):
        t = bmesh.new(); R = []
        for i in range(18):
            a = math.tau * i / 18; R.append([t.verts.new((x + math.cos(a) * r, y, .20 + math.sin(a) * r)) for r, y in ((.10, -.045), (.185, -.05), (.20, 0), (.185, .05), (.10, .045))])
        for i in range(18):
            for k in range(4): t.faces.new((R[i][k], R[i][k + 1], R[(i + 1) % 18][k + 1], R[(i + 1) % 18][k]))
        bmesh.ops.recalc_face_normals(t, faces=t.faces); dark.append(t)
    chrome = [ball((x, 0, .20), (.105, .05, .105), seg=12) for x in (.62, -.60)] + [tube([(.46, .26 * s, .98, .008), (.43, .33 * s, 1.14, .008)], 4) for s in (-1, 1)] + [ball((.42, .34 * s, 1.18), (.014, .055, .045), seg=10) for s in (-1, 1)]
    lamp = [ball((.605, 0, .90), (.035, .062, .062), seg=12)]; tail = [ball((-.71, 0, .50), (.03, .07, .035), seg=10)]
    add('Scooter', [(body, 0, lambda p, n: V((1, 1, 1)), None, False), (mesh_of(dark), 1, lambda p, n: rgb(0x2a2632), None, False), (mesh_of(chrome), 1, lambda p, n: rgb(0xb8bccc), None, False), (mesh_of(lamp), 2, lambda p, n: rgb(0xfff0c8), None, False), (mesh_of(tail), 2, lambda p, n: rgb(0xff3048), None, False)], .3, .7)
scooter()

def save(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sI', b'JGM1', len(Models)))
        srgb = lambda c: round(255 * (c * 12.92 if c <= .0031308 else 1.055 * c ** (1 / 2.4) - .055))
        for name, (vs, ix) in Models.items():
            assert len(vs) < 65536
            f.write(struct.pack('<16sII', name.encode(), len(vs), len(ix)))
            for p, n, part, c, s, a in vs: f.write(struct.pack('<3f3bB4BB3x', *p, *[round(127 * x) for x in n], part, *[srgb(x) for x in c], round(255 * s), round(255 * a)))
            f.write(struct.pack('<%dH' % len(ix), *ix))

def picture(path, names):
    """All of them side by side, to look at."""
    sc = bpy.context.scene
    for ob in list(sc.objects): bpy.data.objects.remove(ob)
    tint = {'Tree0': 0xffa8c6, 'Tree1': 0xffc2d4, 'TreeFar': 0xff9fc0, 'Cypress': 0x5f9048, 'Fish': 0xffb030, 'Kelp0': 0x8fbe3e, 'Kelp1': 0xb0a83c, 'Tuft': 0x4fb070, 'Rock0': 0xa6b8bc, 'Rock1': 0xa6b8bc, 'Rock2': 0xa6b8bc, 'Sponge': 0xff8f96, 'Scooter': 0x40c8b8}
    names = names or list(Models); cols = min(6, len(names))
    for i, name in enumerate(names):
        vs, ix = Models[name]; me = bpy.data.meshes.new(name); me.from_pydata([v[0] for v in vs], [], [ix[k:k + 3] for k in range(0, len(ix), 3)])
        size = max(max(v[0][k] for v in vs) - min(v[0][k] for v in vs) for k in range(3)); mid = V([(max(v[0][k] for v in vs) + min(v[0][k] for v in vs)) / 2 for k in range(3)])
        at = me.color_attributes.new('Col', 'FLOAT_COLOR', 'POINT'); T = rgb(tint[name]) if name in tint else V((1, 1, 1))
        for k, v in enumerate(vs): q = [x * v[5] for x in v[3]]; q = [q[j] * (T[j] if v[2] == 0 else 1) for j in range(3)]; at.data[k].color = (*q, 1)
        me.normals_split_custom_set_from_vertices([v[1] for v in vs])
        ob = bpy.data.objects.new(name, me); sc.collection.objects.link(ob); ob.scale = (1 / size,) * 3; ob.rotation_euler = (.35 if name in ('Turtle', 'Ray', 'Dove') else 0, 0, -.7)
        ob.location = V((i % cols * 1.12, 0, -(i // cols) * 1.12)) - (ob.rotation_euler.to_matrix() @ mid) / size
    rows = (len(names) - 1) // cols + 1
    cam = bpy.data.cameras.new('c'); cam.type = 'ORTHO'; cam.ortho_scale = max(cols, rows) * 1.12; co = bpy.data.objects.new('c', cam); sc.collection.objects.link(co); sc.camera = co
    co.location = ((cols - 1) * .56, -20, -(rows - 1) * .56 + 2.4); co.rotation_euler = (math.pi / 2 - .12, 0, 0)
    sc.render.engine = 'BLENDER_WORKBENCH'; sh = sc.display.shading; sh.light = 'STUDIO'; sh.color_type = 'VERTEX'; sh.show_cavity = False
    sc.render.resolution_x = 300 * cols; sc.render.resolution_y = 300 * rows; sc.render.filepath = path; sc.view_settings.view_transform = 'Standard'; bpy.ops.render.render(write_still=True)

Extra = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
save(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Content', 'Models', 'Models.bin'))
if Extra: picture(Extra[0], Extra[1:])
