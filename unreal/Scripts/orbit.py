"""Bake original Orbit UI materials with blender -b -t 4 -P Scripts/orbit.py."""
import bpy
import numpy as np
from pathlib import Path

dest = Path(__file__).resolve().parents[1] / 'Content/MenuArt/Orbit'
dest.mkdir(exist_ok=True)
n = 384
y, x = (np.indices((n, n), dtype=np.float32) + .5) * 2 / n - 1
r, a = np.hypot(x, y), np.arctan2(y, x)
ice, rose = (20, 232, 255), (255, 21, 87)
white = (255, 255, 255)


def sat(t):
    return np.clip(t, 0, 1)


def rgb(t):
    return np.asarray(t)[..., None]


def save(name, color, alpha=1):
    # Byte-backed images store display values, with separate straight alpha.
    pix = np.ones((n, n, 4), np.float32)
    pix[:, :, :3] = sat(color / 255)
    pix[:, :, 3] = sat(alpha)
    im = bpy.data.images.new(name, width=n, height=n, alpha=True)
    im.alpha_mode = 'STRAIGHT'
    im.pixels.foreach_set(pix.ravel())
    im.filepath_raw = str(dest / (name + '.png'))
    im.file_format = 'PNG'
    im.save()
    bpy.data.images.remove(im)


def glow(d, width):
    return np.exp(-np.abs(d) / width)


def rim(d, color):
    return (rgb(glow(d, .058) * .7 + glow(d, .019) * .8) * color
            + rgb(glow(d, .007)) * white)


def segment(p, q):
    u, v = q[0]-p[0], q[1]-p[1]
    t = sat(((x-p[0])*u + (y-p[1])*v) / (u*u + v*v))
    return np.hypot(x-p[0]-t*u, y-p[1]-t*v)


# Annular pressing with an open centre. The runtime places album art behind it.
shine = np.cos(a - 1.04)**16 + .55*np.cos(a + .73)**18
grooves = np.sin(360*r) * .42 + np.sin(187*r)*.3 + np.sin(73*r)*.23
vinyl = (12 + 58*shine) * (1 + .46*grooves)
for radius in [.58, .645, .75, .816, .898, .964]:
    vinyl += glow(r-radius, .004)*28 - glow(r-radius+.013, .005)*12
disc = rgb(vinyl) * (.89, .86, 1.15) + (4, 2, 13)
disc += rgb(glow(r-.978, .006)+glow(r-.54, .006)) * (160, 163, 212)
save('Vinyl', disc, sat((.99-r)*180)*sat((r-.53)*180))
save('Halo', np.ones_like(disc)*ice + rgb(glow(r-.83, .011))*white,
     glow(r-.83, .055)*.9 + glow(r-.83, .013))
base = (5, 4, 23) + rgb(r*r)*[12, 8, 25] + rgb(shine*glow(r-.81, .045))*[70, 52, 95]
for name, color in [('Dial', ice), ('Danger', rose)]:
    save(name, base + rim(r-.855, color), sat((.867-r)*180) + glow(r-.86, .049))
# Rounded triangle made from the distance to the three sides.
d = np.minimum.reduce([segment((-.61,-.63),(-.61,.63)), segment((-.61,.63),(.64,0)),
                       segment((.64,0),(-.61,-.63))])
d = np.where((x > -.61) & (abs(y) < (.64-x)*.504), -d, d) - .165
save('Play', (1, 20, 43) + rim(d, ice) + rgb(glow(d,.17))*(0,80,85),
     sat(-d*180) + glow(d,.067))
# Sunset label with a striated sun and three mountain ridges.
sky = rgb(sat((y+1)*.58)) * (135,-7,92) + (95,26,139)
sun = np.hypot(x, y-.19)
sky += rgb(glow(sun-.62, .27))*(110,50,30)
sky = np.where(rgb((sun < .62) & ((y > .14) | (np.mod(y,.105) > .023))),
               (255,75,96)+rgb(y)*(0,179,-18), sky)
for i, shade in enumerate([(111,28,155),(60,13,106),(13,5,54)]):
    ridge = abs(x)*.57 - .28 - i*.17 + np.interp(x, np.linspace(-1,1,17),
                                                    np.random.default_rng(i).uniform(-.15,.15,17))
    sky = np.where(rgb(y < ridge), shade, sky)
