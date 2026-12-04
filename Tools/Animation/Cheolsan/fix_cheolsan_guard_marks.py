"""Put the tutorial GuardSwing mark 0.3 s before the first hit of each guard practice attack.

The tutorial shows the guard guide only when the swing is at least 0.2 s away (MinGuardLead).
The Minotaur montages slowed down before the hit with PlayRate notifies; the Cheolsan rebuild removed them,
which left only 0.12 s between the mark and the hit, so the guide never appeared. Safe to run again.
"""
import unreal

ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
LEAD = 0.30
log = lambda s: unreal.log_warning('CheolsanGuard| ' + str(s))

for name in ('Attack1', 'Attack2', 'Attack5'):
    montage = unreal.load_asset('/Game/Knight/Creatures/Minotaur/Montages/AM_Minotaur_' + name)
    rows = [d.split() for d in ML.describe_notifies(montage)]
    first_hit = min(float(r[1]) for r in rows if r[0] == 'knightAnimNotifyState_MeleeTrace')
    for r in rows:
        if r[0] != 'knightAnimNotify_TutorialPausePoint':
            continue
        mark = unreal.find_object(None, montage.get_path_name() + ':' + r[-1])
        if 'Point=GuardSwing' not in ML.dump_object_properties(mark):
            continue
        target = round(first_hit - LEAD, 3)
        ok = ML.set_notify_time(montage, mark, target)
        log('%s GuardSwing %.3f -> %.3f (first hit %.3f) %s' % (name, float(r[1]), target, first_hit, ok))
    EAL.save_loaded_asset(montage, only_if_is_dirty=False)
log('END')
