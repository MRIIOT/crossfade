"""Paint the texture that everything solid in Crossfade shares.

python tools/make-textures.py, then run unreal/Scripts/make_content.py.
Red is worn metal panels, green is rock and blue is thin engraved lines. It repeats in
both directions. Needs numpy and ffmpeg.
"""
import subprocess
from pathlib import Path

import numpy as np

SIZE = 1024
OUT = Path(__file__).resolve().parent.parent / 'unreal/Art/Surface.png'
random = np.random.default_rng(41)


def clouds(power, low=1, stretch=(1, 1)):
    """Noise that repeats, rougher for a smaller power."""
    f = np.fft.fftfreq(SIZE, 1 / SIZE)
    far = np.hypot(f[:, None] * stretch[0], f[None, :] * stretch[1])
    keep = np.where(far >= low, np.maximum(far, 1) ** -power, 0)
    out = np.fft.ifft2(np.fft.fft2(random.normal(size=(SIZE, SIZE))) * keep).real
    return (out - out.mean()) / out.std()


def panels():
    """Plates of many sizes, each at its own height, with grooves and bolts between them."""
    height, groove = np.zeros((SIZE, SIZE)), np.zeros((SIZE, SIZE))
    lines = np.zeros((SIZE, SIZE))

    def split(x, y, w, h, depth):
        if depth and (max(w, h) > 260 or (max(w, h) > 90 and random.random() < .72)):
            at = int((w if w >= h else h) * random.choice([.33, .5, .5, .67]) / 8) * 8
            if w >= h:
                split(x, y, at, h, depth - 1), split(x + at, y, w - at, h, depth - 1)
            else:
                split(x, y, w, at, depth - 1), split(x, y + at, w, h - at, depth - 1)
            return
        r = slice(y, y + h), slice(x, x + w)
        yy, xx = np.mgrid[0:h, 0:w]
        edge = np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy))
        height[r] = random.uniform(.35, .75) + .10 * np.clip((h / 2 - yy) / h, -1, 1)
        groove[r] = np.exp(-(edge / 2.4) ** 2)
        # A bright worn edge just inside the groove.
        height[r] += .22 * np.exp(-((edge - 6) / 1.8) ** 2)
        if min(w, h) > 70:
            for cy in (14, h - 15):
                for cx in (14, w - 15):
                    d = np.hypot(yy - cy, xx - cx)
                    height[r] += .3 * np.exp(-(d / 3) ** 2) - .3 * np.exp(-((d - 5) / 1.5) ** 2)
            kind = random.random()
            if kind < .28:
                inside = (edge > 24) & (yy % 14 < 5)
                height[r] -= .25 * inside
            elif kind < .9:
                # Lines that turn corners, ending in a dot.
                for _ in range(int(random.integers(3, 7))):
                    px, py = int(random.integers(22, w - 22)), int(random.integers(22, h - 22))
                    for turn in range(3):
                        if turn % 2:
                            to = int(random.integers(22, h - 22))
                            lines[y + min(py, to):y + max(py, to) + 1, x + px - 1:x + px + 2] = 1
                            py = to
                        else:
                            to = int(random.integers(22, w - 22))
                            lines[y + py - 1:y + py + 2, x + min(px, to):x + max(px, to) + 1] = 1
                            px = to
                    lines[r][np.hypot(yy - py, xx - px) < 5] = 1

    split(0, 0, SIZE, SIZE, 9)
    grain = clouds(.3, 20, (1, .06))
    wear = clouds(1.6, 3)
    metal = height + .035 * grain + .05 * wear
    scratched = clouds(1.1, 6, (.12, 1)) > 2.3
    return metal * (1 - .8 * groove) + .16 * scratched, lines


def rock():
    """Cracked stone: cells with sharp borders, over rough noise."""
    points = random.random((46, 2)) * SIZE
    yy, xx = np.mgrid[0:SIZE, 0:SIZE].astype(float)
    bend = 26 * clouds(1.9, 2), 26 * clouds(1.9, 2)
    first, second, owner = np.full((SIZE, SIZE), 1e9), np.full((SIZE, SIZE), 1e9), np.zeros((SIZE, SIZE), int)
    for i, (px, py) in enumerate(points):
        dx = (xx + bend[0] - px + SIZE / 2) % SIZE - SIZE / 2
        dy = (yy + bend[1] - py + SIZE / 2) % SIZE - SIZE / 2
        d = np.hypot(dx, dy)
        near = d < first
        second = np.where(near, first, np.minimum(second, d))
        owner[near] = i
        first = np.where(near, d, first)
    crack = np.exp(-((second - first) / 7) ** 2)
    tone = random.uniform(-.13, .13, len(points))[owner]
    return (.5 + tone + .11 * clouds(1.5, 3) + .055 * clouds(.7, 30)) * (1 - .62 * crack)


def main():
    metal, lines = panels()
    image = np.stack([metal, rock(), lines], -1)
    data = (np.clip(image, 0, 1) * 255).round().astype(np.uint8)
    OUT.parent.mkdir(exist_ok=True)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{SIZE}x{SIZE}', '-i', '-', str(OUT)], input=data.tobytes(), check=True)
    print(f'{OUT.name}: average {data.reshape(-1, 3).mean(0).round()}')


main()