save('Sunset', sky)
# Alternate pressings for files without embedded or cached artwork.
for i, hue in enumerate([(28,255,202), (255,84,35), (82,108,255)]):
    waves = np.zeros_like(r)
    for j in range(14):
        height = .35*np.sin(4*x + j*.12 + 2*i) + .16*np.cos(7*x + .21*j) + j*.054 - .39
        waves += glow(y-height, .021)
    save('Wave'+str(i), (19,7,65) + rgb(waves)*hue + rgb(glow(r-.69, .32))*(62,9,51))
# Segmented arcs, ranging from left to right through twelve o'clock.
angle = np.arctan2(-y, x) % (2*np.pi)
for level in range(3):
    t = (angle - np.pi) / np.pi * 3
    on = (t > 0) & (t < 3) & (t % 1 > .04) & (t % 1 < .96)
    mask = on & (r > .56) & (r < .903)
    save('Level'+str(level), np.where(rgb(t < level+1), ice, (68,57,100)) + rgb(glow(r-.9,.025))*55, mask)
for hand in range(3):
    art, alpha = np.zeros_like(disc), np.zeros_like(r)
    for h, color in enumerate([(255,100,12), ice]):
        if hand not in (2,h):
            continue
        s = 1 if h == 0 else -1
        for p,q,w,tint in [((-.77,-.77),(-.41,-.41),.105,(44,41,71)),
                           ((-.79,-.79),(-.74,-.74),.117,color),
                           ((-.45,-.45),(.75,.75),.09,color),
                           ((-.64,-.24),(-.24,-.64),.068,(190,206,239)),
                           ((-.66,-.43),(-.43,-.66),.041,color),
                           ((-.72,-.55),(-.55,-.72),.028,(162,178,217))]:
            edge = segment((s*p[0],p[1]), (s*q[0],q[1]))
            art = np.where(rgb(edge < w+.024), (8,6,27), art)
            art = np.where(rgb(edge < w), tint, art)
            art += rgb(glow(edge, w*.53))*white
            if tint == color:
                art += rgb(glow(edge,.16))*color
                art += rgb(sat((w*.65-edge)*120))*white
            alpha = np.maximum(alpha, sat((w-edge)*200) + glow(edge,.092))
    save('Hand'+str(hand), art, alpha)
# Silhouettes for buttons. White pixels are tinted by Slate.
def icon(name, mask):
    save(name, np.full_like(disc,255), mask)


icon('Gear', (r>.31) & ((r<.66) | ((np.cos(8*a)>.3) & (r<.84))))
# The stem and tapered head share a radius so the arrow follows the arc.
start, shoulder, tip = -2.43, 2.51, 3.22
phase = (a - start) % (2*np.pi) + start
stem = (abs(r-.62) < .092) & (phase <= shoulder)
head = (phase >= shoulder) & (abs(r-.62) < .315*(tip-phase)/(tip-shoulder))
cap = np.hypot(x-.62*np.cos(start), y-.62*np.sin(start)) < .092
icon('Restart', stem | head | cap)
icon('Songs', ((x>-.40) & (x<.64) & (y>.44+.18*x) & (y<.74+.18*x))
     | (segment((-.32,-.49),(-.32,.51))<.08) | (segment((.56,-.33),(.56,.68))<.08)
     | (np.hypot(x+.51, (y+.49)*1.2)<.27) | (np.hypot(x-.37, (y+.33)*1.2)<.27))
icon('Power', ((abs(r-.65)<.085) & ((abs(x)>.27) | (y<0))) | (segment((0,.1),(0,.87))<.09))
icon('Bin', ((abs(x)<.47) & (y<.31) & (y>-.72) & ((abs(abs(x)-.18)>.055) | (y<-.56) | (y>.15)))
     | ((abs(x)<.6) & (abs(y-.48)<.08)) | ((abs(x)<.21) & (abs(y-.61)<.11)))
icon('Pin', ((abs(x)<.4) & (y>-.16) & (y<.62)) | ((abs(x)<.58) & (abs(y+.17)<.1))
     | ((abs(x)<.52) & (abs(y-.64)<.1)) | ((abs(x)<.075) & (y>-.91) & (y<0)))
icon('Speaker', ((x<.02) & (x>-.79) & (abs(y)<np.maximum(.25,.73+x)))
     | ((abs(a)<.85) & ((abs(r-.42)<.055) | (abs(r-.76)<.055))))
