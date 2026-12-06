"""Breath lab: switch the sprayer's built-in block feature on NS_C_Breath (run inside the editor).
NORMAL_YAW turns the block normal away from "straight back at the mouth" to see what the effect does with it."""
import unreal

BLOCK = True
DISTANCE = 1700.0
NORMAL_YAW = 55.0

EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
actors = {a.get_actor_label(): a for a in EAS.get_all_level_actors()}
breath = actors["NS_C_Breath"]
comp = breath.niagara_component
forward = breath.get_actor_forward_vector()
back = unreal.Vector(-forward.x, -forward.y, -forward.z)
normal = unreal.MathLibrary.rotate_angle_axis(back, NORMAL_YAW, unreal.Vector(0, 0, 1))
comp.set_variable_bool("isBlock", BLOCK)
comp.set_variable_float("BlockDistance", DISTANCE)
comp.set_variable_float("InstantBlockDistance", DISTANCE)
comp.set_variable_vec3("BlockNormal", normal)
comp.reinitialize_system()
unreal.log_warning("LB: block=%s distance=%s normal=%s origin=%s forward=%s rock=%s scale=%s" % (
    BLOCK, DISTANCE, normal, breath.get_actor_location(), forward, actors["Rock_C"].get_actor_location(),
    breath.niagara_component.get_world_scale()))
