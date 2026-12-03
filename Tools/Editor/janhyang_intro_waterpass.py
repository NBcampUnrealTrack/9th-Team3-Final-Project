"""Author the low wing pass on the encounter profile without editing combat animation."""
import unreal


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
        close_duration=1.5, walk_duration=2.2, roar_duration=2.8, return_duration=.85,
        walk_cycles=1., stride_distance=1900., roar_start_time=0., roar_play_rate=1.5,
        sound_delay=.4, roar_shake=0., field_of_view=69.,
        close_offset=unreal.Vector(1220, 3360, 190), wide_offset=unreal.Vector(1040, 3040, 255),
        roar_offset=unreal.Vector(2275, 650, 365), fill_intensity=0.,
    )
    for field, value in values.items():
        profile.set_editor_property(field, value)
