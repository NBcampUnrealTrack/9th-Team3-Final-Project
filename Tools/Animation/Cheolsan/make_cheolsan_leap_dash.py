"""Rage leap (GA_Minotaur_LeapSlam) on the full Cheolsan Attack04: crouch 0-3 s -> dash 3-4 s -> leap -> land.

Before: crouch 2-3 s, then a cut straight to the takeoff (in-place jump, the 3-4 s run was skipped).
Now the dash closes DashShare of the distance to the target, the leap the rest, so the roll lesson still reads the dive.
Safe to run again: the montage is only rebuilt while it has no Dash section.
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanLeap| ' + str(s))

A04 = unreal.load_asset('/Game/Knight/Creatures/Cheolsan/Animations/AN_Cheolsan_004_Attack04')
END = A04.get_play_length()
montage = unreal.load_asset(R + 'Montages/AM_Minotaur_LeapSlam')


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return ''


if 'SectionName="Dash"' not in prop_text(montage, 'CompositeSections'):
    clips = [(0.0, 3.0, 'Crouch'), (3.0, 4.0, 'Dash'), (4.0, 4.35, 'Rise'), (4.35, 4.6, 'Air'), (4.9, END, 'Land')]
    ok = ML.rebuild_montage_clips(montage, [A04] * len(clips), [c[0] for c in clips], [c[1] for c in clips],
                                  [c[2] for c in clips], 'Air')
    # Old layout: crouch 0-1, rise from 1.0, total 2.492. The start sound stays near the start, the rest moves by +3 s.
    moved = ML.retime_montage_notifies(montage, [0.0, 1.0, 2.492], [0.0, 4.0, 5.492])
    log('montage rebuilt=%s notifies moved=%s length=%.3f' % (ok, moved, montage.get_play_length()))
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
else:
    log('montage already has Dash, length=%.3f' % montage.get_play_length())

bp = unreal.load_asset(R + 'Abilities/GA_Minotaur_LeapSlam')
cdo = unreal.get_default_object(bp.generated_class())
log('selection before=%s' % prop_text(cdo, 'Selection'))
VALUES = {
    'CrouchSeconds': '3.000000',
    'DashSection': 'Dash',
    'DashTime': '1.000000',
    'DashShare': '0.600000',
    'MaxDashDistance': '1300.000000',
    'ApexForward': '300.000000',
    'MaxDiveDistance': '900.000000',
}
# Picked from up to 18 m so the dash has room (the tutorial approach walks into 85% of this range first).
selection = prop_text(cdo, 'Selection')
if 'MaxRange=300.000000' in selection:
    log('selection -> %s' % ML.import_object_property(cdo, 'Selection', selection.replace('MaxRange=300.000000', 'MaxRange=1800.000000')))
for key, value in VALUES.items():
    log('%s=%s -> %s' % (key, value, ML.import_object_property(cdo, key, value)))
EAL.save_loaded_asset(bp, only_if_is_dirty=False)
for key in list(VALUES) + ['Selection']:
    log('check %s=%s' % (key, prop_text(cdo, key)))
log('END')
