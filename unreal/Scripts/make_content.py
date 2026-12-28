"""Create Crossfade's materials, noise texture and controller mappings.

Run once, and again after editing a shader:
UnrealEditor-Cmd.exe Crossfade.uproject -run=pythonscript -AllowCommandletRendering -script=Scripts/make_content.py
"""
import math
import os
import random
import re
import struct
import tempfile
import zlib

import unreal

FOLDER = '/Game/Crossfade'
tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary


def fresh(name, kind, factory):
    path = f'{FOLDER}/{name}'
    if assets.does_asset_exist(path):
        # Update in place. Unreal can't delete what its settings have loaded.
        made = assets.load_asset(path)
        if isinstance(made, unreal.Material):
            edit.delete_all_material_expressions(made)
        return made
    return tools.create_asset(name, FOLDER, kind, factory)


def make_picture(name):
    # tools/make-textures.py and tools/make-worlds.py paint these. The shaders read them as they are.
    task = unreal.AssetImportTask()
    task.filename = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Art', f'{name}.png')
    task.destination_path = FOLDER
    task.destination_name = f'T_{name}'
    task.automated = task.replace_existing = task.save = True
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(f'{FOLDER}/T_{name}')
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SHARPEN2)
    assets.save_loaded_asset(texture)
    return texture


def make_noise():
    source = random.Random(2389)
    rows = b''.join(b'\0' + bytes(source.randrange(256) for _ in range(256)) for _ in range(256))
    chunk = lambda tag, data: struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    path = os.path.join(tempfile.gettempdir(), 'T_CrossfadeNoise.png')
    with open(path, 'wb') as out:
        out.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 256, 256, 8, 0, 0, 0, 0))
                  + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = FOLDER
    task.destination_name = 'T_Noise'
    task.automated = task.replace_existing = task.save = True
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(f'{FOLDER}/T_Noise')
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_GRAYSCALE)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    assets.save_loaded_asset(texture)
    return texture


# The shaders paint directly in display RGB. Unlit
# materials output linear light, so convert at the end.
HEAD = '''
struct Tools {
  float noise(Texture2D T, SamplerState S, float2 q) { return Texture2DSampleLevel(T, S, q / 256., 0).r; }
  float clouds(Texture2D T, SamplerState S, float2 q) {
    float v = .47 * noise(T, S, q);
    q = float2(1.75 * q.x + q.y, -q.x + 1.75 * q.y);
    v += .28 * noise(T, S, q);
    q = float2(1.75 * q.x + q.y, -q.x + 1.75 * q.y);
    return v + .15 * noise(T, S, q) + .07 * noise(T, S, q * 2.3) + .03 * noise(T, S, q * 5.);
  }
  float box(float2 q, float2 b, float r) {
    float2 d = abs(q) - b + r;
    return length(max(d, 0.)) + min(max(d.x, d.y), 0.) - r;
  }
  float neon(float d, float thickness) {
    d = abs(d);
    return .65 * exp(-d / thickness) + .36 * exp(-d / (thickness * 7.5));
  }
  float3 finish(float3 c) { return pow(saturate(c), 2.2); }
  // A long combo turns a whole world toward another color, without making it brighter or darker.
  float3 grade(float3 c, float amount, float3 tone) {
    c = max(c, 0.);
    float grey = dot(c, float3(.30, .59, .11));
    c = lerp(c, grey * tone, .50 * amount);
    return max(lerp(grey, c, 1. + .50 * amount), 0.);
  }
} t;
'''

