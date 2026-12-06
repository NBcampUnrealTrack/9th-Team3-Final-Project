"""Breath lab: look at the sprayer's low-spec switch (run inside the editor). OPTIMIZED toggles station A."""
import unreal

OPTIMIZED = False

EAL = unreal.EditorAssetLibrary
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def log(*a):
    unreal.log_warning("LQ: " + " ".join(str(x) for x in a))


ns = EAL.load_asset("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_BreathSprayer")
for prop in ("effect_type", "fixed_bounds", "b_fixed_bounds", "max_pool_size", "warmup_time"):
    try:
        log(prop, ns.get_editor_property(prop))
    except Exception as e:
        log(prop, "n/a", str(e)[:80])

actors = {a.get_actor_label(): a for a in EAS.get_all_level_actors()}
comp = actors["NS_A_Breath"].niagara_component
comp.set_variable_bool("Optimized", OPTIMIZED)
comp.reinitialize_system()
log("station A Optimized", OPTIMIZED)
log("END")
