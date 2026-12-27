"""Create Jigga's materials, noise texture and controller mappings.

Run once, and again after editing a shader:
UnrealEditor-Cmd.exe Jigga.uproject -run=pythonscript -AllowCommandletRendering -script=Scripts/make_content.py
"""
import os
import random
import struct
import tempfile
import zlib

import unreal

FOLDER = '/Game/Jigga'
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


def make_noise():
    source = random.Random(2389)
    rows = b''.join(b'\0' + bytes(source.randrange(256) for _ in range(256)) for _ in range(256))
    chunk = lambda tag, data: struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    path = os.path.join(tempfile.gettempdir(), 'T_JiggaNoise.png')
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
// Darkens through a build-up, then opens up as the drop lands.
col *= 1. - .45 * Charge + .6 * Drop;
col += (t.noise(Noise, NoiseSampler, Parameters.SvPosition.xy) - .5) * .026;
return t.finish(col);
'''

TRACK = HEAD + '''
float3 p = float3(P.y, P.z, -P.x) * .01;
float z = -p.z;
float x = abs(p.x);
float fog = smoothstep(3., 54., z);
float ln = frac((z + Clock * 2.) / 2.5);
float seam = min(ln, 1. - ln);
float horizon = exp(-x * .94) * smoothstep(1., 15., z);
float3 col = float3(.031, .022, .086);
col += float3(.22, .059, .25) * fog;
col += float3(.62, .11, .26) * horizon * (.85 + .12 * cos(12. * z + 2. * Clock));
col += float3(.35, .1, .52) * exp(-abs(x - 1.55) * 2.7) * (.62 + .2 * Pulse);
col += float3(.32, .127, .52) * t.neon(seam, .0018 + fog * .009);
col += float3(.5, .16, .56) * (t.neon(x - .52, .003) + t.neon(x - 1.16, .004));
col *= 1. - .72 * smoothstep(1.57, 1.6, x);
col += float3(.72, .31, 1.) * t.neon(x - 1.5, .018) * (1. + .5 * Pulse);
col += float3(1., .76, 1.) * t.neon(x - 1.5, .004);
col += float3(.47, .28, .8) * t.neon(x - 1.82, .008);
col += float3(.62, .19, .9) * t.neon(x - 2.4, .02);
float glow = exp(-abs(x - (2.57 + .074 * z)) * 1.3);
col += float3(.34, .13, .69) * glow * (.32 + .68 * pow(max(0., cos((z - 2.9) * 2.327)), 4.));
col += float3(.60, .20, .69) * exp(-abs(z - 11.) * .23) * exp(-x * .55);
col += float3(.58, .48, .85) * step(.76, ln) * t.neon(x - 1.27, .012);
col += float3(1., .46, .78) * t.neon(z - .85, .012) * step(x, 1.56);
col *= 1. - .3 * Charge;
col += float3(.25, .8, 1.) * Charge * (t.neon(x - 1.5, .03) + .5 * t.neon(x - .52, .012));
col += float3(1., .42, .95) * Drop * exp(-abs(z - 2. - (1. - Drop) * 45.) * .4) * step(x, 40.);
col *= .45 + .55 * smoothstep(-2., 3., z);
return t.finish(col);
'''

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
float3 dark = lerp(float3(.008, .045, .25), float3(.42, .012, .04), tint.r);
float3 col = lerp(dark, tint, .16 + .42 * up + .25 * face);
col += float3(.24, .2, .23) * max(0., normal.y);
col += tint * (fresnel + .44 * smoothstep(0., .07, edge));
col += float3(.95, .91, .86) * (.84 * pow(max(0., dot(normal, normalize(float3(-.25, .71, .68)))), 24.)
  + .56 * pow(max(0., dot(normal, normalize(float3(.93, .34, .17)))), 36.) + .74 * pow(fresnel, 3.));
col += smoothstep(.82, .88, rv.y) * .14 + exp(-abs(rv.y - .68) * 32.) * .23;
float2 uv = n.z > .85 ? p.xy : (abs(n.x) > abs(n.y) ? p.zy : p.xz);
float d = t.box(uv, float2(.431, .431), .125);
float aa = min(.024, max(.001, fwidth(d)));
if (n.z > .85) {
  float3 fill = lerp(dark, tint, .6 + .34 * up - .16 * p.x);
  fill += float3(.19, .14, .11) * smoothstep(.22, .24, p.y + p.x * .35) * up;
  fill += float3(.10, .045, .04) * up;
  fill += tint * (.55 * exp(-abs(d) * 13.) + .25 * exp(-length(uv) * 6.));
  fill *= 1. - .4 * exp(-dot(uv, uv) * 9.); // Sets off the arrow
  col = lerp(col, fill, 1. - smoothstep(-aa, aa, d));
  col *= 1. - .42 * exp(-abs(d - .017) * 90.);
  col += (.48 + .5 * up) * float3(.96, .92, .88) * exp(-abs(d) * 100.);
  col += tint * exp(-abs(d + .022) * 120.);
} else if (abs(n.x) > .96 || abs(n.y) > .96) {
  float front = .5 - p.z;
  col *= .54 + .46 * smoothstep(.025, .043, abs(front - .188));
  col += (tint + .16) * exp(-abs(front - .191) * 95.);
  col += (tint + .44) * exp(-abs(front - .84) * 43.);
}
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

BEAM = '''
float len = 85.;
float2 u = float2((UV.x - .5) * 26., UV.y * (len + 26.) - 13.);
float d = length(float2(u.x, u.y - clamp(u.y, 0., len)));
float3 light = Tint.rgb * (.9 * exp(-d * .28) + .82 * exp(-d * .95));
light += 1. - smoothstep(.55, 1.15, d);
light *= 1. - smoothstep(10., 13., d);
return pow(light, 2.2);
'''


def material(name, code, inputs, additive=False):
    made = fresh(name, unreal.Material, unreal.MaterialFactoryNew())
    made.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    made.set_editor_property('two_sided', True)
    if additive:
        made.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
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
        elif key == 'Noise':
            source = node(unreal.MaterialExpressionTextureObject, y)
            source.set_editor_property('texture', noise)
            source.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
        elif key == 'Tint':
            source = node(unreal.MaterialExpressionVectorParameter, y)
            source.set_editor_property('parameter_name', key)
            source.set_editor_property('default_value', unreal.LinearColor(1, 1, 1, 1))
        else:
            source = node(unreal.MaterialExpressionScalarParameter, y)
            source.set_editor_property('parameter_name', key)
        assert edit.connect_material_expressions(source, '', custom, key), (name, key)
    assert edit.connect_material_property(custom, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(made)
    assets.save_loaded_asset(made)
    unreal.log(f'Jigga: made {name}')


def make_input():
    context = fresh('IMC_Jigga', unreal.InputMappingContext, unreal.InputMappingContext_Factory())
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
    unreal.log('Jigga: made controller mappings')


make_input()
noise = make_noise()
material('M_Sky', SKY, ['P', 'Noise', 'Charge', 'Drop'])
material('M_Track', TRACK, ['P', 'Clock', 'Pulse', 'Charge', 'Drop'])
material('M_Cube', CUBE, ['P', 'N', 'W', 'V', 'Tint'])
material('M_Light', LIGHT, ['UV', 'Color'], additive=True)
material('M_Glow', GLOW, ['UV', 'Tint'], additive=True)
material('M_Beam', BEAM, ['UV', 'Tint'], additive=True)
material('M_Flat', 'return Tint.rgb;', ['Tint'], additive=True)
material('M_Vertex', 'return pow(Color.rgb, 2.2);', ['Color'])
unreal.log('Jigga: content ready')