SKY = HEAD + '''
float3 dir = normalize(float3(P.y, P.z, -P.x));
float h = dir.y;
float2 q = dir.xy / max(.3, -dir.z);
float facing = smoothstep(.05, .96, -dir.z);
float a = atan2(dir.x, -dir.z);
float vapor = t.clouds(Noise, NoiseSampler, float2(a * 4., h * 9. - 2.3 * a));
float mist = t.clouds(Noise, NoiseSampler, float2(7. * a, h * 28. + vapor * 5.));
float cloud = vapor * .63 + mist * .37;
float center = exp(-abs(a) * 2.6);
float band = exp(-abs(h - .03 + .067 * (vapor - .5)) * 4.);
float3 col = float3(.014, .011, .056) + float3(.035, .04, .15) * vapor;
col += float3(.13, .034, .34) * band;
col += float3(.33, .06, .57) * smoothstep(.38, .84, cloud) * (.35 + band);
col += float3(.64, .075, .23) * band * (.3 + center) * (.55 + cloud);
col += float3(.74, .29, .09) * center * band * band;
col += float3(.66, .31, .11) * exp(-abs(h) * 32.) * center;
float2 v = q - float2(0., .106);
float r = length(v);
float rad = .239;
float d = r - rad;
col += float3(.83, .25, .15) * facing * exp(-abs(d) * 20.);
float disc = 1. - smoothstep(-.001, .001, d);
float lat = v.y + .03 * mist + v.x * .18;
float3 surface = lerp(float3(1.05, .47, .24), float3(.23, .056, .40), smoothstep(-.1, .30, lat));
surface += (.1 * t.clouds(Noise, NoiseSampler, float2(v.x * 15., lat * 115.)) - .06) * float3(1., .7, .4);
surface += float3(.4, .21, .12) * pow(1. - smoothstep(-.12, .17, lat), 2.);
surface += float3(.86, .49, .28) * pow(saturate(r / rad), 15.);
col = lerp(col, surface, disc * facing);
col += float3(.97, .59, .41) * facing * exp(-abs(d) * 370.);
float2 tilt = float2(.96 * v.x - .28 * v.y, .28 * v.x + .96 * v.y);
float orbit = length(tilt * float2(1., 5.9));
float ring = exp(-abs(orbit - .443) * 45.) * .28 + exp(-abs(orbit - .435) * 190.) * .64;
ring += .78 * exp(-abs(orbit - .48) * 330.) + .32 * exp(-abs(orbit - .531) * 380.);
col += facing * float3(1., .52, .27) * ring * (1. - step(0., tilt.y) * disc);
// A streak lights curtains across the sky and wakes the planet, a little more on each beat.
// It steps back as a drop lands, which is bright enough.
float warm = Heat * .72 * (1. - .85 * Drop);
float wave = Sweep * .8 * (1. - .85 * Drop);
float curtain = exp(-abs(h - .36 - .16 * (vapor - .5)) * 7.) * smoothstep(.30, .62, mist + .2 * sin(a * 9. + vapor * 6.));
col += lerp(float3(.05, .62, .66), float3(.72, .16, .80), saturate(h * 1.6 + .4 * sin(a * 3.))) * curtain * warm * (.75 + .25 * Pulse);
col += facing * float3(1., .52, .27) * ring * (1. - step(0., tilt.y) * disc) * warm * (.5 + .4 * Pulse);
col += float3(.95, .36, .30) * facing * exp(-abs(d) * 13.) * warm * (.22 + .22 * Pulse);
col += float3(.45, .85, 1.) * facing * exp(-abs(d - (1. - Sweep) * 1.3) * 13.) * wave * step(0., d);
// Then the whole sky joins in: it turns from purple to teal in waves, rays shine from behind
// the planet, and colors drift over the clouds.
col = lerp(col, float3(col.g * .8, col.r * .75 + col.g * .3, col.b * 1.1 + .04), Blaze * .85 * (1. - disc * facing) * smoothstep(-.25, .75, sin(a * 2.2 + h * 3.5 + vapor * 3. + 1.)));
float rays = pow(.50001 + .5 * sin(atan2(v.y, v.x) * 14. + orbit * .6 + Sweep * 3.), 3.) * exp(-max(0., d) * 1.7) * step(0., d);
col += facing * lerp(float3(1., .45, .22), float3(.85, .2, .8), saturate(d * 1.4)) * rays * Blaze * (1. - .85 * Drop) * (.50 + .45 * Pulse);
col += lerp(float3(.05, .45, .75), float3(.85, .12, .5), .5 + .5 * sin(a * 2. + h * 5.)) * smoothstep(.42, .75, cloud) * smoothstep(-.05, .25, h) * Blaze * (.40 + .35 * Pulse);
// Darkens through a build-up, then opens up as the drop lands.
col *= 1. - .45 * Charge + .6 * Drop + Lift;
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK = HEAD + '''
float3 p = float3(P.y, P.z, -P.x) * .01;
float z = -p.z;
float x = abs(p.x);
float fog = smoothstep(3., 54., z);
float ln = frac((z + Travel) / 2.5);
float3 skin = Texture2DSample(Surface, SurfaceSampler, float2(p.x, z + Travel) / 3.).rgb;
float seam = min(ln, 1. - ln);
float horizon = exp(-x * .94) * smoothstep(1., 15., z);
float3 col = float3(.031, .022, .086);
col += float3(.22, .059, .25) * fog;
col += float3(.62, .11, .26) * horizon * (.85 + .12 * cos(12. * z + 2. * Clock));
col += float3(.35, .1, .52) * exp(-abs(x - 1.55) * 2.7) * (.62 + .2 * Pulse);
col += float3(.32, .127, .52) * t.neon(seam, .0018 + fog * .009);
col += float3(.5, .16, .56) * (t.neon(x - .52, .003) + t.neon(x - 1.16, .004));
col *= 1. - .72 * smoothstep(1.57, 1.6, x);
col *= lerp(1., lerp(.80 + .45 * skin.r, .45 + 1.2 * skin.g, smoothstep(1.57, 1.6, x)), 1. - .7 * fog);
col += lerp(float3(.22, .10, .50), float3(.15, .75, 1.), Heat) * skin.b * step(x, 1.5) * (.06 + .30 * Heat + .35 * Blaze * Pulse) * (1. - fog);
col += float3(.72, .31, 1.) * t.neon(x - 1.5, .018) * (1. + .5 * Pulse);
col += float3(1., .76, 1.) * t.neon(x - 1.5, .004);
col += float3(.47, .28, .8) * t.neon(x - 1.82, .008);
col += float3(.62, .19, .9) * t.neon(x - 2.4, .02);
float glow = exp(-abs(x - 3.5) * 1.3);
col += float3(.34, .13, .69) * glow * (.32 + .68 * pow(max(0., cos((z + Travel - 1.5) * 2.0944)), 4.));
col += float3(.60, .20, .69) * exp(-abs(z - 11.) * .23) * exp(-x * .55);
col += float3(.58, .48, .85) * step(.76, ln) * t.neon(x - 1.27, .012);
col += float3(1., .46, .78) * t.neon(z - .85, .012) * step(x, 1.56);
// The planet shines back from the polished ground, broken up by ripples.
float2 m = float2(p.x, 1.52) / max(z, .5) - float2(0., .106);
float ripple = t.noise(Noise, NoiseSampler, float2(p.x * 1.7, z * 5.)) - .5;
float shine = 1. - smoothstep(-.05, .06, length(m + ripple * float2(.10, .03)) - .239);
shine *= smoothstep(3., 9., z) * (.7 + .6 * ripple);
col += lerp(float3(.95, .36, .30), float3(.55, .12, .50), saturate(m.y * 2.2 + .5)) * shine * (.34 + .10 * Pulse) * lerp(1., .55, step(x, 1.56));
// Plates of the plain beside the track.
float2 plate = abs(frac(float2(x - 1.9, z + Travel) / float2(2.2, 5.)) - .5) * float2(2.2, 5.);
col += float3(.20, .09, .42) * step(1.95, x) * (1. - fog) * exp(-(min(1.1 - plate.x, 2.5 - plate.y)) * 26.);
col *= 1. - .3 * Charge + Lift;
col += float3(.25, .8, 1.) * Charge * (t.neon(x - 1.5, .03) + .5 * t.neon(x - .52, .012));
col += float3(1., .42, .95) * Drop * exp(-abs(z - 2. - (1. - Drop) * 45.) * .4) * step(x, 40.);
// Light runs along the rails toward the player during a streak.
float run = pow(.50001 + .5 * cos((z + Clock * 7.) * 1.35), 10.);
col += lerp(float3(.2, .85, 1.), float3(1., .55, .25), step(p.x, 0.)) * Heat * (t.neon(x - 1.5, .03) * (.35 + 1.1 * run) + .5 * t.neon(x - .52, .010) * run);
col += float3(.35, .12, .55) * Heat * step(x, 1.5) * (.25 + .35 * Pulse) * exp(-z * .06);
col += float3(.45, .85, 1.) * Sweep * exp(-abs(z - 1. - (1. - Sweep) * 38.) * .55) * step(x, 40.);
// A long streak turns the way itself into light, one bar after another.
float bar = pow(.50001 + .5 * cos((z + Travel) * 1.2566), 6.);
col += lerp(float3(.1, .6, 1.), float3(1., .25, .65), .5 + .5 * sin(z * .35 - Clock * 2.)) * Blaze * step(x, 1.5) * bar * (.16 + .34 * Pulse) * exp(-z * .05);
col *= .45 + .55 * smoothstep(-2., 3., z);
return t.finish(col);
'''

# Nightfall: beside the way, a plain of dark glass mirrors the sky, with light in its cracks and mist that creeps over it.
TRACK0 = TRACK.replace('col *= .45 + .55 * smoothstep(-2., 3., z);', '''float2 flow = float2(p.x, z + Travel);
float side = smoothstep(1.57, 1.64, x);
float rock = Texture2DSample(Surface, SurfaceSampler, flow / 7.5).g;
float grit = Texture2DSample(Surface, SurfaceSampler, flow / 2.5).g;
float away = length(p.xz);
float rise = 1.52 / max(away, 1.);
float bend = (t.noise(Noise, NoiseSampler, flow * float2(3., 1.3)) - .5) * .30 + (grit - .5) * .22;
float ahead = exp(-abs(p.x) / max(z, 1.) * 1.5) * smoothstep(-1., 5., z);
float3 mirror = lerp(float3(.66, .16, .40), float3(.14, .045, .32), saturate((rise + bend) * 2.4)) * (.22 + .62 * ahead);
mirror += float3(.70, .32, .14) * ahead * ahead * exp(-rise * 7.) * .7;
float3 plain = float3(.050, .030, .125) * (.45 + 1.1 * rock) + mirror * (.35 + .75 * grit) * (.40 + .60 * smoothstep(1., 18., away));
// Cracks, brighter with the beat.
float ridge = abs(t.clouds(Noise, NoiseSampler, flow * .62 + 40.) - .47);
float thin = .006 + away * .0009;
float crack = exp(-ridge / thin) * smoothstep(.40, .58, t.noise(Noise, NoiseSampler, flow * .21 + 9.));
float pulse = .45 + .35 * Pulse + Heat * (.3 + pow(.50001 + .5 * cos((z + Clock * 7.) * .8), 8.)) + .8 * Blaze * Pulse;
plain += lerp(float3(.62, .16, .95), float3(.12, .70, 1.), saturate(.5 + .8 * sin(flow.y * .4189 + p.x * .3))) * crack * pulse * exp(-away * .035);
// Mist.
float mist = t.clouds(Noise, NoiseSampler, flow * float2(.42, .30) + Clock * float2(.10, .04));
plain = lerp(plain, float3(.36, .11, .44) + float3(.30, .12, .02) * ahead, smoothstep(.42, .80, mist) * (.24 + .34 * smoothstep(4., 34., away)));
plain = lerp(plain, float3(.40, .12, .38) + float3(.25, .13, .03) * ahead, smoothstep(22., 80., away) * .75);
col = lerp(col, plain * (1. - .3 * Charge + .4 * Drop + Lift) + col * .75, side);
col *= .45 + .55 * smoothstep(-2., 3., z);''')

# The mountains and structures have their light painted on. Lamps breathe with the beat.
SCENE = HEAD + '''
int stuff = (int)round(Lamp * 20.);
// What floats looks like what stands. Only MOVE0 tells them apart.
stuff = stuff == 12 ? 10 : stuff == 14 ? 6 : stuff;
float3 c = Color;
float z = A.x * .01;
float lamp = step((float)stuff, .5);
float rock = step(9.5, (float)stuff) * step((float)stuff, 10.5);
// Every face is flat, so its own slope shows which way to lay the texture.
float3 n = abs(normalize(cross(ddx(P), ddy(P)) + 1e-6));
float2 uv = (n.x > n.y && n.x > n.z ? P.yz : n.y > n.z ? P.xz : P.xy) * .01;
float far = smoothstep(26., 33., length(P.xy) * .01) * rock;
float3 skin = Texture2DSample(Surface, SurfaceSampler, uv * lerp(rock > .5 ? .30 : .55, .055, far)).rgb;
float relief = lerp(skin.r, skin.g, rock);
float run = pow(.50001 + .5 * cos(z * .55 + A.z * .004 + Clock * 3.), 6.);
float glow = .62 + .30 * Pulse + Heat * (.25 + .9 * run) + .8 * Charge * run + Blaze * (.5 + .9 * Pulse) + .8 * Lift;
glow += 1.6 * Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25);
float3 solid = c * lerp(.42 + 1.15 * relief, .45 + 1.1 * relief, rock);
// Fine lines in the metal wake up during a streak.
float vein = skin.b * (1. - rock);
solid += lerp(float3(.30, .12, .75), lerp(float3(.1, .75, 1.), float3(1., .35, .75), .5 + .5 * sin(z * .3 + Clock)), Heat) * vein * (.10 + .55 * Heat * (.35 + .65 * run) + .5 * Blaze * Pulse);
solid = lerp(solid, float3(solid.g * 1.2, solid.r * .8 + solid.g * .4, solid.b * 1.25), Blaze * .7 * (.5 + .5 * sin(z * .12 - Clock * 1.1)));
solid += float3(.1, .75, .8) * Blaze * Pulse * relief * lerp(.10, .35, rock);
float3 lit = lerp(c, lerp(c.brg, c.gbr, .5 + .5 * sin(z * .2 + Clock * 1.3)), .55 * Blaze) * glow;
float3 wn = normalize(W), view = normalize(V);
float3 bounce = reflect(-view, wn);
float edge = pow(1. - saturate(abs(dot(wn, view))), 3.);
[branch] if (stuff == 4) {
  // Black glass, which mirrors the sky. The signs cut into it light up from the ground to the top.
  float sunset = exp(-abs(bounce.z - .08) * 3.2);
  solid = float3(.035, .022, .085) + float3(.20, .07, .34) * saturate(.55 + .45 * bounce.z) * .55;
  solid += float3(.95, .34, .30) * sunset * saturate(.22 + .78 * bounce.x) * .75 + float3(.60, .22, .62) * edge * .55;
  solid *= .72 + .50 * skin.g;
  float2 cell = float2(UV.x * 3., UV.y * 2.4), q = frac(cell) - .5, id = floor(cell);
  float h1 = frac(sin(dot(id, float2(12.99, 78.23))) * 43758.5), h2 = frac(h1 * 17.31), h3 = frac(h1 * 91.7);
  float d = abs(length(q) - .20) + step(h1, .55);
  d = min(d, max(abs(q.x - (h2 > .5 ? .22 : -.22)), abs(q.y) - .30) + step(h2, .30));
  d = min(d, max(abs(q.y - (h3 > .5 ? .27 : -.27)), abs(q.x) - .26) + step(h3, .25));
  d = min(d, max(abs(q.y + q.x * (h3 > .5 ? .8 : -.8)), abs(q.x) - .24) + step(h2, .55));
  float soft = .024 + .6 * max(fwidth(cell.x), 0.) * step(0., UV.x);
  float cut = exp(-max(0., d) / soft) * (.03 / soft + .15) * step(0., UV.x) * step(.12, h1 + h2 * .3);
  float wave = pow(.50001 + .5 * cos(UV.y * 1.25 - Clock * 1.7 + z * .2), 7.);
  float3 hue = lerp(float3(.66, .26, 1.), float3(.16, .80, 1.), saturate(.5 + .9 * sin(z * .21 + UV.y * .35)));
  hue = lerp(hue, float3(1., .45, .35), .6 * Blaze * (.5 + .5 * sin(z * .3 + Clock)));
  solid += hue * cut * (.42 + .30 * Pulse + wave * (.55 + 1.2 * Heat) + .9 * Blaze * Pulse + 1.2 * Charge * wave + 1.4 * Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25));
} else if (stuff == 6) {
  // Crystal: light held near the foot, clear facets, and a bright line where two of them meet.
  float inner = t.clouds(Noise, NoiseSampler, uv * 9. - view.xy * 1.6);
  float facet = min(frac(UV.x), 1. - frac(UV.x));
  float3 gem = lerp(Color, Color.gbr, .45 * Blaze * (.5 + .5 * sin(z * .3 + Clock)));
  gem *= .72 + .56 * skin.g;
  solid = gem * (.16 + .55 * inner + .62 * exp(-UV.y * 2.2) * (.8 + .5 * glow)) + gem * gem * .35 * glow;
  solid += (gem + .25) * exp(-facet * 26.) * .42 + float3(.95, .55, .70) * edge * .40;
  solid += float3(1., .85, .90) * pow(saturate(dot(bounce, normalize(float3(.8, 0., .45)))), 14.) * .8;
} else if (stuff == 19) {
  solid = Color * (.55 + .45 * glow);
}
c = lerp(solid * (1. - .35 * Charge + .5 * Drop + Lift), lit, lamp);
// The far end of the way is lost in the glow of the horizon.
c = lerp(c, float3(.48, .14, .42), smoothstep(30., 72., z) * .55 * step(A.y * A.y, 4.e6));
return t.finish(c);
'''


# Specks in the air start again at the other end once they have crossed nine metres of height.
# Deer in the order CrossfadeWorlds.cpp puts them in: side, X, Z, heading, size, and whether it grazes.
HERD = ((1, 4.15, -3.65, 3.75, 1.1, 0), (1, 5.9, -5.0, 3.3, 1., 0), (-1, 4.0, -11.1, 1.2, 1., 1))


def necks():
    """Where each deer's neck leaves its shoulders, and the way it faces."""
    places, ways = [], []
    for s, x, z, turn, size, graze in HERD:
        w = math.tau / 30
        rise = min(1, max(0, (x - 2.5 - .25 * math.sin(3 * w * z + s)) / 5))
        waves = .30 * math.sin(2 * w * z + s * 1.7 + x * .5) + .22 * math.sin(5 * w * z + x * 1.1 + s) + .10 * math.sin(11 * w * z - x * 1.9)
        bank = -1.6 - .12 + rise * rise * (3 - 2 * rise) * (1.15 + waves) + .045 * max(0, x - 7)
        out, up = .32 * size, (.98 if graze else 1.05) * size
        places.append(f'float4({(-z + out * math.cos(turn)) * 100:.1f}, {(s * x + out * math.sin(turn)) * 100:.1f}, {(bank - .02 + up) * 100:.1f}, {graze}.)')
        ways.append(f'float2({math.cos(turn):.4f}, {math.sin(turn):.4f})')
    return ', '.join(places), ', '.join(ways)


# A drop sends a wave through the ground, out from the player and away. The way itself stays level.
RIPPLE = '''
{
  float out_ = 1. - sqrt(saturate(Drop));
  float gap = (length(A.xy) * .01 - 3. - out_ * 62.) / 5.;
  o.z += 60. * exp(-gap * gap) * saturate(Drop * 6.) * smoothstep(260., 640., abs(P.y));
}'''


def drift(way, sway):
    return f'''
