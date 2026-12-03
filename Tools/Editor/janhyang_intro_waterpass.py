"""Author the low wing pass on the encounter profile without editing combat animation."""
import unreal


def author_janhyang_wake_material():
    """A small world-anchored wake outside the player-centred water simulation."""
    folder = '/Game/Knight/Cinematics/Intros/FX'
    name = 'M_Intro_Janhyang_Wake'
    lib = unreal.MaterialEditingLibrary
    material = unreal.load_asset(folder + '/' + name) if unreal.EditorAssetLibrary.does_asset_exist(folder + '/' + name) else None
    if material:
        return material
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)

    def node(cls, x, y, **properties):
        item = lib.create_material_expression(material, cls, x, y)
        for key, value in properties.items():
            item.set_editor_property(key, value)
        return item

    texcoord = node(unreal.MaterialExpressionTextureCoordinate, -750, 0)
    age = node(unreal.MaterialExpressionScalarParameter, -750, 180, parameter_name='SecondsFromContact', default_value=.75)
    normal = node(unreal.MaterialExpressionTextureSample, -560, 300,
                  texture=unreal.load_asset('/Game/Knight/Environment/Water/Splash/Textures/T_WaveTile_N'),
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    inputs = []
    for name in ('UV', 'Age', 'Wave'):
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        inputs.append(pin)
    crests = node(unreal.MaterialExpressionCustom, -260, 40, description='Advect disturbance; leave the expanding crests on the lake',
                  output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4, inputs=inputs, code='''
// Centimetres on a world-locked patch. The wing passes left to right.
float x = UV.x * 1820.0 - 350.0;
float y = (UV.y - 0.5) * 1020.0;
float signedAge = Age - max(x, 0.0) / 1450.0;
float a = max(signedAge, 0.0);
float chop = sin(x*.035-y*.021+2.1*sin(x*.009+y*.016));
float distort = Wave.x*14.0 + Wave.y*9.0 + 9.0*sin(x*.019+y*.011) + 5.0*chop;
float crossWake = abs(y + 17.0*sin(x*.006) + distort);
float spread = 20.0 + 129.0 * a;
float phase = (crossWake - spread) / 75.0;
float envelope = exp(-abs(phase) * .83);
float shoulders = envelope * pow(saturate(.5 + .5*cos(phase*6.283)), 3.8);
float ellipse = length(float2(x*.70,y) + float2(distort,8.0*chop));
float circle = (ellipse - a*195.0)/91.0;
float rings = exp(-abs(circle)*1.18)*pow(saturate(.5 + .5*cos(circle*6.283)),3.0);
float leading = smoothstep(-160.,0.,x) * (1.-smoothstep(940.,1450.,x));
float power = max(leading * shoulders, .80*rings*(1.-smoothstep(100.,380.,abs(x))));
float broken = smoothstep(.13,.87,.5+.43*chop+.42*Wave.y+.19*sin(x*.063+y*.052));
float fade = smoothstep(0.,.10,signedAge)*(1.-smoothstep(1.0,2.65,a));
float edges = smoothstep(0.,.09,UV.y)*(1.-smoothstep(.91,1.,UV.y));
float spec = power * (.23+.77*broken);
float alpha = spec * fade * edges * .72;
return float4(lerp(float3(.105,.19,.22),float3(.32,.49,.54),broken),alpha);''')
    assert lib.connect_material_expressions(texcoord, '', crests, 'UV')
    assert lib.connect_material_expressions(age, '', crests, 'Age')
    assert lib.connect_material_expressions(normal, 'RGB', crests, 'Wave')
    rgb = node(unreal.MaterialExpressionComponentMask, 0, 0, r=True, g=True, b=True)
    alpha = node(unreal.MaterialExpressionComponentMask, 0, 180, r=False, g=False, b=False, a=True)
    assert lib.connect_material_expressions(crests, '', rgb, '')
    assert lib.connect_material_expressions(crests, '', alpha, '')
    exposure = node(unreal.MaterialExpressionEyeAdaptationInverse, 150, 0)
    assert lib.connect_material_expressions(rgb, '', exposure, '')
    assert lib.connect_material_property(exposure, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    assert lib.connect_material_property(alpha, '', unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(material)
    assert unreal.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def author_janhyang_water_pass(profile):
    creature = '/Game/Knight/Creatures/Janhyang/'
    sources = {
        'walk': creature + 'Animations/Locomotion/AN_Janhyang_V2_026_run',
        'water_pass_sound': creature + 'Sounds/S_Janhyang_Glide_Dive_Whoosh',
        'water_pass_splash': '/Game/Knight/Environment/Water/Splash/Systems/PSN_WaterLight_Surface',
    }
    values = {}
    for field, path in sources.items():
        asset = unreal.load_asset(path)
        if not asset:
            raise RuntimeError('Missing water-pass asset ' + path)
        values[field] = asset
    values.update(
        water_wake_material=author_janhyang_wake_material(),
        close_duration=1.5, walk_duration=2.2, roar_duration=2.8, return_duration=.85,
        walk_cycles=1., stride_distance=1900., roar_start_time=0., roar_play_rate=1.5,
        sound_delay=.4, roar_shake=0., field_of_view=69.,
        close_offset=unreal.Vector(1220, 3360, 190), wide_offset=unreal.Vector(1040, 3040, 255),
        roar_offset=unreal.Vector(2275, 650, 365), fill_intensity=0.,
    )
    for field, value in values.items():
        profile.set_editor_property(field, value)
