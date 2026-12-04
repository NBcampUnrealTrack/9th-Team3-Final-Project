"""Slow the windups of the Cheolsan basic attacks so the player can read them (guard / roll timing).

Each attack plays its windup slower with Knight Play Rate windows and swings at full speed for the last ~0.12 s.
Attack3 (head slam) also holds 0.2 s at the cocked-back peak before it strikes.
Ability timings that are in real seconds (lunge, head aim, area windup) are converted from montage positions here.
Safe to run again: Play Rate windows are rebuilt and every value is written from the tables below.
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
ML = unreal.knightMontageEditLibrary
AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary
RATE = unreal.load_class(None, '/Script/knight.knightAnimNotifyState_PlayRate')
TRACK = 'PlayRate'
log = lambda s: unreal.log_warning('CheolsanPace| ' + str(s))

# (montage start, montage end, play rate). First hit: Attack1 0.80, Attack2/5 0.48, Attack3 1.02, Attack4 area 0.42.
WINDOWS = {
    'Attack1': [(0.0, 0.68, 0.70)],
    'Attack2': [(0.0, 0.36, 0.50)],
    'Attack3': [(0.0, 0.80, 0.85), (0.80, 0.83, 0.15)],
    'Attack4': [(0.0, 0.25, 0.45)],
    'Attack5': [(0.0, 0.36, 0.50)],
}
# Montage positions of the real-second values (they were equal before the windows existed).
# Lunge reach is the centre distance the lunge stops at; the swing has to reach a standing target from there.
ABILITIES = {
    'Attack1': dict(LungeStartTime=0.55, LungeEndTime=0.80, HeadAimEndTime=1.0, reach=100.0),
    'Attack2': dict(LungeStartTime=0.25, LungeEndTime=0.48, HeadAimEndTime=1.0, reach=110.0),
    'Attack3': dict(LungeStartTime=0.83, LungeEndTime=1.02, HeadAimStartTime=0.6, HeadAimEndTime=1.25),
    'Attack4': dict(LungeStartTime=0.20, LungeEndTime=0.42, WindupTime=0.42),
    'Attack5': dict(LungeStartTime=2.20, LungeEndTime=2.45, HeadAimEndTime=1.0, reach=110.0),
}


def play_seconds(windows, position):
    cuts = sorted({0.0, position} | {min(max(t, 0.0), position) for w in windows for t in w[:2]})
    seconds = 0.0
    for a, b in zip(cuts, cuts[1:]):
        middle = (a + b) * 0.5
        rate = 1.0
        for start, end, r in windows:
            if start <= middle < end:
                rate *= r
        seconds += (b - a) / rate
    return seconds


for name, windows in WINDOWS.items():
    montage = unreal.load_asset(R + 'Montages/AM_Minotaur_' + name)
    removed = ML.remove_notifies_of_class(montage, RATE)
    if TRACK not in [str(t) for t in AL.get_animation_notify_track_names(montage)]:
        AL.add_animation_notify_track(montage, TRACK)
    for start, end, rate in windows:
        state = AL.add_animation_notify_state_event(montage, TRACK, start, end - start, RATE)
        ML.set_notify_state_range(montage, state, start, end - start)
        ML.import_object_property(state, 'PlayRate', '%f' % rate)
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
    rows = [d for d in ML.describe_notifies(montage) if 'PlayRate' in d]
    log('%s removed %d, windows %s' % (name, removed, rows))

    bp = unreal.load_asset(R + 'Abilities/GA_Minotaur_' + name)
    cdo = unreal.get_default_object(bp.generated_class())
    for key, position in ABILITIES[name].items():
        if key == 'reach':
            ok = ML.import_object_property(cdo, 'LungeReach', '%f' % position)
            log('%s LungeReach=%.0f %s' % (name, position, ok))
            continue
        seconds = play_seconds(windows, position)
        ok = ML.import_object_property(cdo, key, '%f' % seconds)
        log('%s %s %.3f -> %.3f s %s' % (name, key, position, seconds, ok))
    EAL.save_loaded_asset(bp, only_if_is_dirty=False)
    hit = {'Attack1': 0.80, 'Attack2': 0.48, 'Attack3': 1.02, 'Attack4': 0.42, 'Attack5': 0.48}[name]
    log('%s first hit at %.3f s (was %.2f)' % (name, play_seconds(windows, hit), hit))
log('END')