if (stuff == 19) o = float3({sway} * sin(Clock * 1.3 + UV.y * 40.), {sway} * sin(Clock * .9 + UV.y * 70.), (frac(UV.y + {way} * Clock * UV.x) - UV.y) * 900.);{RIPPLE}
return o;
'''


MOVE0 = '''
int stuff = (int)round(Lamp * 20.);
float3 o = 0.;
// Islands rise and sink. The wave runs smoothly along the way, so no island comes apart.
if (stuff == 12 || stuff == 14) o = float3(0., 6. * sin(Clock * .31 + P.x * .003), 20. * sin(Clock * .47 + P.x * .004 + step(0., P.y) * 2.));''' + drift('1.', '26.')


# The other worlds. Each is lit and moves in the same ways, in colors of its own.
def swap(text, *pairs):
    for old, new in pairs:
        if text.count(old) != 1:
            raise RuntimeError(f'Expected once: {old}')
        text = text.replace(old, new)
    return text


# Neon City: a wide street between lit towers, under low clouds that glow from below.
SKY1 = HEAD + '''
float3 dir = normalize(float3(P.y, P.z, -P.x));
float h = dir.y;
float a = atan2(dir.x, -dir.z);
float cloud = t.clouds(Noise, NoiseSampler, float2(a * 3. + 2., h * 7. - a));
float mist = t.clouds(Noise, NoiseSampler, float2(a * 6., h * 20. + cloud * 4.));
float low = exp(-max(0., h) * 5.);
float center = exp(-abs(a) * 1.5);
float3 col = lerp(float3(.026, .022, .098), float3(.13, .055, .26), low);
col += float3(.42, .07, .36) * low * low * (.35 + .65 * center);
col += float3(.50, .22, .55) * exp(-abs(h) * 16.) * center;
col += lerp(float3(.30, .10, .42), float3(.10, .16, .42), saturate(h * 2.)) * smoothstep(.36, .74, cloud * .7 + mist * .3) * (.55 + .60 * low);
// A thin moon behind the clouds.
float2 m = dir.xy / max(.3, -dir.z) - float2(-.34, .62);
float d = length(m) - .085;
float moon = (1. - smoothstep(-.002, .002, d)) * smoothstep(-.004, .004, length(m - float2(.045, .022)) - .082) * step(0., -dir.z);
col += float3(.95, .88, 1.) * moon * (.65 + .35 * mist) + float3(.35, .28, .60) * exp(-abs(d) * 11.) * .5 * step(0., -dir.z);
// Searchlights lean over the city. A streak turns up more of them.
float beams = 0.;
for (int i = 0; i < 5; i++)
{
    float from = (i - 2.) * .42;
    float lean = .34 * sin(i * 2.4 + Heat * 1.2 + Pulse * .05);
    float off = a - from - lean * max(0., h);
    beams += exp(-abs(off) * (26. / (.5 + max(0., h) * 1.8))) * ((i % 2) > 0 ? Heat : .30 + .70 * Heat);
}
col += float3(.42, .38, .95) * beams * smoothstep(0., .10, h) * exp(-max(0., h) * 1.7) * (.34 + .30 * Pulse * Heat);
float warm = Heat * .7 * (1. - .85 * Drop);
col += lerp(float3(.85, .10, .52), float3(.20, .22, 1.), saturate(h * 1.8)) * smoothstep(.36, .72, cloud) * warm * (.32 + .20 * Pulse) * exp(-max(0., h) * 1.2);
col += float3(.55, .45, 1.) * Sweep * exp(-abs(h - (1. - Sweep) * .9) * 12.) * .6 * (1. - .85 * Drop);
col += lerp(float3(.95, .12, .55), float3(.12, .55, .95), .5 + .5 * sin(a * 2.4 + h * 6. + cloud * 3.)) * Blaze * smoothstep(-.02, .16, h) * smoothstep(.34, .72, mist) * (.38 + .36 * Pulse) * (1. - .85 * Drop);
col *= 1. - .45 * Charge + .6 * Drop + Lift;
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK1 = swap(TRACK,
    ('float3 col = float3(.031, .022, .086);', 'float3 col = float3(.020, .022, .060);'),
    ('col += float3(.22, .059, .25) * fog;', 'col += float3(.14, .06, .26) * fog;'),
    ('float3(.62, .11, .26) * horizon', 'float3(.36, .09, .40) * horizon'),
    ('// The planet shines back', '''// Asphalt with cracks, and puddles on it.
float side = step(1.58, x);
float3 road = Texture2DSample(Street, StreetSampler, float2(p.x, z + Travel) / 3.75).rgb;
float wet = smoothstep(.40, .66, road.g);
col = lerp(col, float3(.085, .085, .135) * (.25 + 1.5 * road.r) * (1. - .45 * wet) + col * .55, side);
// The row of shops shines back from the wet ground, where the light really would come from.
float reach = 4.2 / max(x, .4);
float wave = (t.noise(Noise, NoiseSampler, float2(p.x * 9., (z + Travel) * 9.)) - .5) * (1. - wet) + (road.r - .5) * .5 * (1. - wet);
float tall = 1.52 * (reach - 1.) + wave * .55;
float along = (z * reach + Travel + wave * .35) / 3.75;
float which = fmod(floor(along) + (p.x > 0. ? 3. : 0.) + 80., 8.);
float2 spot = float2(p.x > 0. ? 1. - frac(along) : frac(along), 1. - saturate(tall / 3.75));
float blurred = lerp(.030, .004, wet) * (1. + z * .05);
float3 shop = Texture2DSampleGrad(Shops, ShopsSampler, float2((fmod(which, 4.) + clamp(spot.x, .02, .98)) * .25, (floor(which / 4.) + clamp(spot.y, .02, .98)) * .5), float2(blurred, 0.), float2(0., blurred * 3.)).rgb;
shop *= smoothstep(4.2, 3.4, tall) * smoothstep(-.05, .2, tall);
float gloss = lerp(.34, lerp(.70, 1.5, wet), side) * (1. - .8 * fog) * lerp(1., .45 + .8 * wet, side);
col += shop * gloss * (.85 + .20 * Pulse) * step(x, 4.);
// The planet shines back'''),
    # Wet asphalt: the signs shine back in long, broken streaks.
    ('float3(.95, .36, .30), float3(.55, .12, .50), saturate(m.y * 2.2 + .5)) * shine * (.34 + .10 * Pulse) * lerp(1., .55, step(x, 1.56))',
     'float3(.90, .12, .48), float3(.16, .32, .95), saturate(.5 + .9 * sin(floor((z + Travel) / 5.) * 2.4 + step(0., p.x) * 2.))) * smoothstep(1.7, 3.4, x) * saturate(.35 + 1.5 * ripple) * (1. - fog) * (.10 + .06 * Pulse)'),
    # A gutter in place of the plates of the plain.
    ('col += float3(.20, .09, .42) * step(1.95, x) * (1. - fog) * exp(-(min(1.1 - plate.x, 2.5 - plate.y)) * 26.);',
     'col *= 1. - .6 * side * exp(-abs(x - 2.86) * 14.);'),
)

# Neon City. What a triangle is made of comes in the vertex alpha: see EStuff in CrossfadeWorlds.cpp.
SCENE1 = HEAD + '''
int stuff = (int)round(Lamp * 20.);
float3 n = normalize(W);
float3 view = normalize(V);
float3 an = abs(n);
float z = A.x * .01;
float3 m = P * .01;
float high = m.z + 1.6;
float run = pow(.50001 + .5 * cos(z * .55 + A.z * .004 + Clock * 3.), 6.);
float swell = Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25);
float glow = .80 + .28 * Pulse + Heat * (.20 + .6 * run) + .7 * Charge * run + Blaze * (.35 + .6 * Pulse) + 1.3 * swell;
float2 dx = ddx(UV), dy = ddy(UV);
float2 flat_ = an.x > an.y && an.x > an.z ? m.yz : an.y > an.z ? m.xz : m.xy;
float2 fx = ddx(flat_), fy = ddy(flat_);
// Signs color what is near the street, more on the beat. Each house has its own.
float3 spill = lerp(float3(.75, .16, .50), float3(.16, .38, .85), .5 + .5 * sin(m.x * .83 + step(0., m.y) * 2.2 + .35 * high));
spill *= exp(-abs(high - 3.4) * .42) * exp(-max(0., abs(m.y) - 4.) * .5) * (.30 + .16 * Pulse + .30 * Heat * run + .3 * Blaze * Pulse);
float3 c = Color;
float3 col;
[branch] if (stuff == 0) {
  col = lerp(c, lerp(c.brg, c.gbr, .5 + .5 * sin(z * .2 + Clock * 1.3)), .55 * Blaze) * glow + .10;
} else if (stuff == 1) {
  float3 ink = Texture2DSampleGrad(Signs, SignsSampler, UV, dx, dy).rgb;
  col = lerp(ink, ink.gbr, .45 * Blaze * (.5 + .5 * sin(z * .2 + Clock))) * glow;
} else if (stuff == 2) {
  col = Texture2DSampleGrad(Shops, ShopsSampler, UV, dx, dy).rgb * (.88 + .5 * (glow - .80));
} else if (stuff >= 4 && stuff <= 7) {
  // A wall with real rooms behind its windows: follow the view through the glass to the back of the room.
  float2 cell = floor(UV), q = frac(UV);
  float2 at = frac(UV * .5);
  at = clamp(float2(at.x, 1. - at.y), .003, .997) * .5 + float2((stuff - 4) % 2, (stuff - 4) / 2) * .5;
  float4 wall = Texture2DSampleGrad(Facade, FacadeSampler, at, dx * .25, dy * .25);
  float soft = saturate(max(length(dx), length(dy)) * 2.4 - .35);
  float pick = frac(sin(dot(cell, float2(12.99, 78.23)) + floor(c.b * 90.) * 3.7) * 43758.5);
  float other = frac(pick * 17.3);
  float3 ray = an.x > an.y ? float3(-view.y, -view.z, abs(view.x)) : float3(-view.x, -view.z, abs(view.y));
  ray /= float3(1.875, 2.5, 2.4);
  ray = float3(abs(ray.x) < 1e-4 ? 1e-4 : ray.x, abs(ray.y) < 1e-4 ? 1e-4 : ray.y, max(ray.z, 1e-3));
  float2 edge = (step(0., ray.xy) - q) / ray.xy;
  float back = 1. / ray.z, hit = min(back, min(edge.x, edge.y));
  float2 seen = clamp(q + ray.xy * hit, .015, .985);
  float deep = saturate(hit * ray.z);
  float2 tile = float2(floor(pick * 4.), floor(other * 4.));
  float3 room = Texture2DSampleGrad(Rooms, RoomsSampler, (tile + float2(seen.x, 1. - seen.y)) * .25, dx * .25, dy * .25).rgb;
  room *= hit < back - 1e-4 ? .45 + .40 * deep : 1.;
  // Some have the blinds down.
  float blind = step(.72, frac(pick * 7.7)) * step(1. - frac(other * 5.1) * .9, q.y);
  room = lerp(room, float3(.62, .50, .40) * (.70 + .30 * step(.35, frac(q.y * 22.))), blind);
  // The music switches some of the lights on and off.
  float open = lerp(step(.42 - .22 * Heat - .20 * Blaze * Pulse, pick), .56, soft);
  float gaze = pow(1. - saturate(dot(n, view)), 3.);
  float3 sky = lerp(float3(.10, .07, .22), float3(.40, .16, .44), saturate(.6 - reflect(-view, n).z));
  float3 glass = lerp(room * .10, room * (1.25 + .3 * Pulse * Heat + .8 * swell), open) * (1. - .7 * gaze) + sky * (.10 + .9 * gaze);
  float3 solid = wall.rgb * c * 1.35 + wall.rgb * spill * 2.2;
  solid *= .55 + .45 * smoothstep(3.6, 6., high);
  col = lerp(solid, glass, wall.a);
  col = lerp(col, float3(col.g, col.r * .7 + col.g * .4, col.b * 1.15), Blaze * .5 * (.5 + .5 * sin(z * .12 - Clock * 1.1)));
} else if (stuff == 12) {
  // Leaves, lit from the shops.
  // Two layers of leaves, each turned and moved a little from its place.
  float shape = 0., each = 0.;
  for (int i = 0; i < 2; i++)
  {
    float2 q = flat_ * (i ? 17. : 23.) + i * 5.3;
    q += (t.noise(Noise, NoiseSampler, flat_ * 9. + i * 7.) - .5) * 1.6;
    float h = frac(sin(dot(floor(q), float2(12.99, 78.23))) * 43758.5);
    float2 leaf = frac(q) - .5 - .28 * (float2(h, frac(h * 17.3)) - .5);
    float s1, c1;
    sincos(h * 6.28, s1, c1);
    leaf = float2(leaf.x * c1 - leaf.y * s1, leaf.x * s1 + leaf.y * c1);
    float on = smoothstep(.46, .22, length(leaf * float2(1.9, .95))) * (.55 + .45 * smoothstep(0., .06, abs(leaf.x)));
    each = lerp(each, h, step(shape, on));
    shape = max(shape, on);
  }
  float tuft = lerp(.42, .12 + .85 * shape * (.30 + .85 * each), smoothstep(12., 4., length(A.xy) * .01));
  col = c * (.14 + 1.25 * tuft) + spill * (.20 + .8 * tuft) * c * 2.2 + c * pow(1. - saturate(abs(dot(n, view))), 3.) * .25;
} else if (stuff == 13) {
  // Car paint: dark windows above, and the street mirrored below.
  float3 r = reflect(-view, n);
  float window = smoothstep(.10, .20, n.z) * smoothstep(.80, .62, n.z);
  float3 sky = lerp(float3(.85, .30, .62), float3(.12, .12, .36), smoothstep(-.5, .3, r.z));
  c *= .74 + .52 * Texture2DSampleGrad(Surface, SurfaceSampler, flat_ * .8, fx * .8, fy * .8).r;
  col = lerp(c * (.40 + .35 * saturate(n.z)) + sky * .28, float3(.03, .03, .08) + sky * .5, window) + float3(.7, .8, 1.) * pow(saturate(1. - abs(r.z - .3) * 3.), 3.) * .25;
} else if (stuff == 16) {
  // Glossy paint, with wear, flakes of metal in it, and the lights of the street on it.
  float3 skin = Texture2DSampleGrad(Surface, SurfaceSampler, flat_ * 1.1, fx * 1.1, fy * 1.1).rgb;
  float flake = t.noise(Noise, NoiseSampler, flat_ * 260.);
  float3 r = reflect(-view, n);
  float gloss = pow(1. - saturate(dot(n, view)), 3.);
  col = c * (.34 + .30 * saturate(n.z + .3)) * (.66 + .50 * skin.r + .22 * flake) * (.70 + .30 * smoothstep(.15, .7, high));
  col += (spill * 1.4 + float3(.30, .14, .34)) * (.16 + .84 * gloss) + float3(1., .85, .95) * pow(saturate(1. - abs(r.z - .55) * 3.2), 4.) * .38;
} else if (stuff == 18) {
  // Cloth: threads close by, and soft folds.
  float close = saturate(1.4 - length(max(fx, fy)) * 260.);
  float thread = .5 + .25 * sin(flat_.x * 700.) + .25 * sin(flat_.y * 700.);
  float fold = t.noise(Noise, NoiseSampler, flat_ * float2(7., 3.)) * .6 + t.noise(Noise, NoiseSampler, flat_ * 19.) * .4;
  col = c * (.42 + .50 * fold) * lerp(1., .72 + .56 * thread, close) * (.80 + .20 * n.z) + spill * c * 1.8;
} else if (stuff == 14) {
  col = c * (1.1 + .3 * Pulse);
} else if (stuff == 19) {
  col = c * (.42 + .25 * Pulse);
} else if (stuff == 3) {
  float4 slab = float4(Texture2DSampleGrad(Street, StreetSampler, flat_ * .5, fx * .5, fy * .5).rgb, 1.);
  col = c * (.12 + .72 * slab.b) * (1. - .35 * smoothstep(.45, .7, slab.g)) + spill * (.25 + .9 * slab.b);
  // Warm light falls from the windows and the lamps.
  col += float3(.50, .30, .16) * slab.b * exp(-max(0., 4.2 - abs(m.y)) * 1.1) * .8;
} else {
  float metal = step(15., (float)stuff);
  float3 skin = Texture2DSampleGrad(Surface, SurfaceSampler, flat_ * .55, fx * .55, fy * .55).rgb;
  // Stone is dark with soot, and lit by the street below it.
  float grime = lerp(.22 + .62 * skin.g + .16 * t.noise(Noise, NoiseSampler, flat_ * 6.) + .14 * t.noise(Noise, NoiseSampler, flat_ * 70.), .35 + .85 * skin.r, metal);
  col = c * grime * (.55 + .30 * smoothstep(-.6, .8, n.z)) + spill * c * lerp(1.5, 2.2, metal) * (1. - .35 * n.z);
  float3 r = reflect(-view, n);
  col += metal * float3(.45, .30, .60) * pow(saturate(1. - abs(r.z - .15)), 6.) * .30;
}
col *= stuff < 3 ? 1. + .8 * Lift : 1. - .35 * Charge + .5 * Drop + Lift;
// Distance fades into the haze over the city.
col = lerp(col, float3(.20, .09, .32), smoothstep(18., 80., length(A.xy) * .01) * .55 * step(length(A.xy), 8400.));
return t.finish(col);
'''

