"""Paint the textures of every world but Nightfall.

python tools/make-worlds.py, then run unreal/Scripts/make_content.py. Needs numpy, ffmpeg
and either Swift on macOS or the drawtext filter in ffmpeg on Windows for the signs.

Facade.png  Four walls, each two rooms wide and high. Alpha is glass.
Rooms.png   Sixteen rooms to see through that glass.
Shops.png   Two rows of shopfronts, 15 m long.
Signs.png   Four hanging signs over four billboards.
Street.png  Asphalt in red, puddles in green and paving in blue.
Ice.png     Cloudy ice in red, cracks in green and snow in blue.
Reef.png    Coral in red, sunlight through waves in green and sand in blue.
Temple.png  Marble in red, carved bands in green and rock in blue.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ART = Path(__file__).resolve().parent.parent / 'unreal/Art'
random = np.random.default_rng(1207)


def noise(h, w, power, low=1, stretch=(1, 1)):
    fy, fx = np.fft.fftfreq(h, 1 / h) * stretch[0], np.fft.fftfreq(w, 1 / w) * stretch[1]
    far = np.hypot(fy[:, None], fx[None, :])
    keep = np.where(far >= low, np.maximum(far, 1) ** -power, 0)
    out = np.fft.ifft2(np.fft.fft2(random.normal(size=(h, w))) * keep).real
    return (out - out.mean()) / out.std()


def blur(a, size):
    """A soft blur that wraps around."""
    h, w = a.shape[:2]
    g = np.exp(-2 * (np.pi * size) ** 2 * (np.fft.fftfreq(h)[:, None] ** 2 + np.fft.fftfreq(w)[None, :] ** 2))
    if a.ndim == 3:
        g = g[..., None]
    return np.fft.ifft2(np.fft.fft2(a, axes=(0, 1)) * g, axes=(0, 1)).real


def rgb(code):
    return np.array([code >> 16 & 255, code >> 8 & 255, code & 255]) / 255


def save(name, a):
    a = (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)
    h, w = a.shape[:2]
    kind = {2: 'gray', 3: 'rgb24'}.get(a.ndim) if a.ndim == 2 or a.shape[2] == 3 else 'rgba'
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', kind, '-s', f'{w}x{h}', '-i', '-', '-frames:v', '1',
                    '-update', '1', str(ART / name)], input=a.tobytes(), check=True)
    print(name, w, h)


LETTERS = '''
import AppKit
// Each line: text, font, size, width, height, vertical
for line in try! String(contentsOfFile: CommandLine.arguments[1], encoding: .utf8).split(separator: "\\n") {
    let p = line.split(separator: "|").map(String.init)
    let size = Double(p[2])!, w = Int(p[3])!, h = Int(p[4])!
    let map = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: map)
    NSColor.black.setFill(); NSRect(x: 0, y: 0, width: w, height: h).fill()
    let look: [NSAttributedString.Key: Any] = [.font: NSFont(name: p[1], size: size) ?? NSFont.boldSystemFont(ofSize: size), .foregroundColor: NSColor.white]
    let rows = p[5] == "1" ? p[0].map(String.init) : [p[0]]
    let step = Double(h) / Double(rows.count)
    for (i, row) in rows.enumerated() {
        let s = NSAttributedString(string: row, attributes: look), box = s.size()
        s.draw(at: NSPoint(x: (Double(w) - box.width) / 2, y: Double(h) - step * (Double(i) + 0.5) - box.height / 2))
    }
    NSGraphicsContext.restoreGraphicsState()
    try! map.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: p[6]))
}
'''


def letters(jobs):
    """White words on black, each (text, font, size, width, height, vertical)."""
    if sys.platform == 'win32':
        # Use the fonts directory as the working directory so ffmpeg's filter
        # syntax doesn't have to escape drive letters or backslashes.
        fonts = Path(os.environ['WINDIR']) / 'Fonts'
        out = []
        for text, family, size, w, h, vertical in jobs:
            face = 'YuGothB.ttc' if family == KANJI else 'impact.ttf'
            rows = list(text) if vertical else [text]
            filters = [f'color=black:s={w}x{h}', 'format=gray']
            for i, row in enumerate(rows):
                mid = h * (i + .5) / len(rows)
                filters.append(f"drawtext=fontfile={face}:text='{row}':fontsize={size}:"
                               f"fontcolor=white:x=(w-tw)/2:y={mid}-th/2")
            raw = subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', ','.join(filters),
                                  '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray', '-'],
                                 cwd=fonts, stdout=subprocess.PIPE, check=True).stdout
            out.append(np.frombuffer(raw, np.uint8).reshape(h, w) / 255)
        return out
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 'draw.swift').write_text(LETTERS)
        (folder / 'list.txt').write_text('\n'.join('|'.join(map(str, (*j[:5], int(j[5]), folder / f'{i}.png'))) for i, j in enumerate(jobs)))
        subprocess.run(['swift', str(folder / 'draw.swift'), str(folder / 'list.txt')], check=True)
        out = []
        for i, j in enumerate(jobs):
            raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(folder / f'{i}.png'), '-f', 'rawvideo', '-pix_fmt', 'gray', '-'], capture_output=True, check=True).stdout
            out.append(np.frombuffer(raw, np.uint8).reshape(j[4], j[3]) / 255)
        return out


class Paint:
    """A picture with color, height and glass."""

    def __init__(self, h, w, color):
        self.color = np.ones((h, w, 3)) * rgb(color)
        self.height, self.glass = np.zeros((h, w)), np.zeros((h, w))
        self.yy, self.xx = np.mgrid[0:h, 0:w]

    def rect(self, x, y, w, h, color=None, height=None, glass=None, soft=0):
        r = slice(max(0, int(y)), max(0, int(y + h))), slice(max(0, int(x)), max(0, int(x + w)))
        if color is not None:
            self.color[r] = rgb(color) if isinstance(color, int) else color
        if height is not None:
            self.height[r] = height
        if glass is not None:
            self.glass[r] = glass

    def oval(self, x, y, rx, ry, color, height=None):
        m = ((self.xx - x) / rx) ** 2 + ((self.yy - y) / ry) ** 2 < 1
        self.color[m] = rgb(color) if isinstance(color, int) else color
        if height is not None:
            self.height[m] = height

    def glow(self, x, y, size, color, power=1):
        self.color += (np.exp(-np.hypot(self.xx - x, self.yy - y) / size) * power)[..., None] * rgb(color)

    def lit(self, strength=1):
        """Shade by height: edges catch light from above, and corners are dark."""
        up = np.roll(self.height, 1, 0) - np.roll(self.height, -1, 0)
        across = np.roll(self.height, 1, 1) - np.roll(self.height, -1, 1)
        near = np.clip(blur(self.height, 9) - self.height, 0, 1) + .6 * np.clip(blur(self.height, 26) - self.height, 0, 1)
        shade = np.clip(1 + strength * (-1.5 * np.clip(blur(up, .7), -.5, .5) + .5 * np.clip(blur(across, .7), -.5, .5)) - 1.3 * near, .12, 2.2)
        return np.clip(self.color * shade[..., None], 0, 1)


def grain(p, amount, rough=.4, wear=.5):
    h, w = p.height.shape
    p.color *= np.clip(1 + amount * noise(h, w, rough, 8) + amount * wear * noise(h, w, 1.5, 2), .3, 1.9)[..., None]


def streaks(p, x, y, w, h, power=.35):
    """Rain has run down from here."""
    t = np.clip((p.yy - y) / h, 0, 1)
    inside = (p.xx >= x) & (p.xx < x + w) & (p.yy >= y) & (p.yy < y + h)
    columns = np.clip(noise(1, p.xx.shape[1], .6, 6)[0], 0, 2.5)[None, :]
    p.color *= (1 - power * inside * (1 - t) ** 1.4 * columns / 2)[..., None]


def frame(p, x, y, w, h, color, bars=(), rows=(), thick=9, deep=.35):
    """A window with a frame around it, set into the wall."""
    p.rect(x, y, w, h, color, -deep)
    p.rect(x + thick, y + thick, w - 2 * thick, h - 2 * thick, 0x0b1020, -deep - .25, 1)
    for b in bars:
        p.rect(x + b * w - thick * .35, y, thick * .7, h, color, -deep, 0)
    for b in rows:
        p.rect(x, y + b * h - thick * .35, w, thick * .7, color, -deep, 0)


def facades():
    size, cell = 1024, 512
    walls = []

    p = Paint(size, size, 0x39416a)     # Offices: glass from side to side
    for cy in range(2):
        for cx in range(2):
            x, y = cx * cell, cy * cell
            frame(p, x + 14, y + 26, cell - 28, 360, 0x59628c, (1 / 3, 2 / 3), (.78,), 8, .15)
            p.rect(x + 14, y + 396, cell - 28, 104, 0x2c3358, .05)
            for i in range(17):
                p.rect(x + 22 + i * 28, y + 404, 13, 88, 0x3d4674, .16)
        p.rect(0, y, size, 20, 0x6a74a4, .5)
    for cx in range(2):
        p.rect(cx * cell - 0, 0, 14, size, 0x7580b2, .6)
        p.rect(cx * cell + cell - 14, 0, 14, size, 0x646e9e, .6)
    grain(p, .05)
    walls.append(p)

    p = Paint(size, size, 0x6e4356)     # Homes: brick, with sills and balconies
    bh, bw = 16, 42.6667
    row = p.yy // bh
    column = np.floor((p.xx + (row % 2) * bw / 2) / bw) % 24
    tone = random.random((64, 24))[row, column.astype(int)]
    p.color *= (.72 + .5 * tone)[..., None]
    p.color += np.stack([.05 * (tone > .9), 0 * tone, .06 * (tone < .1)], -1)
    joint = (p.yy % bh < 2) | ((p.xx + (row % 2) * bw / 2) % bw < 2)
    p.height[:] = .08
    p.color[joint] = rgb(0x37293f)
    p.height[joint] = 0
    for cy in range(2):
        for cx in range(2):
            x, y = cx * cell, cy * cell
            p.rect(x + 120, y + 62, 272, 28, 0x9a8494, .34)
            frame(p, x + 134, y + 90, 244, 300, 0xb9aeb8, (.5,), (.42,), 12, .3)
            p.rect(x + 108, y + 390, 296, 24, 0xa89aa8, .5)
            streaks(p, x + 100, y + 414, 312, 98)
            if (cx + cy) % 2:
                p.rect(x + 176, y + 424, 160, 78, 0x8b8f9f, .55)     # An air conditioner
                p.oval(x + 226, y + 463, 32, 32, 0x2d3145, .4)
                p.oval(x + 226, y + 463, 9, 9, 0x9da2b2, .5)
                for i in range(7):
                    p.rect(x + 272, y + 434 + i * 9, 52, 4, 0x40465c, .45)
            else:
                for i in range(12):                                   # A flower box and rail
                    p.rect(x + 126 + i * 23, y + 330, 5, 62, 0x1e1a30, .62, 0)
                p.rect(x + 118, y + 324, 276, 8, 0x2b2542, .7, 0)
                for i in range(60):
                    p.oval(x + 126 + 260 * random.random(), y + 386 - 34 * random.random() ** 2, 9, 7, [0x2c6b4c, 0x3d8a52, 0x1f4d44, 0xc0507e][int(random.integers(4))], .72)
                p.glass[(p.xx > x + 118) & (p.xx < x + 394) & (p.yy > y + 352) & (p.yy < y + 392)] = 0
    grain(p, .07)
    walls.append(p)

    p = Paint(size, size, 0x59617c)     # Concrete: deep, tall windows
    grain(p, .06, .3, 1.4)
    for i in range(33):
        p.rect(0, i * 32 - 1, size, 2, height=-.06)
        p.color[(i * 32) % size] *= .82
    for cy in range(2):
        for cx in range(2):
            x, y = cx * cell, cy * cell
            for sx in (76, 286):
                p.rect(x + sx - 16, y + 44, 182, 376, 0x707996, .3)
                p.rect(x + sx, y + 60, 150, 344, 0x262b42, -.35)
                frame(p, x + sx + 14, y + 74, 122, 330, 0x353c5a, (), (.3,), 7, .55)
                streaks(p, x + sx - 16, y + 420, 182, 92, .5)
            for hx in (30, 256, 482):
                for hy in (24, 468):
                    p.oval(x + hx, y + hy, 7, 7, 0x2b3048, -.3)
        p.rect(0, cy * cell, size, 7, 0x2a2f46, -.3)
    p.rect(0, 0, 5, size, 0x2a2f46, -.3)
    walls.append(p)

    p = Paint(size, size, 0x353a63)     # Workshops: ribbed metal, pipes and wide windows
    p.height[:] = .12 * np.sin(p.xx / 1024 * 2 * np.pi * 32)
    for cy in range(2):
        for cx in range(2):
            x, y = cx * cell, cy * cell
            p.rect(x + 88, y + 96, 400, 246, 0x4b5282, .3)
            frame(p, x + 106, y + 114, 364, 210, 0x232849, (.25, .5, .75), (.5,), 9, .1)
            for bx in (98, 478):
                for by in range(5):
                    p.oval(x + bx, y + 108 + by * 55, 4, 4, 0x8d95c4, .45)
            p.rect(x + 88, y + 392, 180, 84, 0x282d4e, -.2)
            for i in range(7):
                p.rect(x + 94, y + 398 + i * 11, 168, 6, 0x4c5384, .2)
            p.rect(x + 312, y + 388, 160, 92, 0x4a3f66 if cx else 0x3a4f70, .25)
            for i in range(4):
                p.rect(x + 326 + i * 36, y + 402, 24, 64, 0x596094, .38)
            for px, wide in ((22, 24), (54, 14)):
                t = (p.xx - x - px) / wide
                m = (t >= 0) & (t < 1) & (p.yy >= y) & (p.yy < y + cell)
                p.color[m] = (rgb(0x66608f) * (.35 + 1.1 * np.sin(np.pi * np.clip(t, 0, 1)) ** 1.5)[..., None])[m]
                p.height[m] = .5
                p.rect(x + px - 5, y + 70, wide + 10, 12, 0x8a83b4, .62)
                p.rect(x + px - 5, y + 350, wide + 10, 12, 0x8a83b4, .62)
            streaks(p, x + 88, y + 342, 400, 60, .4)
        p.rect(0, cy * cell, size, 14, 0x6a71a8, .5)
        p.rect(0, cy * cell + 14, size, 6, 0x15182c, -.2)
    grain(p, .06, .35, 1.6)
    walls.append(p)

    full = [np.dstack([w.lit(), w.glass]) for w in walls]
    save('Facade.png', np.vstack([np.hstack(full[:2]), np.hstack(full[2:])]))


def person(p, x, floor, size, pose, coat, skin=0x5a3a34, hair=0x120d18, light=0xffffff, flip=1):
    """Somebody standing at x, drawn in meters from the floor up. Size is the picture's height of one meter."""
    ux, uy = (p.xx + .5 - x) / size * flip, (floor - p.yy - .5) / size

    def limb(points):
        """A soft shape around a line whose thickness changes: x, height and radius."""
        d = np.full(ux.shape, 9.)
        for (ax, ay, ar), (bx, by, br) in zip(points, points[1:]):
            wx, wy = bx - ax, by - ay
            t = np.clip(((ux - ax) * wx + (uy - ay) * wy) / max(wx * wx + wy * wy, 1e-9), 0, 1)
            d = np.minimum(d, np.hypot(ux - ax - wx * t, uy - ay - wy * t) - ar - (br - ar) * t)
        return d

    def melt(*parts, soft=.035):
        d = parts[0]
        for e in parts[1:]:
            h = np.clip(.5 + .5 * (e - d) / soft, 0, 1)
            d = e + (d - e) * h - soft * h * (1 - h)
        return d

    def fill(d, color, shine=.55):
        """Dark on the side toward the street, with the light of the shop along the top edges."""
        cover = np.clip(.5 - d * size, 0, 1)[..., None]
        up = np.clip((np.roll(d, 1, 0) - np.roll(d, -1, 0)) * size * .5, 0, 1)
        rim = (np.exp(-np.clip(-d, 0, 1) / .018) * (.25 + .75 * up))[..., None]
        p.color[:] = p.color * (1 - cover) + cover * (rgb(color) * .62 + rgb(light) * shine * rim * .55)

    legs = melt(limb([(-.08, .92, .10), (-.09, .50, .068), (-.10, .05, .05)]), limb([(.08, .92, .10), (.10, .50, .068), (.12, .05, .05)]), soft=.02)
    side = pose in ('phone', 'cup', 'browse')
    if side:
        legs = melt(limb([(-.01, .92, .10), (-.02, .50, .065), (-.05, .05, .045)]), limb([(.01, .92, .10), (.05, .50, .065), (.04, .05, .045)]), soft=.02)
    if side:                                            # Seen from the side
        body = melt(limb([(-.01, .97, .108), (-.02, 1.12, .100), (.0, 1.30, .125), (-.01, 1.40, .085)]), soft=.05)
        neck, head = limb([(.0, 1.42, .052), (.025, 1.54, .050)]), melt(limb([(.02, 1.63, .092), (.045, 1.615, .085)]), limb([(.075, 1.555, .045), (.06, 1.56, .05)]), limb([(.118, 1.60, .014), (.135, 1.585, .010)]), soft=.03)
        mane = melt(limb([(-.005, 1.66, .098), (.045, 1.70, .070)]), limb([(-.055, 1.60, .062), (-.05, 1.53, .045)]))
    else:                                               # Seen from behind, or facing
        body = melt(limb([(-.05, .95, .115), (.05, .95, .115)]), limb([(-.03, 1.12, .105), (.03, 1.12, .105)]), limb([(-.12, 1.37, .075), (.12, 1.37, .075)]), limb([(-.06, 1.26, .11), (.06, 1.26, .11)]), limb([(0, 1.44, .07), (0, 1.40, .10)]), soft=.06)
        neck, head = limb([(0, 1.42, .055), (0, 1.54, .050)]), melt(limb([(0, 1.645, .083), (0, 1.60, .070)]), limb([(0, 1.56, .045), (0, 1.55, .045)]))
        mane = limb([(0, 1.665, .092), (0, 1.63, .092)]) if pose != 'long' else melt(limb([(0, 1.665, .095), (0, 1.60, .10)]), limb([(0, 1.58, .10), (0, 1.38, .095)]), limb([(-.05, 1.33, .045), (.05, 1.33, .045)]), soft=.08)
    shoulder = 0 if side else .165
    down = lambda s: limb([(s * .17, 1.37, .060), (s * .235, 1.12, .047), (s * .22, .90, .036), (s * .215, .84, .038)])
    fill(legs, 0x14142a, .25)
    if pose == 'phone':
        fill(limb([(-.01, 1.35, .062), (-.03, 1.10, .050), (.17, 1.19, .036)]), coat, .3)
    fill(neck, skin, .3)
    fill(body, coat)
    fill(head, skin)
    fill(mane, hair)
    if pose == 'phone':                                 # Reads a phone, which lights the face
        fill(limb([(0, 1.35, .064), (-.02, 1.10, .050), (.20, 1.24, .036)]), coat, .8); fill(limb([(.20, 1.24, .036), (.24, 1.27, .034)]), skin)
        fill(limb([(.255, 1.24, .012), (.285, 1.34, .012)]), 0xbfe8ff, 1.5); p.glow(x + .25 * size * flip, floor - 1.32 * size, .05 * size, 0x9fd8ff, .45)
    elif pose == 'cup':                                 # Drinks something
        fill(limb([(0, 1.35, .064), (.10, 1.13, .050), (.20, 1.36, .036)]), coat, .8); fill(limb([(.20, 1.36, .036), (.215, 1.42, .034)]), skin); fill(limb([(.215, 1.41, .030), (.22, 1.50, .036)]), 0xf2ead8, 1.)
    elif pose == 'browse':                              # Reaches for a shelf
        fill(limb([(0, 1.35, .064), (.20, 1.36, .046), (.40, 1.56, .034)]), coat, .8); fill(limb([(.40, 1.56, .034), (.45, 1.60, .030)]), skin)
        fill(limb([(-.01, 1.35, .062), (-.05, 1.12, .048), (.02, .92, .036)]), coat, .5)
    elif pose == 'hip':                                 # One hand on the hip
        fill(limb([(-.17, 1.37, .060), (-.33, 1.16, .046), (-.17, 1.02, .036)]), coat, .7); fill(down(1), coat, .7)
    elif pose == 'phones':                              # Listens with headphones on
        fill(down(-1), coat, .7); fill(limb([(.17, 1.37, .060), (.33, 1.22, .046), (.15, 1.55, .034)]), coat, .8)
        for s in (-1, 1):
            fill(limb([(s * .095, 1.66, .026), (s * .095, 1.61, .026)]), color_of(light), 1.)
        fill(np.abs(np.hypot(ux, uy - 1.65) - .108) - .011 + np.where(uy < 1.65, 9., 0.), color_of(light), 1.)
    else:                                               # Carries a bag
        fill(down(-1), coat, .7); fill(down(1), coat, .7)
        if pose == 'bag':
            fill(melt(limb([(-.06, 1.31, .075), (.06, 1.31, .075)]), limb([(0, 1.30, .11), (0, 1.12, .12)]), limb([(-.08, 1.07, .07), (.08, 1.07, .07)]), soft=.10), 0x6a2f4a, .6); fill(limb([(-.06, 1.10, .035), (.06, 1.10, .035)]), 0x54243c, .6)


