"""Bring back the tutorial monster's charge ram (GA_Minotaur_Ram) on the Cheolsan body.

- Grant it again (AS_Minotaur, and the recipe's extra abilities so a regenerated set keeps it).
- Picked only while enraged, like Attack1, Attack5 and LeapSlam (enrage dash on the 034 run loop).
The montage itself was rebuilt by rebuild_cheolsan_montages.py (paw = 003 windup, dash = 034 run, impact/brake = 008).
"""
import unreal

R = '/Game/Knight/Creatures/Minotaur/'
ML = unreal.knightMontageEditLibrary
EAL = unreal.EditorAssetLibrary
log = lambda s: unreal.log_warning('CheolsanRam| ' + str(s))

ram_bp = unreal.load_asset(R + 'Abilities/GA_Minotaur_Ram')
ram_class = ram_bp.generated_class()
ram_path = "/Script/Engine.BlueprintGeneratedClass'%s'" % ram_class.get_path_name()


def prop_text(obj, name):
    for line in ML.dump_object_properties(obj).splitlines():
        if line.startswith(name + '='):
            return line[len(name) + 1:]
    return None


ability_set = unreal.load_asset(R + 'Data/AS_Minotaur')
granted = prop_text(ability_set, 'GrantedGameplayAbilities')
if 'GA_Minotaur_Ram' not in granted:
    granted = granted[:-1] + ',(Ability="%s"))' % ram_path
    log('AS_Minotaur grant=%s' % ML.import_object_property(ability_set, 'GrantedGameplayAbilities', granted))
    EAL.save_loaded_asset(ability_set, only_if_is_dirty=False)

recipe = unreal.load_asset(R + 'DA_Recipe_Minotaur')
extra = prop_text(recipe, 'ExtraAbilities')
if 'GA_Minotaur_Ram' not in extra:
    extra = extra[:-1] + ',"%s")' % ram_path
    log('recipe extra=%s' % ML.import_object_property(recipe, 'ExtraAbilities', extra))
    EAL.save_loaded_asset(recipe, only_if_is_dirty=False)

cdo = unreal.get_default_object(ram_class)
selection = prop_text(cdo, 'Selection')
if 'State.Monster.Enraged' not in selection:
    selection = selection.replace('(TagName="State.Monster.Tutorial.Allow.Ram")',
                                  '(TagName="State.Monster.Tutorial.Allow.Ram"),(TagName="State.Monster.Enraged")')
    log('ram selection=%s' % ML.import_object_property(cdo, 'Selection', selection))
    EAL.save_loaded_asset(ram_bp, only_if_is_dirty=False)

log('granted: %s' % ('GA_Minotaur_Ram' in prop_text(ability_set, 'GrantedGameplayAbilities')))
log('recipe: %s' % ('GA_Minotaur_Ram' in prop_text(recipe, 'ExtraAbilities')))
log('selection: %s' % prop_text(cdo, 'Selection'))
log('END')