MOVE1 = '''
int stuff = (int)round(Lamp * 20.);
float3 o = 0.;
// A car crosses one stretch and starts again, just as its double in the next stretch arrives.
if (stuff == 13 || stuff == 14) o = float3(sign(UV.x) * frac(Clock * abs(UV.x) + UV.y) * 3000., 0., 9. * sin(Clock * 1.1 + UV.y * 30.));
// The little trees stir.
else if (stuff == 12) o = float3(sin(Clock * .9 + P.x * .008), sin(Clock * 1.2 + P.x * .011), .5 * sin(Clock * 1.6 + P.y * .03)) * UV.x * 4.;''' + drift('-1.', '0.')

# Aurora: a valley of ice under curtains of green and violet light.
SKY2 = HEAD + '''
float3 dir = normalize(float3(P.y, P.z, -P.x));
float h = dir.y;
float a = atan2(dir.x, -dir.z);
float cloud = t.clouds(Noise, NoiseSampler, float2(a * 3., h * 6. + a));
float3 col = lerp(float3(.010, .030, .085), float3(.030, .115, .20), exp(-max(0., h) * 4.));
col += float3(.08, .30, .34) * exp(-abs(h) * 11.) * (.5 + .5 * exp(-abs(a) * 1.4));
col += float3(.03, .05, .13) * cloud;
// Curtains hang from wavy lines, bright at the hem and fading upward.
float lift = .72 + .34 * Heat + .22 * Blaze;
float3 glow = 0.;
for (int i = 0; i < 3; i++)
{
    float bend = t.clouds(Noise, NoiseSampler, float2(a * (1.3 + .5 * i) + i * 7.3, i * 3.1 + .35 * Heat));
    float hem = .17 + .17 * i + .34 * (bend - .5) + .05 * sin(a * 5. + i * 2.);
    float up = h - hem;
    float folds = .45 + .55 * t.clouds(Noise, NoiseSampler, float2(a * 26. + bend * 9. + i * 5., .4 * i + h * .7));
    float body = smoothstep(-.018, .02, up) * exp(-max(0., up) * (5.2 - 1.4 * Blaze));
    float3 tone = lerp(float3(.10, .95, .52), i == 1 ? float3(.52, .20, .95) : float3(.10, .45, .90), saturate(up * 3.4));
    glow += tone * body * folds * (.54 - .11 * i);
}
col += glow * lift * (.80 + .30 * Pulse * (.3 + Heat)) * (1. - .55 * Charge);
// A streak adds rose to the top of the curtains.
col += float3(.85, .16, .52) * smoothstep(.28, .75, h) * smoothstep(.35, .75, cloud) * (Heat * .30 + Blaze * (.40 + .30 * Pulse));
// A full moon.
float2 m = dir.xy / max(.3, -dir.z) - float2(.36, .60);
float d = length(m) - .092;
float face = step(0., -dir.z);
float sea = t.clouds(Noise, NoiseSampler, m * 16. + 4.);
col = lerp(col, float3(.80, .92, .98) * (.72 + .42 * sea), (1. - smoothstep(-.002, .002, d)) * face);
col += float3(.30, .55, .62) * exp(-max(0., d) * 9.) * step(0., d) * face * (.45 + .25 * Pulse * Heat);
col += float3(.40, 1., .80) * Sweep * exp(-abs(h - (1. - Sweep) * .9) * 11.) * .6 * (1. - .85 * Drop);
col *= 1. - .35 * Charge + .5 * Drop + Lift;
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK2 = swap(TRACK,
    # Clear ice over dark water. Cracks run through it at two depths, and snow has blown across.
    ('// The planet shines back', '''float2 flow = float2(p.x, z + Travel);
float2 look = float2(p.x, z) / 1.52;
float3 top = Texture2DSample(Ice, IceSampler, flow / 3.75).rgb;
float3 under = Texture2DSample(Ice, IceSampler, (flow + look * .22) / 5. + float2(.37, 0.)).rgb;
float3 bed = Texture2DSample(Ice, IceSampler, (flow + look * .75) / 7.5 + float2(.11, 0.)).rgb;
float clear = 1. - .75 * fog;
float3 frozen = float3(.10, .10, .42) * (.35 + .8 * bed.r) + float3(.10, .16, .30) * under.r;
frozen += float3(.50, .45, .95) * (.75 * top.g + .40 * under.g + .20 * bed.g) * clear;
float side = step(1.58, x);
col = lerp(col + frozen * .22, frozen + col * .35, side);
float drift = smoothstep(.70, .98, .45 * top.b + .32 * bed.r + .42 * smoothstep(1.9, 2.75, x) + .05 * sin(flow.y * .84));
col = lerp(col, float3(.34, .32, .56) * (.45 + .75 * top.b), drift * side * clear);
// The planet shines back'''),
    # Sky light on the ice instead of the planet.
    ('float3(.95, .36, .30), float3(.55, .12, .50), saturate(m.y * 2.2 + .5)) * shine * (.34 + .10 * Pulse)',
     'float3(.55, .30, .40), float3(.80, .20, .60), saturate(.5 + ripple)) * smoothstep(2., 12., z) * exp(-abs(p.x + 2. * ripple) * .10) * saturate(.4 + 1.3 * ripple) * (1. - .8 * drift) * (.42 + .14 * Pulse)'),
    ('col += float3(.20, .09, .42) * step(1.95, x) * (1. - fog) * exp(-(min(1.1 - plate.x, 2.5 - plate.y)) * 26.);', ''),
    # Turn the violets of the way to green and blue.
    ('col *= .45 + .55 * smoothstep(-2., 3., z);', 'col = float3(.20 * col.r + .10 * col.g + .10 * col.b, .46 * col.r + .42 * col.g + .20 * col.b, .36 * col.r + .20 * col.g + .72 * col.b) * .88;\ncol *= .45 + .55 * smoothstep(-2., 3., z);'),
)

# Aurora. What a triangle is made of comes in the vertex alpha: see EStuff in CrossfadeWorlds.cpp.
SCENE2 = HEAD + '''
int stuff = (int)round(Lamp * 20.);
float3 n = normalize(W);
float3 view = normalize(V);
float3 an = abs(n);
float z = A.x * .01;
float3 m = P * .01;
float run = pow(.50001 + .5 * cos(z * .55 + A.z * .004 + Clock * 3.), 6.);
float swell = Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25);
float beat = .25 * Pulse + Heat * (.25 + .7 * run) + .6 * Charge * run + Blaze * (.35 + .6 * Pulse) + 1.3 * swell;
float2 flat_ = an.x > an.y && an.x > an.z ? m.yz : an.y > an.z ? m.xz : m.xy;
float2 fx = ddx(flat_), fy = ddy(flat_);
// The curtains overhead light everything from above, green with a little violet.
float3 aurora = lerp(float3(.10, .80, .50), float3(.45, .25, .90), saturate(.5 + .6 * sin(m.x * .21 + m.y * .13)));
aurora = lerp(aurora, float3(.90, .25, .60), .45 * Blaze * (.5 + .5 * sin(z * .2 + Clock)));
// Lanterns warm what is near them. FCrossfadeMesh::Valley puts one every 7.5 metres on each side.
float gap = frac((m.x - (m.y > 0. ? 5.625 : 1.875)) / 7.5 + .5) * 7.5 - 3.75;
float warmth = exp(-length(float3(abs(m.y) - 2.65, gap, m.z + .1)) * 1.15);
float3 c = Color;
float3 col;
float facing = saturate(dot(n, view));
float rim = pow(1. - facing, 3.);
[branch] if (stuff == 0) {
  col = c * (1. + .25 * beat);
} else if (stuff == 19) {
  col = c * (.70 + .3 * beat);
} else if (stuff == 10) {
  // Ice: cracks on the surface, more of them deeper down, and light held inside.
  float3 into = -view + n * dot(view, n);
  float2 slide = (an.x > an.y && an.x > an.z ? into.yz : an.y > an.z ? into.xz : into.xy) / max(facing, .30);
  float3 top = Texture2DSampleGrad(Ice, IceSampler, flat_ * .42, fx * .42, fy * .42).rgb;
  float3 under = Texture2DSampleGrad(Ice, IceSampler, (flat_ + slide * .16) * .55 + .31, fx * .55, fy * .55).rgb;
  float3 deep = Texture2DSampleGrad(Ice, IceSampler, (flat_ + slide * .42) * .33 + .67, fx * .33, fy * .33).rgb;
  float body = .30 * top.r + .45 * under.r + .55 * deep.r;
  col = c * c * (.12 + .75 * body);
  col += float3(.55, .85, .95) * (.38 * top.g + .26 * under.g + .14 * deep.g);
  // Light gathers in the thick middle and along the edges of each facet.
  float held = pow(saturate(deep.r * 1.25), 3.) * (.35 + .65 * facing);
  col += aurora * held * (.30 + .75 * beat);
  float facet = min(frac(UV.x), 1. - frac(UV.x));
  col += float3(.50, .85, .95) * exp(-facet * 34.) * .28 * step(.001, UV.y + UV.x);
  float3 r = reflect(-view, normalize(n + (float3(top.r, under.r, top.b) - .5) * .22));
  col += aurora * smoothstep(.05, .75, r.z) * (.10 + .55 * rim) + float3(.35, .60, .75) * rim * .45;
  col += float3(.90, 1., 1.) * pow(saturate(dot(r, normalize(float3(.62, .32, .70)))), 40.) * .85;
  // Snow has settled where it can.
  float snow = smoothstep(.40, .72, n.z + .5 * (top.b - .6));
  col = lerp(col, float3(.38, .58, .80) * (.35 + .75 * top.b), snow * .85);
  col *= .72 + .28 * smoothstep(-1.6, .6, m.z);
} else if (stuff == 3) {
  float3 near_ = Texture2DSampleGrad(Ice, IceSampler, m.xy * .30, ddx(m.xy) * .30, ddy(m.xy) * .30).rgb;
  float3 wide = Texture2DSampleGrad(Ice, IceSampler, m.xy * .067, ddx(m.xy) * .067, ddy(m.xy) * .067).rgb;
  col = c * (.30 + .75 * near_.b + .35 * (wide.b - .6)) * float3(.40, .60, .84);
  col += float3(.10, .20, .30) * pow(saturate(dot(n, normalize(float3(.55, .50, .55)))), 5.) * (.4 + near_.b);
  col += aurora * (.035 + .10 * rim) * (1. + 1.6 * beat) * (.5 + near_.b);
  // Grains that catch the light as the player goes by.
  float grain = t.noise(Noise, NoiseSampler, floor(m.xy * 90.) + .5) * t.noise(Noise, NoiseSampler, floor(m.xy * 90.) * 1.7 + floor(view.xy * 30.));
  col += float3(.8, 1., 1.) * smoothstep(.80, .92, grain) * smoothstep(9., 2., length(A.xy) * .01) * .6;
} else if (stuff == 4) {
  // Needles run down each bough, under a load of snow.
  float needles = Texture2DSampleGrad(Ice, IceSampler, float2(atan2(n.y, n.x) * 1.3 + m.z * .1, m.z * .35 + UV.x * .4), fx * .6, fy * .6).b;
  col = c * (.30 + .60 * needles) * (.60 + .6 * UV.x);
  float snow = smoothstep(.44, .62, UV.x * .52 + .60 * (needles - .6) + .30 * n.z);
  col = lerp(col, float3(.40, .60, .80) * (.38 + .60 * needles), snow * .85);
  col += aurora * (.05 + .18 * rim) * (.5 + beat);
} else if (stuff == 5) {
  // Mountains: streaks of snow between ribs of rock.
  float2 slope = float2(atan2(m.y, m.x) * 9., m.z * .16);
  float3 big = Texture2DSampleGrad(Ice, IceSampler, slope * .30, fx * .05, fy * .05).rgb;
  float3 small = Texture2DSampleGrad(Ice, IceSampler, flat_ * .11, fx * .11, fy * .11).rgb;
  float snow = smoothstep(.36, .62, n.z * .95 + .55 * (big.r - .5) + .45 * (small.r - .5) + .18 * UV.x);
  col = lerp(c * float3(.20, .30, .44) * (.5 + small.r), c * float3(.58, .76, .94) * (.72 + .35 * small.b), snow);
  col += aurora * (.03 + .10 * saturate(n.z) * (.4 + beat));
  col = lerp(col, float3(.06, .22, .30), saturate(.50 - .10 * m.z) * .75);
} else if (stuff == 8) {
  // Short fur, with frost on its back.
  float hair = t.noise(Noise, NoiseSampler, float2(flat_.x * 60., flat_.y * 160.)) * .5 + t.noise(Noise, NoiseSampler, flat_ * 7.) * .5;
  col = c * (.66 + .30 * hair) + c * rim * .5;
  col = lerp(col, float3(.42, .60, .74), smoothstep(.72, .98, n.z + .5 * (hair - .5)) * .30);
  col += aurora * rim * (.16 + .25 * beat);
} else {
  float3 bark = Texture2DSampleGrad(Ice, IceSampler, flat_ * float2(.5, 1.6), fx, fy).rgb;
  col = c * (.35 + .8 * bark.r) * (1. - .5 * bark.g) + float3(.40, .24, .10) * exp(-abs(m.z) * 1.2) * .10;
}
if (stuff != 0) col += (c * .6 + .25) * float3(1.35, .62, .20) * warmth * (stuff == 6 ? .30 : 1.05 + .5 * Pulse * Heat);
col *= stuff == 0 ? 1. + .8 * Lift : 1. - .35 * Charge + .5 * Drop + Lift;
col = lerp(col, float3(.07, .25, .32), smoothstep(16., 74., length(A.xy) * .01) * .50 * step(length(A.xy), 7400.));
return t.finish(col);
'''