def color_of(c):
    return c if isinstance(c, int) else 0xffffff


def rooms():
    out = np.zeros((1024, 1024, 3))
    moods = [(0xffc27a, 0xb8683c), (0xffd9a0, 0xa07850), (0xbfd4ff, 0x5a6aa8), (0xffb0d0, 0x9a4a80), (0xa8f0e0, 0x3a8080), (0xffe2b8, 0x8a7a9a)]
    for i in range(16):
        light, wall = moods[i % 6]
        p = Paint(256, 256, wall)
        p.color *= (1.05 - .55 * p.yy / 256)[..., None]
        p.rect(0, 212, 256, 44, rgb(wall) * .30)
        p.rect(0, 206, 256, 7, rgb(wall) * 1.25)
        kind = i % 8
        dark = rgb(wall) * .22
        if kind in (0, 5):      # Shelves of books
            for s in range(4):
                y = 60 + s * 38
                x = 26
                while x < 118:
                    w, h = random.integers(4, 11), random.integers(18, 31)
                    p.rect(x, y + 32 - h, w, h, random.random(3) * .55 + .12)
                    x += w + 1
                p.rect(20, y + 32, 106, 5, dark)
            p.rect(150, 150, 84, 62, dark); p.rect(144, 142, 96, 10, rgb(wall) * .5)
            p.glow(192, 112, 26, light, 1.1); p.oval(192, 112, 17, 13, 0xfff2d8); p.rect(190, 122, 4, 22, dark)
        elif kind in (1, 6):    # A sofa, under pictures
            p.rect(44, 150, 160, 40, dark * 1.5); p.rect(34, 166, 180, 46, dark * 1.1); p.rect(34, 158, 20, 54, dark * 1.8); p.rect(194, 158, 20, 54, dark * 1.8)
            for x, w in ((60, 46), (124, 62)):
                p.rect(x - 4, 72, w + 8, 54, dark); p.rect(x, 76, w, 46, random.random(3) * .5 + .3)
            p.oval(150, 104, 14, 12, random.random(3) * .8)
            p.glow(226, 92, 24, light, 1); p.oval(226, 92, 13, 10, 0xfff0d0); p.rect(224, 100, 4, 112, dark)
        elif kind in (2, 7):    # Desks and screens
            for x in (22, 98, 174):
                p.rect(x, 134, 54, 36, 0x0a0f1e); p.rect(x + 3, 137, 48, 29, 0x4fb4ff if x != 98 else 0x7affd0)
                p.glow(x + 27, 150, 16, 0x5ab8ff, .35)
                p.rect(x + 24, 168, 6, 12, 0x0a0f1e); p.rect(x - 8, 180, 72, 32, dark)
            for x in (30, 130):
                p.rect(x, 26, 84, 9, 0xffffff); p.glow(x + 42, 30, 20, light, .5)
        elif kind == 3:         # Somebody at the window, and a plant
            person(p, 92, 262, 112, 'cup' if i < 8 else 'hip', 0x2c2a52 if i < 8 else 0x3a2440, light=light)
            for a in np.linspace(-1.2, 1.2, 9):
                for t in np.linspace(0, 1, 26):
                    p.oval(198 + 46 * t * np.sin(a), 176 - 74 * t * np.cos(a) + 22 * t * t, 6 * (1.1 - t), 5, 0x1d4a38)
            p.rect(184, 176, 28, 36, dark)
            p.glow(150, 40, 40, light, .7)
        else:                   # A television in the dark
            p.color *= .4
            p.rect(74, 96, 116, 70, 0x05070d); p.rect(79, 101, 106, 60, 0x7ab8ff)
            p.glow(132, 130, 52, 0x4d8cff, .8); p.rect(60, 172, 144, 40, 0x0b0f1c)
        p.color *= (.75 + .45 * noise(256, 256, 1.8, 2) * .15)[..., None]
        y, x = i // 4 * 256, i % 4 * 256
        out[y:y + 256, x:x + 256] = np.clip(p.color, 0, 1)
    save('Rooms.png', out)