MOVE2 = '''
int stuff = (int)round(Lamp * 20.);
float3 o = 0.;
// Pines lean a little in the wind and their boughs lift. Deer move their heads now and then.
if (stuff == 4) {
  float high = saturate(P.z * .0022 + .2);
  o = float3(sin(Clock * .7 + P.x * .004), sin(Clock * .85 + P.x * .005 + P.y * .003), 0.) * high * high * 5. + float3(0., 0., 3. * UV.x * sin(Clock * 1.5 + P.x * .02 + P.y * .017));
}
else if (stuff == 8) {
  // The neck bends from the shoulders. Those that watch look about, and those that graze look up now and then, or when the drop lands.
  const float4 necks[3] = { NECKS };
  const float2 ways[3] = { WAYS };
  int which = clamp((int)round(UV.y), 0, 2);
  float3 q = P - necks[which].xyz;
  float2 way = ways[which];
  float t = Clock + which * 2.3;
  float look = sin(t * .9) + .45 * sin(t * 2.3);
  float raised = max(smoothstep(.05, .55, sin(t * 1.05)), saturate(Drop * 4.));
  float turn = UV.x * lerp(.75 * clamp(look * 1.3, -1., 1.), .35 * look * raised, necks[which].w);
  float pitch = UV.x * lerp(.10 * sin(t * 1.7) + .15 * saturate(Drop * 4.), 1.15 * raised + .07 * sin(t * 6.) * (1. - raised), necks[which].w);
  float2 flat_ = float2(dot(q.xy, way), dot(q.xy, float2(-way.y, way.x)));
  float s, c;
  sincos(pitch, s, c);
  float3 r = float3(flat_.x * c - q.z * s, flat_.y, flat_.x * s + q.z * c);
  sincos(turn, s, c);
  r.xy = float2(r.x * c - r.y * s, r.x * s + r.y * c);
  o = float3(r.x * way.x - r.y * way.y, r.x * way.y + r.y * way.x, r.z) - q;
  // Weight shifts from leg to leg.
  o.xy += float2(-way.y, way.x) * 3. * sin(t * .8) * saturate(q.z * .01 + 1.);
}'''.replace('NECKS', necks()[0]).replace('WAYS', necks()[1]) + drift('-1.', '30.')

# Deep Reef: the bottom of a warm sea, with the sun high above the waves.
SKY3 = HEAD + '''
float3 dir = normalize(float3(P.y, P.z, -P.x));
float h = dir.y;
float a = atan2(dir.x, -dir.z);
float center = exp(-abs(a) * 1.1);
float3 col = lerp(float3(.010, .105, .200), float3(.018, .200, .330), smoothstep(-.10, .25, h));
col = lerp(col, float3(.055, .420, .520), smoothstep(.15, 1., h));
col += float3(.02, .16, .17) * center * exp(-abs(h - .10) * 3.);
// The surface from below: waves that focus the light, seen at a slant.
float2 s = dir.xz / max(h, .06);
float2 wave = s * 5. + (t.clouds(Noise, NoiseSampler, s * 2.2 + Clock * .22) - .5) * 5.;
float net = 1. - abs(2. * t.clouds(Noise, NoiseSampler, wave + float2(Clock * .5, 0.)) - 1.);
net = pow(saturate(net), 9.) * smoothstep(.16, .55, h);
float2 sun = s - float2(.10, -1.15);
float halo = exp(-dot(sun, sun) * 1.5) * step(0., h);
col += float3(.30, .75, .70) * net * (.25 + 1.2 * halo) * (1. + .35 * Pulse * Heat);
col += float3(.62, .95, .80) * halo * (.42 + .10 * Pulse);
// Shafts of light fan out from the sun and wander.
float2 v = dir.xy / max(.25, -dir.z) - float2(.08, 1.25);
float turn = atan2(v.x, -v.y);
float shaft = t.noise(Noise, NoiseSampler, float2(turn * 13. + Clock * .16, 3.)) * .6 + t.noise(Noise, NoiseSampler, float2(turn * 31. - Clock * .23, 9.)) * .4;
shaft = smoothstep(.42, .86, shaft) * smoothstep(1.35, .1, abs(turn)) * smoothstep(-.12, .5, h) * step(0., -dir.z);
col += float3(.20, .62, .60) * shaft * (.34 + .55 * Heat * (.6 + .4 * Pulse)) * (1. - .7 * Drop);
// A streak wakes what glows in the deep, and a long one fills the water with color.
float haze = t.clouds(Noise, NoiseSampler, float2(a * 4. + Clock * .05, h * 9.));
col += lerp(float3(.10, .85, .70), float3(.45, .25, .95), saturate(.5 + .7 * sin(a * 3. + h * 4.))) * smoothstep(.42, .75, haze) * exp(-abs(h - .18) * 4.) * (.42 * Heat + .5 * Blaze) * (.7 + .3 * Pulse);
// Specks drift in the water, and light up during a streak.
float2 cell = float2(a, h) * 42. + float2(Clock * .10, Clock * -.16);
float2 id = floor(cell);
float2 spot = frac(sin(float2(dot(id, float2(12.99, 78.23)), dot(id, float2(39.35, 11.14)))) * 43758.5);
float spark = exp(-dot(frac(cell) - .25 - .5 * spot, frac(cell) - .25 - .5 * spot) * (260. + 500. * spot.x)) * step(.62, spot.y);
col += float3(.5, 1., .9) * spark * (.22 + .9 * Heat + .7 * Blaze * Pulse) * smoothstep(.75, .1, abs(h - .2));
col += float3(.40, .95, 1.) * Sweep * exp(-abs(h - (1. - Sweep) * .9) * 11.) * .5 * (1. - .85 * Drop);
col *= 1. - .40 * Charge + .5 * Drop + Lift;
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK3 = swap(TRACK,
    ('float3(.95, .36, .30), float3(.55, .12, .50), saturate(m.y * 2.2 + .5)) * shine * (.34 + .10 * Pulse)',
     'float3(.55, .30, .40), float3(.60, .25, .60), saturate(.5 + ripple)) * smoothstep(3., 14., z) * exp(-x * .5) * saturate(.4 + ripple) * (.34 + .10 * Pulse)'),
    ('col += float3(.20, .09, .42) * step(1.95, x) * (1. - fog) * exp(-(min(1.1 - plate.x, 2.5 - plate.y)) * 26.);', ''),
    ('col *= .45 + .55 * smoothstep(-2., 3., z);', '''col = float3(.24 * col.r + .16 * col.g, .30 * col.r + .55 * col.g + .30 * col.b, .30 * col.r + .25 * col.g + .72 * col.b) * .95;