def neon(out, mask, color, x, y, power=1.0):
    """Bent glass tubes: a white core along the edge of the letters, and light around them."""
    h, w = mask.shape
    pad = np.zeros((h + 160, w + 160)); pad[80:80 + h, 80:80 + w] = mask
    tube = np.clip((blur(pad, 1.2) - blur(pad, 3.4)) * 3.4, 0, 1)
    fill = pad * .30
    light = (.85 * blur(pad, 9) + .75 * blur(pad, 26))[..., None] * rgb(color) + (tube + fill)[..., None] * rgb(color) + (tube ** 1.6)[..., None] * .75
    H, W = out.shape[:2]
    for i in range(h + 160):
        yy = y - 80 + i
        if 0 <= yy < H:
            x0, x1 = max(0, x - 80), min(W, x + w + 80)
            out[yy, x0:x1] += power * light[i, x0 - x + 80:x1 - x + 80]


PINK, BLUE, GOLD, VIOLET, MINT, RED = 0xff2f86, 0x25c8ff, 0xffb52e, 0x9a5cff, 0x3dffa8, 0xff4a3a
HEAVY, ROUND, KANJI = 'Futura-CondensedExtraBold', 'AvenirNext-Heavy', 'HiraginoSansGB-W6'


def shops():
    names = [('RAMEN', HEAVY, RED), ('VINYL', HEAVY, BLUE), ('NOODLE BAR', HEAVY, GOLD), ('ARCADE', HEAVY, PINK),
             ('CAFE 24', HEAVY, MINT), ('SYNTHS', HEAVY, VIOLET), ('TATTOO', HEAVY, PINK), ('HI-FI', HEAVY, BLUE)]
    words = letters([(n, f, 74, 430, 96, 0) for n, f, _ in names])
    crowd = [('cup', 0x3a2440, 1), ('hip', 0x24304e, 1), ('browse', 0x1f3350, 1), ('phones', 0x40243a, 1), ('long', 0x4a2a28, 1), ('cup', 0x26304a, -1), ('bag', 0x2a2450, 1), ('phone', 0x3c2038, -1),
             ('phone', 0x233a3c, 1), ('long', 0x44283c, 1), ('phones', 0x2c2658, 1), ('browse', 0x3a2840, -1), ('hip', 0x3a1e30, 1), ('phone', 0x2a2a44, -1), ('phones', 0x20344a, 1), ('bag', 0x30284c, 1)]
    out = np.zeros((1024, 2048, 3))
    for i, (name, _, color) in enumerate(names):
        p = Paint(512, 512, 0x272a48)
        accent = rgb(color)
        warm_ = [0xffc070, 0x9fd0ff, 0xffb468, 0xff9ad0, 0xffd9a8, 0xc8a8ff, 0xffa0b8, 0xa8e0ff][i]
        warm = rgb([0xffc070, 0x9fd0ff, 0xffb468, 0xff9ad0, 0xffd9a8, 0xc8a8ff, 0xffa0b8, 0xa8e0ff][i])
        # The board above, with a ledge.
        p.rect(0, 0, 512, 18, 0x4a4f80, .5); p.rect(18, 26, 476, 112, 0x10122a, -.1)
        p.rect(0, 146, 512, 12, 0x3c4170, .5)
        # Glass front, a door, and pillars between shops.
        p.rect(26, 172, 330, 262, 0x05060c, -.3); p.rect(376, 172, 112, 318, 0x05060c, -.3)
        inside = (p.xx >= 32) & (p.xx < 350) & (p.yy >= 178) & (p.yy < 428)
        door = (p.xx >= 384) & (p.xx < 480) & (p.yy >= 180) & (p.yy < 484)
        back = warm * (1.0 - .62 * np.clip((p.yy - 178) / 260, 0, 1))[..., None] * (.72 + .28 * np.exp(-((p.xx - 190) / 130.) ** 2))[..., None]
        p.color[inside | door] = back[inside | door]
        for s in range(3):
            y = 232 + s * 58
            for x in range(44, 340, 1 if name in ('VINYL',) else 22):
                if name == 'VINYL':
                    if x % 5 == 0:
                        p.rect(x, y, 4, 34, random.random(3) * .7 + .1)
                    continue
                w, h = random.integers(9, 18), random.integers(14, 38)
                p.rect(x, y + 36 - h, w, h, (random.random(3) * .5 + .08) * (1.4 if s == 1 else .9))
            p.rect(34, y + 36, 314, 5, 0x1c1830)
        if name in ('RAMEN', 'NOODLE BAR'):
            for x in range(34, 350, 46):                    # Cloth hangs over the counter
                p.rect(x, 178, 43, 62, accent * .75); p.rect(x, 178, 43, 6, accent * .4)
                p.oval(x + 21, 212, 11, 11, 0xfff0e0)
        if name == 'ARCADE':
            for x in range(46, 330, 58):
                p.rect(x, 262, 46, 166, 0x0d0b20); p.rect(x + 6, 276, 34, 40, [0x5affd0, 0xff5aa8, 0x6ab0ff][x // 58 % 3]); p.rect(x + 4, 330, 38, 8, 0xffe070)
        for x in (90, 260):                                 # People inside
            if random.random() < .7:
                pose, coat, flip = crowd[i * 2 + (x > 200)]
                person(p, x - 8 if x < 200 else x + 38, 512, 134 + 7 * ((i * 5 + x) % 3 - 1), pose, coat, [0x5a3a34, 0x3a2622, 0x6a4a40][(i + x) % 3], [0x120d18, 0x2a1512, 0x1a1a2c][(i * 2 + x // 90) % 3], warm_, flip)
        for x in (136, 246):
            p.rect(x, 172, 7, 262, 0x343a66, .1)
        p.rect(26, 172, 330, 7, 0x4a5186, .1); p.rect(20, 432, 342, 14, 0x555c94, .4); p.rect(26, 446, 330, 50, 0x1b1d38, .1)
        for k in range(9):
            p.rect(40 + k * 35, 454, 24, 34, 0x272b52, .22)
        p.rect(376, 330, 112, 7, 0x343a66, .1); p.rect(468, 318, 7, 44, 0xd8dcff, .3)
        p.rect(0, 160, 14, 352, 0x444a7c, .6); p.rect(498, 160, 14, 352, 0x3a406e, .6)
        p.rect(0, 496, 512, 16, 0x14162a, .3)
        a = p.lit(.8)
        for x in (110, 270, 432):
            a += (np.exp(-np.hypot((p.xx - x) / 1.4, p.yy - 184) / 24) * .55)[..., None] * warm
        # Light from the sign and the window falls on what is near.
        a += (np.exp(-np.abs(p.yy - 160) / 30.) * .22)[..., None] * accent
        neon(a, words[i], color, 41, 34, 1.0)
        out[i // 4 * 512:i // 4 * 512 + 512, i % 4 * 512:i % 4 * 512 + 512] = np.clip(a, 0, 1)
    save('Shops.png', out)


def signs():
    tall = [('HOTEL', HEAVY, PINK, 82), ('音楽', KANJI, BLUE, 150), ('BEATS', HEAVY, GOLD, 82), ('夜市', KANJI, MINT, 150)]
    wide = [('CROSSFADE', HEAVY, BLUE, 92), ('FEEL THE BEAT', HEAVY, PINK, 62), ('NIGHTFALL FM', HEAVY, VIOLET, 66), ('ON AIR', HEAVY, RED, 120)]
    words = letters([(t, f, s, 200, 420, 1) for t, f, _, s in tall] + [(t, f, s, 480, 170, 0) for t, f, _, s in wide])
    out = np.zeros((1024, 1024, 3))
    for i, (_, _, color, _) in enumerate(tall):
        a = np.ones((512, 256, 3)) * rgb(0x0b0c1e)
        yy, xx = np.mgrid[0:512, 0:256]
        a += (.10 * (yy % 8 < 2))[..., None] * rgb(color)
        edge = np.minimum(np.minimum(xx, 255 - xx), np.minimum(yy, 511 - yy))
        a[edge < 6] = rgb(0x3a3f68)
        a += (np.exp(-((edge - 16) / 3.) ** 2) * 1.0 + .4 * np.exp(-np.abs(edge - 16) / 12.))[..., None] * rgb([BLUE, PINK, VIOLET, GOLD][i])
        neon(a, words[i], color, 28, 46)
        out[:512, i * 256:i * 256 + 256] = np.clip(a, 0, 1)
    for i, (_, _, color, _) in enumerate(wide):
        yy, xx = np.mgrid[0:256, 0:512]
        two = rgb([PINK, VIOLET, BLUE, GOLD][i])
        a = (rgb(0x140a30)[None, None] + (yy / 256)[..., None] ** 2 * two * .5) * np.ones((256, 512, 1))
        if i < 2:       # A sunset over water, or bars that dance
            sun = np.hypot(xx - 256, yy - 150) < 96
            a[sun & ((yy < 140) | (yy % 14 < 8))] = rgb(0x8a2a4a) * .62 if i == 0 else two * .5
        else:
            tall_ = 40 + 90 * np.abs(np.sin(np.arange(32) * 1.3) * np.sin(np.arange(32) * .37 + 1))
            a[(xx % 16 < 11) & (yy > 250 - tall_[xx // 16])] = two * .55
        a *= (.86 + .14 * (yy % 4 < 2))[..., None]
        edge = np.minimum(np.minimum(xx, 511 - xx), np.minimum(yy, 255 - yy))
        neon(a, words[4 + i], color, 16, 40, .95)
        a[edge < 7] = rgb(0x454b78)
        out[512 + i // 2 * 256:768 + i // 2 * 256, i % 2 * 512:i % 2 * 512 + 512] = np.clip(a, 0, 1)
    save('Signs.png', out)


def cells(size, count, seed):
    """Distance to the nearest and second nearest of some scattered points."""
    points = np.random.default_rng(seed).random((count, 2)) * size
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    warp = 9 * noise(size, size, 1.7, 2), 9 * noise(size, size, 1.7, 2)
    near, next_ = np.full((size, size), 1e9), np.full((size, size), 1e9)
    for py, px in points:
        d = np.hypot((yy + warp[0] - py + size / 2) % size - size / 2, (xx + warp[1] - px + size / 2) % size - size / 2)
        next_ = np.where(d < near, near, np.minimum(next_, d))
        near = np.minimum(near, d)
    return near, next_


def street():
    n = 1024
    asphalt = .46 + .10 * noise(n, n, .15, 60) + .07 * noise(n, n, 1.4, 3)
    asphalt += .30 * (noise(n, n, .5, 90) > 2.0)
    near, next_ = cells(n, 7, 5)
    crack = np.exp(-((next_ - near) / 1.6) ** 2) * (noise(n, n, 1.8, 2) > -.1)
    asphalt -= .30 * crack
    puddle = .5 + .33 * noise(n, n, 2.1, 1)
    yy, xx = np.mgrid[0:n, 0:n]
    slab = 128
    row = yy // slab
    shift = (xx + (row % 2) * slab // 2) % n
    edge = np.minimum(np.minimum(shift % slab, slab - 1 - shift % slab), np.minimum(yy % slab, slab - 1 - yy % slab))
    paving = .42 + .22 * random.random((8, 8))[row, shift // slab] + .05 * noise(n, n, .3, 30)
    paving += .16 * np.exp(-((edge - 5) / 2.) ** 2)
    paving *= 1 - .8 * np.exp(-(edge / 2.6) ** 2)
    save('Street.png', np.dstack([asphalt, puddle, paving]))


def ice():
    n = 1024
    cloudy = np.clip(.5 + .17 * noise(n, n, 2.0, 1) + .06 * noise(n, n, 1.2, 6), 0, 1)
    crack = np.zeros((n, n))
    for count, wide, power, seed in ((9, 2.0, 1, 3), (30, 1.3, .65, 4), (90, .9, .32, 9)):
        near, next_ = cells(n, count, seed)
        gap = next_ - near
        some = np.clip(.5 + .8 * noise(n, n, 1.9, 2), 0, 1)
        crack = np.maximum(crack, power * some * (np.exp(-(gap / wide) ** 2) + .32 * np.exp(-gap / (wide * 7))))
    # Bubbles, frozen on the way up.
    yy, xx = np.mgrid[0:n, 0:n]
    for _ in range(150):
        x, y, r = random.random() * n, random.random() * n, 1.5 + 4 * random.random() ** 3
        d = np.hypot((yy - y + n / 2) % n - n / 2, (xx - x + n / 2) % n - n / 2)
        crack = np.maximum(crack, .55 * np.exp(-((d - r) / 1.1) ** 2))
    # Wind-blown snow: long soft ripples and a sparkling grain.
    drift = blur(noise(n, n, 1.5, 4, (1, .35)), 2)
    snow = .60 + .11 * drift + .045 * noise(n, n, .2, 80) + .30 * (noise(n, n, .1, 120) > 3.1)
    save('Ice.png', np.dstack([cloudy, np.clip(crack, 0, 1), snow]))


def scattered(n, k, seed, warp=0., rough=1.8):
    """Distances to the nearest two points of a jittered grid of k by k, quick for large k."""
    jitter = np.random.default_rng(seed).random((k, k, 2))
    yy, xx = np.mgrid[0:n, 0:n] / n * k
    if warp:
        yy, xx = yy + warp * noise(n, n, rough, 2), xx + warp * noise(n, n, rough, 2)
    cy, cx = np.floor(yy).astype(int), np.floor(xx).astype(int)
    near, next_ = np.full((n, n), 9.), np.full((n, n), 9.)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            at = jitter[(cy + dy) % k, (cx + dx) % k]
            d = np.hypot(cy + dy + at[..., 0] - yy, cx + dx + at[..., 1] - xx)
            next_ = np.where(d < near, near, np.minimum(next_, d))
            near = np.minimum(near, d)
    return near, next_


def reef():
    n = 1024
    # Coral: small cups packed together, each with a dark mouth and a pale rim, on lumpy ground.
    near, next_ = scattered(n, 34, 3, .10)
    rim = np.exp(-((near - .30) / .11) ** 2)
    polyp = .40 + .42 * rim - .34 * np.exp(-(near / .15) ** 2) - .20 * np.exp(-((next_ - near) / .09) ** 2)
    polyp += .10 * noise(n, n, 1.6, 3) + .04 * noise(n, n, .3, 90)
    # Sunlight that waves have gathered into a net of bright lines.
    net = np.zeros((n, n))
    for k, power, seed in ((5, 1., 7), (9, .55, 8)):
        near, next_ = scattered(n, k, seed, .30, 3.2)
        gap = next_ - near
        net += power * (np.exp(-(gap / .085) ** 2) + .42 * np.exp(-gap / .16))
    net *= .75 + .25 * np.clip(noise(n, n, 2.6, 2), -1, 1.5)
    # Sand in ripples, with grains and bits of shell.
    yy, xx = np.mgrid[0:n, 0:n] / n
    phase = 2 * np.pi * (13 * yy + .55 * noise(n, n, 2.1, 1) + 2 * xx)
    ripple = (.5 + .5 * np.sin(phase + .55 * np.sin(phase)))
    sand = .34 + .30 * ripple + .05 * noise(n, n, .15, 100) + .07 * noise(n, n, 1.5, 3) + .30 * (noise(n, n, .2, 90) > 3.0)
    save('Reef.png', np.dstack([polyp, np.clip(net * .8, 0, 1), sand]))


def temple():
    n = 1024
    # Marble: soft clouds, with veins of several widths that branch and fade.
    marble = .74 + .06 * noise(n, n, 1.9, 1) + .02 * noise(n, n, .6, 20)
    for low, wide, power in ((1, .035, .34), (2, .022, .22), (4, .020, .12)):
        fold = np.abs(noise(n, n, 2.35, low))
        some = np.clip(.45 + .6 * noise(n, n, 1.9, 1), 0, 1)
        marble -= power * some * (np.exp(-(fold / wide) ** 2) + .40 * np.exp(-fold / (wide * 5)))
    # Four carved bands, each a quarter high: a meander, waves, leaves and sunken panels.
    h = np.zeros((n, n))
    q = n // 4
    key = ['11111111', '10000000', '10111110', '10100010', '10101110', '10100000', '10111111', '00000000']
    key = np.array([[int(c) for c in row] for row in key], float)
    h[:q] = np.kron(np.pad(np.tile(key, (1, 8)), ((1, 1), (0, 0))), np.ones((q // 10 + 1, n // 64)))[:q, :n] * .8
    yy, xx = np.mgrid[0:q, 0:n]
    u, v = (xx % 128) / 128 - .5, yy / q - .5
    r, a = np.hypot(u, v * .9), np.arctan2(v, u)
    h[q:2 * q] = .8 * np.clip(3 * np.cos(a - 26 * r) * np.clip(1.6 - 3.2 * r, 0, 1) + .2, 0, 1)
    u, v = (xx % 64) / 64, np.abs(yy / q - .5) * 2
    leaf = 1 - np.abs((u - .55 * v) % 1 - .5) * 2
    h[2 * q:3 * q] = np.clip(1.4 * leaf - .5 - .5 * np.maximum(0, v - .72) * 6, 0, 1) * (v < .9) + .6 * (v < .07)
    u, v = np.abs((xx % 256) / 256 - .5) * 2, np.abs(yy / q - .5) * 2
    edge = 1 - np.maximum(u, v)
    rose = np.hypot((xx % 256) / 256 - .5, yy / q - .5)
    petal = np.clip(1.2 - rose / (.22 + .07 * np.cos(8 * np.arctan2(yy / q - .5, (xx % 256) / 256 - .5))), 0, 1)
    h[3 * q:] = np.where(edge < .14, .9, np.where(edge < .28, .5, .1)) + .7 * petal * (edge > .28)
    h = np.clip(blur(h, 1.6), 0, 1)
    up, across = np.roll(h, 2, 0) - np.roll(h, -2, 0), np.roll(h, 2, 1) - np.roll(h, -2, 1)
    carved = .34 + .34 * h - .55 * np.clip(up, -.6, .6) - .22 * np.clip(across, -.6, .6) - .5 * np.clip(blur(h, 10) - h, 0, 1)
    # Weathered rock and turf.
    near, next_ = scattered(n, 9, 21, .12)
    rough = .46 + .11 * noise(n, n, 1.4, 3) + .07 * noise(n, n, .5, 40) - .34 * np.exp(-((next_ - near) / .05) ** 2)
    save('Temple.png', np.dstack([marble, carved, rough]))


if __name__ == '__main__':
    for work in (facades, rooms, shops, signs, street, ice, reef, temple):
        if len(sys.argv) < 2 or work.__name__ in sys.argv[1:]:
            work()