// Sand on both sides, and sunlight that the waves have woven into a net.
float2 flow = float2(p.x, z + Travel);
float sand = Texture2DSample(Reef, ReefSampler, flow / 3.75).b;
float net = min(Texture2DSample(Reef, ReefSampler, flow / 7.5 + Clock * float2(.013, .010)).g, Texture2DSample(Reef, ReefSampler, flow / 6. - Clock * float2(.012, .015) + .5).g);
float side = smoothstep(1.57, 1.68, x);
float3 ground = float3(.20, .40, .40) * (.22 + .95 * sand) + float3(.50, .95, .85) * net * (.75 + .3 * Pulse);
ground = lerp(ground, float3(.018, .200, .310), fog) * (1. - .35 * Charge + .4 * Drop + Lift);
col = lerp(col + float3(.15, .60, .60) * net * .30 * (1. - fog), ground + col * .35, side);
col *= .45 + .55 * smoothstep(-2., 3., z);'''),
)

# Deep Reef. What a triangle is made of comes in the vertex alpha: see EStuff in CrossfadeWorlds.cpp.
SCENE3 = HEAD + '''
int stuff = (int)round(Lamp * 20.);
float3 n = normalize(W);
float3 view = normalize(V);
float z = A.x * .01;
float3 m = P * .01;
float run = pow(.50001 + .5 * cos(z * .55 + A.z * .004 + Clock * 3.), 6.);
float swell = Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25);
float beat = .25 * Pulse + Heat * (.25 + .7 * run) + .6 * Charge * run + Blaze * (.35 + .6 * Pulse) + 1.3 * swell;
// Which way a triangle itself faces decides how a picture lies on it, so that none is smeared.
float3 face = abs(cross(ddx(m), ddy(m)));
float2 flat_ = face.x > face.y && face.x > face.z ? m.yz : face.y > face.z ? m.xz : m.xy;
float2 fx = ddx(flat_), fy = ddy(flat_);
float2 mx = ddx(m.xy), my = ddy(m.xy);
float net = min(Texture2DSampleGrad(Reef, ReefSampler, m.xy / 7.5 + m.z * .06 + Clock * float2(.013, .010), mx / 7.5, my / 7.5).g, Texture2DSampleGrad(Reef, ReefSampler, m.xy / 6. - m.z * .05 - Clock * float2(.012, .015) + .5, mx / 6., my / 6.).g);
net *= saturate(.30 + .85 * n.z);
float facing = saturate(abs(dot(n, view)));
float rim = pow(1. - facing, 3.);
float3 water = lerp(float3(.014, .150, .260), float3(.040, .330, .430), saturate(.12 + .07 * A.z * .01));
float3 c = Color;
float3 col;
[branch] if (stuff == 10) {
  // Coral: cups on its skin, which open and shine as the music plays.
  float cup = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .85, fx * .85, fy * .85).r;
  float wide = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .21, fx * .21, fy * .21).r;
  col = c * (.42 + 1.05 * cup) * (.80 + .60 * wide) + c * rim * .40;
  float tip = smoothstep(.62, .86, cup);
  col += lerp(c, c.gbr, .55 * Blaze * (.5 + .5 * sin(z * .3 + Clock))) * tip * (.12 + 1.05 * beat);
  col += float3(.50, .90, .80) * net * .55;
} else if (stuff == 3) {
  float sand = Texture2DSampleGrad(Reef, ReefSampler, m.xy / 3.75, mx / 3.75, my / 3.75).b;
  col = c * float3(.42, .72, .74) * (.20 + 1.05 * sand) + float3(.50, .95, .85) * net * (.80 + .3 * Pulse);
} else if (stuff == 4) {
  // Leaves let the light through.
  float vein = .35 * t.noise(Noise, NoiseSampler, float2(m.z * 60., UV.y * 40.)) + .75 * Texture2DSampleGrad(Reef, ReefSampler, flat_ * float2(1.9, .7), fx * 1.9, fy * 1.9).b;
  col = c * (.40 + .35 * vein + .55 * saturate(-dot(n, view) * n.z + .3)) + c * float3(.8, 1.2, .5) * smoothstep(1., 9., UV.x) * .5;
  col += float3(.35, .80, .45) * net * .35 + float3(.1, .9, .6) * rim * beat * .25;
} else if (stuff == 5) {
  float near_ = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .16, fx * .16, fy * .16).b;
  float grit = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .55, fx * .55, fy * .55).r;
  float patch_ = t.clouds(Noise, NoiseSampler, flat_ * 2.6);
  // Weed and pink crusts grow on it.
  float3 growth = lerp(float3(.20, .42, .22), float3(.62, .28, .42), smoothstep(.45, .60, t.noise(Noise, NoiseSampler, flat_ * .8 + 7.)));
  col = c * (.22 + .55 * near_ + .45 * grit);
  col = lerp(col, growth * (.25 + 1.0 * grit) * (.45 + .75 * saturate(n.z * .6 + .5)), smoothstep(.46, .62, patch_ + .10 * n.z) * .80);
  col += float3(.45, .90, .85) * net * .62 + float3(.1, .8, .8) * smoothstep(.60, .80, grit) * beat * .16;
} else if (stuff == 6) {
  float pit = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .31, fx * .31, fy * .31).b;
  col = c * float3(.80, .95, .88) * (.52 + .75 * pit) + float3(.5, .9, .8) * net * .6;
  col = lerp(col, float3(.12, .32, .22) * (.5 + pit), smoothstep(.56, .70, t.clouds(Noise, NoiseSampler, flat_ * 3. + 4.)) * .55 * saturate(1. - .22 * m.z));
  col += float3(.15, .75, .65) * rim * (.12 + .5 * beat);
} else if (stuff == 12) {
  // Jellyfish: clear in the middle, bright at the edge, with light that beats inside.
  float stripe = .5 + .5 * cos(atan2(n.y, n.x) * 8.);
  float lit = .16 + .85 * rim + .22 * stripe * (1. - facing) + .35 * pow(facing, 6.);
  col = lerp(water, c, saturate(lit)) + c * (.16 + .55 * beat) * (.35 + rim + .4 * stripe * (1. - facing));
} else if (stuff == 13) {
  // A turtle or a ray, which bring their own colours.
  float skin = Texture2DSampleGrad(Reef, ReefSampler, flat_ * .8, fx * .8, fy * .8).b;
  col = c * (.62 + .55 * skin) + float3(.5, .95, .85) * net * .5 + c * rim * .5;
} else if (stuff == 14) {
  // Scales, a dark back and a pale belly.
  float scale = Texture2DSampleGrad(Reef, ReefSampler, flat_ * 4.5, fx * 4.5, fy * 4.5).r;
  c = lerp(c, lerp(c * .45, saturate(c * 1.1 + .25), smoothstep(.6, -.7, n.z)), .7);
  col = c * (.42 + .75 * scale) + float3(.8, 1., .9) * pow(saturate(1. - abs(dot(reflect(-view, n), float3(.5, 0., .86)) - .8) * 4.), 2.) * .5 + c * beat * .35;
} else if (stuff == 16) {
  col = lerp(water * 1.3, float3(.70, 1., 1.), saturate(rim * 1.1 + pow(saturate(dot(n, normalize(float3(-.5, .3, .8)))), 24.)));
} else if (stuff == 18) {
  float belly = smoothstep(.10, -.45, UV.y);
  float groove = .75 + .25 * step(.35, frac(UV.y * 9.));
  col = lerp(c * (.35 + .30 * t.clouds(Noise, NoiseSampler, m.xy * 3.) + .45 * Texture2DSampleGrad(Reef, ReefSampler, flat_ * .35, fx * .35, fy * .35).b), float3(.42, .62, .70) * groove, belly * .75) + float3(.3, .8, .8) * (net * .45 + rim * beat * .2);
} else col = c * (1. + .3 * beat);
col *= stuff == 0 ? 1. + .8 * Lift : 1. - .35 * Charge + .5 * Drop + Lift;
// Water swallows red first, and then the rest.
float away = length(A.xy) * .01;
col *= lerp(1., float3(.45, .85, 1.), smoothstep(4., 30., away));
col = lerp(col, water * (1. + Lift), 1. - exp(-max(0., away - 4.) * .032));
return t.finish(col);
'''

MOVE3 = '''
int stuff = (int)round(Lamp * 20.);
float3 o = 0.;
if (stuff == 4) o = float3(sin(Clock * .8 + UV.y + P.z * .004), .8 * sin(Clock * .63 + UV.y * 1.7 + P.z * .005), 0.) * pow(max(0., UV.x), 1.2) * 4.2;
else if (stuff == 12) o = float3(5. * sin(Clock * 1.1 + UV.y - UV.x * 2.) * UV.x, 6. * sin(Clock * .9 + UV.y * 1.3 - UV.x * 2.) * UV.x, 14. * sin(Clock * 1.3 + UV.y - .5 * UV.x));
else if (stuff == 13) {
  // The turtle and the ray swim in circles, always headed the way they go.
  float2 q = P.xy - (UV.y > 2.5 ? float2(1900., 640.) : float2(1050., -700.));
  float s, c;
  sincos(Clock * (UV.y > 2.5 ? .30 : -.26), s, c);
  o = float3(q.x * c - q.y * s - q.x, q.x * s + q.y * c - q.y, 34. * sin(Clock * .33 + UV.y) + 34. * UV.x * sin(Clock * 1.7 - UV.x * 1.3 + UV.y));
}
else if (stuff == 14) o = float3(26. * sin(Clock * .45 + UV.y * .3), 9. * sin(Clock * .7 + UV.y) + 5. * UV.x * sin(Clock * 10. + UV.y * 3. - UV.x * 2.5), 6. * sin(Clock * .9 + UV.y * 2.));
else if (stuff == 16) o = float3(4. * sin(Clock * 2. + UV.y), 4. * sin(Clock * 1.7 + UV.y * 2.), 46. * frac(Clock * .8));
else if (stuff == 18) o = float3(0., 0., 95. * sin(Clock * .7 - UV.x * 1.2) * UV.x + 30. * sin(Clock * .35));''' + RIPPLE + '''
return o;
'''

# Sky Temple: marble above a sea of clouds, just after sunrise.
SKY4 = HEAD + '''
float3 dir = normalize(float3(P.y, P.z, -P.x));
float h = dir.y;
float a = atan2(dir.x, -dir.z);
float ahead = step(0., -dir.z);
float glow = exp(-abs(a) * .75);
float3 col = lerp(float3(.78, .44, .36), float3(.40, .34, .56), smoothstep(.0, .34, h));
col = lerp(col, float3(.10, .19, .44), smoothstep(.22, .95, h));
col += float3(.24, .13, .02) * glow * exp(-max(0., h) * 5.);
float2 q = dir.xy / max(.3, -dir.z);
float2 v = q - float2(0., .17);
float r = length(v);
float disc = (1. - smoothstep(.108, .112, r)) * ahead;
col += float3(.55, .30, .10) * exp(-r * 3.6) * ahead * (1. + .25 * Pulse * Heat);
// Rays, stronger during a streak.
float turn = atan2(v.y, v.x);
float ray = t.noise(Noise, NoiseSampler, float2(turn * 9. + Clock * .10, 2.)) * .6 + t.noise(Noise, NoiseSampler, float2(turn * 23. - Clock * .14, 7.)) * .4;
col += float3(.80, .48, .20) * smoothstep(.45, .85, ray) * exp(-r * 1.7) * ahead * (.16 + .50 * Heat + .45 * Blaze * (.6 + .4 * Pulse)) * (1. - .7 * Drop);
col = lerp(col, float3(1., .90, .66), disc);
// Three layers of heaped cloud. Each is bright on the side that faces the sun.
for (int i = 0; i < 3; i++)
{
    float2 u = float2(a * (5.5 - i * 1.2) + i * 17. + Clock * (.030 + .012 * i), h * (15. - 3. * i) + i * 5.);
    float body = t.clouds(Noise, NoiseSampler, u);
    float toward = t.clouds(Noise, NoiseSampler, u + float2(-sign(a) * .30 * saturate(abs(a) * 3.), -.42 + .2 * i));
    float foot = .46 - .19 * i;
    float cover = smoothstep(.02, .17, body - .44 - .9 * max(0., h - foot) - .25 * max(0., -h));
    float light = saturate(.52 + (body - toward) * 2.6);
    float3 heap = lerp(float3(.40, .29, .47), float3(.98, .74, .58), light);
    heap = lerp(heap, float3(.80, .50, .44), .30 * (2 - i));
    heap += float3(.45, .26, .12) * exp(-r * 3.) * ahead * light;
    heap = lerp(heap, lerp(heap.brg, heap.gbr, .5 + .5 * sin(a * 2. + i)), .30 * Blaze * (.6 + .4 * Pulse));
    col = lerp(col, heap, cover * (.55 + .16 * i));
}
// A rainbow answers a streak.
float arc = (length(q - float2(0., -.12)) - .80) / .15;
float3 bow = saturate(1. - abs(arc * 3. - float3(2.5, 1.5, .5)) * .9);
col += bow * ahead * smoothstep(-.02, .12, h) * (.34 * Heat + .30 * Blaze) * (.75 + .25 * Pulse);
col += float3(1., .80, .45) * Sweep * exp(-abs(h - (1. - Sweep) * .9) * 11.) * .45 * (1. - .85 * Drop);
col *= .80 * (1. - .40 * Charge + .35 * Drop + Lift);
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK4 = swap(TRACK,
    ('float3(.95, .36, .30), float3(.55, .12, .50), saturate(m.y * 2.2 + .5)) * shine * (.34 + .10 * Pulse)',
     'float3(.95, .50, .30), float3(.70, .25, .40), saturate(.5 + ripple)) * smoothstep(3., 16., z) * exp(-x * .55) * saturate(.5 + ripple) * (.50 + .12 * Pulse)'),
    ('col += float3(.20, .09, .42) * step(1.95, x) * (1. - fog) * exp(-(min(1.1 - plate.x, 2.5 - plate.y)) * 26.);', ''),
    ('col *= .45 + .55 * smoothstep(-2., 3., z);', '''col = float3(.95 * col.r + .20 * col.g + .12 * col.b, .52 * col.r + .42 * col.g + .20 * col.b, .20 * col.r + .25 * col.g + .42 * col.b) * .95 + float3(.010, .018, .070);
float2 flow = float2(p.x, z + Travel);
// The way is dark, polished stone with veins of gold. Pale slabs lie on both sides of it.
float dark = Texture2DSample(Temple, TempleSampler, flow / 5.).r;
col += float3(.80, .50, .18) * smoothstep(.60, .30, dark) * step(x, 1.5) * (.22 + .5 * Heat * Pulse) * (1. - fog);
float2 slab = float2(x - 1.6, flow.y) / float2(.75, 1.25);
float2 rim = abs(frac(slab) - .5) * float2(.75, 1.25);
float gap = min(.375 - rim.x, .625 - rim.y);
float pick = frac(sin(dot(floor(slab), float2(12.99, 78.23)) + step(0., p.x) * 5.) * 43758.5);
float stone = Texture2DSample(Temple, TempleSampler, flow / 3.75 + pick * .5).r;
float3 paving = lerp(float3(.66, .52, .50), float3(.56, .42, .46), pick) * (.10 + 1.05 * stone) * (1. - .55 * exp(-gap * 60. / (1. + z * .3)));
paving = lerp(paving, float3(.80, .52, .24), exp(-abs(x - 1.72) * 45.) * .8);
paving += float3(.55, .32, .16) * smoothstep(2., 20., z) * exp(-x * .30) * .35;
// Past the terrace there is only a sea of clouds.
float2 drift = float2(p.x, flow.y);
float heap = t.clouds(Noise, NoiseSampler, drift * .55 + Clock * .05), lee = t.clouds(Noise, NoiseSampler, drift * .55 + Clock * .05 + float2(0., .55));
float3 sea = lerp(float3(.44, .32, .50), float3(.98, .76, .62), saturate(.45 + (heap - lee) * 2.4 + .3 * (heap - .5)));
sea = lerp(sea, float3(.80, .50, .42), smoothstep(12., 85., length(p.xz)));
float3 side = lerp(paving * (1. - .5 * fog) + float3(.62, .36, .32) * .5 * fog, sea * .80, step(5.4, x)) * (1. - .35 * Charge + .35 * Drop + Lift);
col = lerp(col, side + col * .16, smoothstep(1.57, 1.62, x));
col *= .45 + .55 * smoothstep(-2., 3., z);'''),
)

# Sky Temple. What a triangle is made of comes in the vertex alpha: see EStuff in CrossfadeWorlds.cpp.
SCENE4 = HEAD + '''
int stuff = (int)round(Lamp * 20.);
float3 n = normalize(W);
float3 view = normalize(V);
float z = A.x * .01;
float3 m = P * .01;
float run = pow(.50001 + .5 * cos(z * .55 + A.z * .004 + Clock * 3.), 6.);
float swell = Sweep * exp(-abs(z - 2. - (1. - Sweep) * 42.) * .25);
float beat = .25 * Pulse + Heat * (.25 + .7 * run) + .6 * Charge * run + Blaze * (.35 + .6 * Pulse) + 1.3 * swell;
// Which way a triangle itself faces decides how a picture lies on it, so that none is smeared.
float3 face = abs(cross(ddx(m), ddy(m)));
float2 flat_ = face.x > face.y && face.x > face.z ? m.yz : face.y > face.z ? m.xz : m.xy;
float2 fx = ddx(flat_), fy = ddy(flat_);
float2 dx = ddx(UV), dy = ddy(UV);
float facing = saturate(abs(dot(n, view)));
float rim = pow(1. - facing, 3.);
float3 r = reflect(-view, n);
float3 sun = normalize(float3(.95, 0., .30));
// Warm light comes low from ahead, and cool light from the sky above.
float warm = saturate(dot(n, sun) * .6 + .4);
float3 light = lerp(float3(.80, .72, .88), float3(1.14, .96, .80), warm);
float3 c = Color;
float3 col;
[branch] if (stuff == 3 || stuff == 6) {
  float stone = Texture2DSampleGrad(Temple, TempleSampler, flat_ * .37 + .13, fx * .37, fy * .37).r;
  float flute = 1.;
  if (stuff == 6) {
    // Hollows run down the shaft, dark on the side away from the sun.
    float u = frac(UV.x * 18.) - .5;
    float fine = saturate(1.6 - length(float2(dx.x, dy.x)) * 18. * 1.6);
    flute = lerp(.80, .58 + .62 * pow(abs(u) * 2., 1.6) + .25 * u * sign(m.y), fine);
  }
  col = c * light * (.12 + .98 * stone) * flute;
  col += float3(1., .82, .58) * pow(saturate(dot(r, sun)), 18.) * .30 + float3(.80, .55, .50) * rim * .16;
  // Gold in the veins wakes with the beat.
  col += float3(1., .62, .20) * smoothstep(.62, .34, stone) * beat * .55;
  col *= .70 + .30 * smoothstep(-1.5, .4, m.z);
} else if (stuff == 8) {
  float relief = Texture2DSampleGrad(Temple, TempleSampler, UV, dx, dy).g;
  float leaf = smoothstep(.50, .68, relief);
  float3 gilt = float3(.95, .62, .24) * (.35 + .9 * relief);
  col = lerp(c * light * (.12 + 1.15 * relief), gilt, leaf * .50) + lerp(float3(1., .60, .20), float3(.95, .35, .65), .6 * Blaze * (.5 + .5 * sin(z * .3 + Clock))) * leaf * beat * .55;
} else if (stuff == 10) {
  // Gold mirrors the sky, the horizon and the clouds below it.
  // Beaten by hand, and darker where it is worn.
  float beaten = Texture2DSampleGrad(Temple, TempleSampler, flat_ * .9, fx * .9, fy * .9).b;
  float band = t.noise(Noise, NoiseSampler, flat_ * 5.) * .10 + (beaten - .5) * .42;
  float3 sky = lerp(float3(.58, .30, .14), float3(1., .70, .34), smoothstep(-.45, .15, r.z + band));
  sky = lerp(sky, float3(.62, .50, .46), smoothstep(.25, .95, r.z + band));
  col = c * sky * (.72 + .95 * beaten) + float3(1., .88, .60) * pow(saturate(dot(r, sun)), 26.) * 1.1 + float3(1., .65, .25) * (rim * .35 + beat * .22);
} else if (stuff == 4) {
  float blade = t.noise(Noise, NoiseSampler, m.xy * 46.) * .6 + t.noise(Noise, NoiseSampler, m.xy * 13.) * .4;
  col = c * light * (.35 + .95 * blade);
  col += float3(1., .70, .78) * smoothstep(.93, .97, t.noise(Noise, NoiseSampler, floor(m.xy * 17.) + .5)) * .5 * step(.5, n.z);
} else if (stuff == 5) {
  float big = Texture2DSampleGrad(Temple, TempleSampler, flat_ * .17, fx * .17, fy * .17).b;
  float small = Texture2DSampleGrad(Temple, TempleSampler, flat_ * .61, fx * .61, fy * .61).b;
  col = c * light * (.10 + .85 * big + .55 * small);
  col = lerp(col, float3(.30, .42, .20) * (.4 + small), smoothstep(.10, .60, n.z + .5 * (big - .5)) * .7);
} else if (stuff == 12) {
  float wisp = t.clouds(Noise, NoiseSampler, flat_ * 1.6);
  col = lerp(float3(.52, .38, .54), float3(1., .80, .66), saturate(warm * .55 + .35 * n.z + .55 * (wisp - .35))) * .88 + float3(.95, .60, .40) * rim * .22;
} else if (stuff == 14) {
  float streak = t.noise(Noise, NoiseSampler, float2(UV.x * 22., UV.y * 7. - Clock * 5.)) * .6 + t.noise(Noise, NoiseSampler, float2(UV.x * 47., UV.y * 15. - Clock * 9.)) * .4;
  col = lerp(float3(.40, .56, .74), float3(1., .95, .90), smoothstep(.30, .72, streak + .25 * UV.y)) * .92 + float3(.3, .7, 1.) * beat * .20;
} else if (stuff == 16) {
  // Close by, two layers of leaves or petals. Far away, only their speckle.
  float shape = 0., each = 0.;
  for (int i = 0; i < 2; i++)
  {
    float2 q = flat_ * (i ? 17. : 23.) + i * 5.3;
    q += (t.noise(Noise, NoiseSampler, flat_ * 9. + i * 7.) - .5) * 1.6;
    float h = frac(sin(dot(floor(q), float2(12.99, 78.23))) * 43758.5);
    float2 leaf = frac(q) - .5 - .28 * (float2(h, frac(h * 17.3)) - .5);
    float s1, c1;
    sincos(h * 6.28, s1, c1);
    leaf = float2(leaf.x * c1 - leaf.y * s1, leaf.x * s1 + leaf.y * c1);
    float on = smoothstep(.46, .22, length(leaf * float2(1.9, .95))) * (.55 + .45 * smoothstep(0., .06, abs(leaf.x)));
    each = lerp(each, h, step(shape, on));
    shape = max(shape, on);
  }
  float tuft = t.noise(Noise, NoiseSampler, flat_ * 34.) * .55 + t.noise(Noise, NoiseSampler, flat_ * 12.) * .45;
  tuft = lerp(tuft, .10 + .85 * shape * (.40 + .70 * each), smoothstep(13., 5., length(A.xy) * .01));
  col = c * light * (.42 + .95 * tuft) + c * rim * .30 + c * smoothstep(.62, .85, tuft) * (.25 + .6 * beat);
} else if (stuff == 13) {
  float barb = t.noise(Noise, NoiseSampler, float2(flat_.x * 24., flat_.y * 120.));
  col = c * light * (.62 + .30 * saturate(n.z + .5) + .22 * barb) + float3(1., .7, .5) * rim * .3;
} else if (stuff == 19) {
  col = c * (.85 + .3 * beat);
} else if (stuff == 18) {
  float weave = .88 + .12 * t.noise(Noise, NoiseSampler, UV * float2(400., 110.));
  float fold = .72 + .34 * sin(UV.x * 6. + UV.y * 9. - Clock * 2.2);
  float edge = max(smoothstep(.36, .40, abs(UV.y - .5)), smoothstep(.90, .92, UV.x));
  float2 s = float2((UV.y - .5) * .74, (UV.x - .40) * 2.7);
  float d = length(s);
  float emblem = max(exp(-pow(abs(d - .19) * 60., 2.)), (1. - smoothstep(.085, .095, d)));
  emblem = max(emblem, step(.105, d) * step(d, .165) * step(.55, cos(atan2(s.y, s.x) * 12.)));
  col = lerp(c * 1.15, float3(1., .72, .30) * (1. + .8 * beat), max(edge, emblem)) * weave * fold;
} else {
  // Fire: white at the heart.
  col = lerp(float3(1., .30, .05), c * float3(1., .92, .70), smoothstep(.15, .85, facing)) * (1. + .35 * beat);
}
col *= stuff == 0 ? 1. + .8 * Lift : .86 * (1. - .35 * Charge + .35 * Drop + Lift);
col = lerp(col, float3(.72, .46, .42), smoothstep(12., 72., length(A.xy) * .01) * .52);
return t.finish(col);
'''

MOVE4 = '''
int stuff = (int)round(Lamp * 20.);
float3 o = 0.;
if (stuff == 0) o = float3(2.2 * sin(Clock * 9. + UV.y * 5.), 2.2 * sin(Clock * 11. + UV.y * 7.), 5. * sin(Clock * 13. + UV.y * 3.)) * UV.x * 2.;
else if (stuff == 16) o = float3(sin(Clock * 1.1 + UV.y), sin(Clock * 1.4 + UV.y * 2.), .5 * sin(Clock * 1.7 + UV.y)) * UV.x * 14.;
else if (stuff == 18) o = float3(-10. * sin(Clock * 2.2 - UV.x * 6. - UV.y * 1.5) - 6., 5. * sin(Clock * 1.3 - UV.x * 4.), 0.) * UV.x;
else if (stuff == 13) {
  // Each flock wheels around a place in the sky, so every dove flies the way it points. They beat their wings, then glide.
  int flock = (int)floor(UV.y * .5 + .01);
  float2 q = P.xy - (flock == 0 ? float2(700., -1000.) : flock == 1 ? float2(1500., 0.) : float2(2400., 1050.));
  float s, c;
  sincos(Clock * (flock == 1 ? -.95 : .95), s, c);
  float beat = lerp(.12, 1., smoothstep(-.5, .1, sin(Clock * 1.3 + UV.y * 2.1)));
  o = float3(q.x * c - q.y * s - q.x, q.x * s + q.y * c - q.y, 40. * sin(Clock * .5 + UV.y * .8) + 260. * Drop + UV.x * (24. + 62. * beat * sin(Clock * 13. + UV.y * 5.)));
}''' + drift('-1.', '48.')



CUBE = HEAD + '''
float3 p = float3(P.y, P.z, -P.x) * .01;
float3 n = normalize(float3(N.y, N.z, -N.x));
float3 normal = normalize(float3(W.y, W.z, -W.x));
float3 view = normalize(float3(V.y, V.z, -V.x));
float3 tint = Tint.rgb;
float3 rv = reflect(-view, normal);
float up = smoothstep(-.57, .58, p.y);
float face = smoothstep(.87, 1., n.z);
float edge = 1. - max(max(abs(n.x), abs(n.y)), abs(n.z));
float fresnel = pow(1. - saturate(dot(normal, view)), 2.);
float3 rich = Rich.rgb;
float3 deep = rich * rich * .21 + float3(0., 0., .025);
float3 hot = lerp(tint, float3(1., .97, .92), .62);
// Quiet faces, so that the bright edges and the arrow stand out.
float3 calm = lerp(dot(rich, float3(.3, .59, .11)), rich, .66) * .52;
float rim = 1.;
// Engraved lines and brushed grain, under dark glass that has a bright rim.
float3 skin = Texture2DSample(Surface, SurfaceSampler, (n.z > .85 ? p.xy : abs(n.x) > abs(n.y) ? p.zy : p.xz) * .92 + .5).rgb;
float3 col = lerp(deep, rich, .10 + .30 * up);
col += rich * (.55 * fresnel + .5 * smoothstep(.02, .10, edge));
col += float3(.9, .92, 1.) * (.7 * pow(max(0., dot(normal, normalize(float3(-.25, .71, .68)))), 30.) + .35 * pow(fresnel, 3.));
col += (smoothstep(.80, .86, rv.y) * .16 + exp(-abs(rv.y - .66) * 34.) * .20) * lerp(tint, 1., .4);
float2 uv = n.z > .85 ? p.xy : (abs(n.x) > abs(n.y) ? p.zy : p.xz);
float d = t.box(uv, float2(.425, .425), .13);
float aa = min(.024, max(.001, fwidth(d)));
if (n.z > .85) {
  // A frame of light around a panel of one even colour, so that nothing competes with the arrow.
  float inner = d + .082;
  float3 frame = lerp(rich, tint, .55 + .45 * up) + .22 * up;
  frame += (hot - frame) * exp(-abs(d + .040) * 85.);
  float3 panel = calm * (.92 + .16 * up);
  panel += tint * .16 * exp(inner * 22.);
  panel *= .90 + .20 * skin.r;
  panel += tint * skin.b * (.05 + .14 * Pulse) * smoothstep(-.02, -.10, inner);
  float3 front = lerp(panel, frame, smoothstep(-aa, aa, inner));
  rim = smoothstep(-aa, aa, inner);
  col = lerp(col, front, 1. - smoothstep(-aa, aa, d));
  col += hot * .55 * exp(-abs(d) * 80.);
} else if (abs(n.x) > .96 || abs(n.y) > .96) {
  float front = .5 - p.z;
  rim = smoothstep(-.12, -.03, d);
  col = lerp(calm * (.7 + .4 * up), col, rim);
  col *= .84 + .32 * skin.r;
  col += tint * skin.b * (.10 + .18 * Pulse) * smoothstep(-.04, -.10, d);
  col += tint * .85 * exp(-abs(d + .03) * 60.);
  col += tint * .18 * exp(-front * 7.);
}
// The edges are lit from within, and brighter on every beat.
col += rich * (.16 + .26 * Pulse) * (.5 + .5 * up) * lerp(.15, 1., rim) + tint * (.10 + .20 * Pulse) * smoothstep(.02, .10, edge);
return t.finish(col);
'''

# A solid arrow pointing right, with light running along it, or a dot in a ring.
MARK = HEAD + '''
float2 q = float2(UV.x - .5, .5 - UV.y);
float d, echo = 1., run = 0.;
if (Dot > .5) {
  float r = length(q);
  d = r - .135;
  echo = abs(r - .235) - .012;
} else {
  // A wide head and a shaft, which still read as an arrow when the block stands on its corner.
  float2 a = float2(q.x, abs(q.y));
  float head = max(dot(a - float2(.345, 0.), float2(.640, .768)), -.005 - a.x);
  float shaft = max(abs(a.x + .165) - .175, a.y - .088);
  d = min(head, shaft) - .016;
  run = pow(.50001 + .5 * cos(q.x * 7. - Clock * 11.), 5.);
}
float aa = max(.004, fwidth(d));
float core = 1. - smoothstep(-aa, aa, d), faint = 1. - smoothstep(-aa, aa, echo);
float3 col = max(core * (Dot > .5 ? 1. : .84 + .40 * run), .45 * faint) * float3(1., 1., 1.);
col += Tint.rgb * (1. - core) * (.60 * exp(-max(d, 0.) * 26.) + .22 * exp(-max(echo, 0.) * 40.));
col *= 1. - smoothstep(.40, .5, max(abs(q.x), abs(q.y)));
return t.finish(col);
'''

# Everything the effects draw. The texture coordinates fade the edges.
LIGHT = '''
float2 u = abs(UV * 2. - 1.);
float a = (1. - u.x) * (1. - u.y);
return pow(Color.rgb, 2.2) * a * a;
'''

GLOW = '''
float r = length(UV - .5) * 2.;
float a = r < .24 ? lerp(1., .62, r / .24) : r < .53 ? lerp(.62, .17, (r - .24) / .29)
  : r < .8 ? lerp(.17, .036, (r - .53) / .27) : lerp(.036, 0., saturate((r - .8) / .2));
return Tint.rgb * pow(a * .75, 2.2);
'''

# A white-hot core inside colored plasma, which streams from the hilt to the tip.
BEAM = HEAD + '''
float len = 85.;
float2 u = float2((UV.x - .5) * 26., UV.y * (len + 26.) - 13.);
float along = clamp(u.y, 0., len);
float flow = t.noise(Noise, NoiseSampler, float2(u.x * .35 + 40., u.y * .22 - Clock * 34.)) * .6 + t.noise(Noise, NoiseSampler, float2(u.x * .9, u.y * .6 - Clock * 71.)) * .4;
float slim = lerp(1., .62, smoothstep(len * .82, len, along));
float d = length(float2(u.x, u.y - along)) / slim;
d += (flow - .5) * (.5 + .5 * Heat) * smoothstep(.6, 2.5, d);
float3 light = Tint.rgb * (.62 * exp(-d * .32) + 1.05 * exp(-d * .85)) * (.72 + .56 * flow);
// Pulses run up the blade.
light += Tint.rgb * exp(-d * .55) * pow(.50001 + .5 * cos(u.y * .16 - Clock * 13.), 8.) * (.35 + .6 * Heat);
light += lerp(1., Tint.rgb, .12) * (1. - smoothstep(.75, 1.45, d));
light += lerp(1., Tint.rgb, .4) * .8 * exp(-length(float2(u.x, u.y - 1.)) * .42);
light *= 1. - smoothstep(10., 13., length(float2(u.x, u.y - along)));
return pow(max(light, 0.), 2.2);
'''


def world(name, code, inputs, move=None):
    """A sky, a way or its scenery, whose colors a combo can turn."""
    code, found = re.subn(r'return t\.finish\((\w+)\);', r'return t.finish(t.grade(\1, Vivid, Tone));', code)
    assert found, name
    material(name, code, [*inputs, 'Vivid', 'Tone'], move=move)


def material(name, code, inputs, additive=False, cover=False, move=None):
    made = fresh(name, unreal.Material, unreal.MaterialFactoryNew())
    made.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    made.set_editor_property('two_sided', True)
    if additive:
        made.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    if cover:
        # Adds light, and hides what is behind it by the vertex alpha.
        made.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ALPHA_COMPOSITE)
    node = lambda kind, y: edit.create_material_expression(made, kind, -700, y)
    custom = edit.create_material_expression(made, unreal.MaterialExpressionCustom, -300, 0)
    custom.set_editor_property('code', code.strip())
    custom.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    slots = []
    for key in inputs:
        slot = unreal.CustomInput()
        slot.set_editor_property('input_name', key)
        slots.append(slot)
    custom.set_editor_property('inputs', slots)
    for i, key in enumerate(inputs):
        y = i * 180
        if key == 'P':
            source = node(unreal.MaterialExpressionLocalPosition, y)
        elif key in ('N', 'W'):
            source = node(unreal.MaterialExpressionVertexNormalWS, y)
            if key == 'N':
                world = source
                source = node(unreal.MaterialExpressionTransform, y + 80)
                source.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
                source.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
                assert edit.connect_material_expressions(world, '', source, '')
        elif key == 'V':
            source = node(unreal.MaterialExpressionCameraVectorWS, y)
        elif key == 'UV':
            source = node(unreal.MaterialExpressionTextureCoordinate, y)
        elif key == 'Color':
            source = node(unreal.MaterialExpressionVertexColor, y)
        elif key == 'Lamp':
            source = node(unreal.MaterialExpressionVertexColor, y)
        elif key == 'Noise':
            source = node(unreal.MaterialExpressionTextureObject, y)
            source.set_editor_property('texture', noise)
            source.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
        elif key in pictures:
            source = node(unreal.MaterialExpressionTextureObject, y)
            source.set_editor_property('texture', pictures[key])
            source.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        elif key == 'A':
            source = node(unreal.MaterialExpressionWorldPosition, y)
        elif key in ('Tint', 'Rich', 'Tone'):
            source = node(unreal.MaterialExpressionVectorParameter, y)
            source.set_editor_property('parameter_name', key)
            source.set_editor_property('default_value', unreal.LinearColor(1, 1, 1, 1))
        else:
            source = node(unreal.MaterialExpressionScalarParameter, y)
            source.set_editor_property('parameter_name', key)
        assert edit.connect_material_expressions(source, 'A' if key == 'Lamp' else '', custom, key), (name, key)
    assert edit.connect_material_property(custom, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if cover:
        alpha = node(unreal.MaterialExpressionVertexColor, 600)
        assert edit.connect_material_property(alpha, 'A', unreal.MaterialProperty.MP_OPACITY)
    if move:
        # Sways what lives there. The mesh says how far.
        shift = edit.create_material_expression(made, unreal.MaterialExpressionCustom, -300, 900)
        shift.set_editor_property('code', move.strip())
        shift.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        slots = []
        for key in ('P', 'A', 'UV', 'Lamp', 'Clock', 'Drop'):
            slot = unreal.CustomInput()
            slot.set_editor_property('input_name', key)
            slots.append(slot)
        shift.set_editor_property('inputs', slots)
        for i, (key, kind) in enumerate((('P', unreal.MaterialExpressionLocalPosition), ('A', unreal.MaterialExpressionWorldPosition), ('UV', unreal.MaterialExpressionTextureCoordinate),
                                         ('Lamp', unreal.MaterialExpressionVertexColor), ('Clock', unreal.MaterialExpressionScalarParameter), ('Drop', unreal.MaterialExpressionScalarParameter))):
            source = node(kind, 900 + i * 120)
            if key in ('Clock', 'Drop'):
                source.set_editor_property('parameter_name', key)
            assert edit.connect_material_expressions(source, 'A' if key == 'Lamp' else '', shift, key), (name, key)
        assert edit.connect_material_property(shift, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    edit.recompile_material(made)
    assets.save_loaded_asset(made)
    unreal.log(f'Crossfade: made {name}')


def make_input():
    context = fresh('IMC_Crossfade', unreal.InputMappingContext, unreal.InputMappingContext_Factory())
    context.unmap_all()
    for name, keys in {
        'IA_TriggerLeft': ['OculusTouch_Left_Trigger_Click'],
        'IA_TriggerRight': ['OculusTouch_Right_Trigger_Click'],
        'IA_Menu': ['OculusTouch_Left_Menu_Click'],
        'IA_Pause': ['OculusTouch_Left_X_Click', 'OculusTouch_Right_A_Click'],
        'IA_Back': ['OculusTouch_Left_Y_Click', 'OculusTouch_Right_B_Click'],
        'IA_Scroll': ['OculusTouch_Left_Thumbstick_2D', 'OculusTouch_Right_Thumbstick_2D'],
    }.items():
        action = fresh(name, unreal.InputAction, unreal.InputAction_Factory())
        # OpenXR needs a different description for each action.
        action.set_editor_property('action_description', name[3:])
        if name == 'IA_Scroll':
            action.set_editor_property('value_type', unreal.InputActionValueType.AXIS2D)
        assets.save_loaded_asset(action)
        for key_name in keys:
            key = unreal.Key()
            key.import_text(key_name)
            mapping = context.map_key(action, key)
            assert mapping.get_editor_property('action') == action, key_name
    # map_key does not always mark a preloaded context dirty.
    assert assets.save_loaded_asset(context, only_if_is_dirty=False)
    unreal.log('Crossfade: made controller mappings')


make_input()
noise = make_noise()
pictures = {name: make_picture(name) for name in ('Surface', 'Facade', 'Rooms', 'Shops', 'Signs', 'Street', 'Ice', 'Reef', 'Temple')}
world('M_Sky', SKY, ['P', 'Noise', 'Pulse', 'Charge', 'Drop', 'Lift', 'Heat', 'Sweep', 'Blaze'])
world('M_Track', TRACK0, ['P', 'Noise', 'Surface', 'Travel', 'Clock', 'Pulse', 'Charge', 'Drop', 'Lift', 'Heat', 'Sweep', 'Blaze'])
world('M_Scene', SCENE, ['P', 'A', 'V', 'W', 'UV', 'Noise', 'Surface', 'Color', 'Lamp', 'Clock', 'Pulse', 'Charge', 'Drop', 'Lift', 'Heat', 'Sweep', 'Blaze'], move=MOVE0)
STATE = ['Clock', 'Pulse', 'Charge', 'Drop', 'Lift', 'Heat', 'Sweep', 'Blaze']
for number, sky, track, scene, ground, solid, move in ((1, SKY1, TRACK1, SCENE1, ['Street', 'Shops'], ['Surface', 'Facade', 'Rooms', 'Shops', 'Signs', 'Street', 'Noise'], MOVE1),
                                                 (2, SKY2, TRACK2, SCENE2, ['Ice'], ['Ice', 'Noise'], MOVE2),
                                                       (3, SKY3, TRACK3, SCENE3, ['Reef'], ['Reef', 'Noise'], MOVE3),
                                                       (4, SKY4, TRACK4, SCENE4, ['Temple'], ['Temple', 'Noise'], MOVE4)):
    world(f'M_Sky{number}', sky, ['P', 'Noise', *STATE[0 if number > 2 else 1:]])
    world(f'M_Track{number}', track, ['P', 'Noise', 'Surface', *ground, 'Travel', *STATE])
    world(f'M_Scene{number}', scene, ['P', 'A', 'V', 'W', 'UV', *solid, 'Color', 'Lamp', *STATE], move=move)
material('M_Cube', CUBE, ['P', 'N', 'W', 'V', 'Surface', 'Tint', 'Rich', 'Pulse'])
material('M_Mark', MARK, ['UV', 'Tint', 'Dot', 'Clock'], additive=True)
material('M_Light', LIGHT, ['UV', 'Color'], cover=True)
material('M_Glow', GLOW, ['UV', 'Tint'], additive=True)
material('M_Beam', BEAM, ['UV', 'Tint', 'Noise', 'Clock', 'Heat'], additive=True)
material('M_Flat', 'return Tint.rgb;', ['Tint'], additive=True)
material('M_Vertex', 'return pow(Color.rgb, 2.2);', ['Color'])
unreal.log('Crossfade: content ready')
