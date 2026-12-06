"""Breath lab: station C = ground breath against a cover rock (run inside the editor with the lab map open)."""
import unreal

EAL = unreal.EditorAssetLibrary
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
SPRAYER = EAL.load_asset("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_BreathSprayer")
ROCK = unreal.load_class(None, "/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal_B.BP_Heukgwan_Crystal_B_C")
FOLDER = "BreathLab/C_Rock"
OFFSET = unreal.Vector(0, -15000, 0)
ROCK_DISTANCE = 2000.0
ROCK_SCALE = 2.0


def log(*a):
    unreal.log_warning("LR: " + " ".join(str(x) for x in a))


actors = {a.get_actor_label(): a for a in EAS.get_all_level_actors()}
for label, a in list(actors.items()):
    if str(a.get_folder_path()).startswith(FOLDER):
        EAS.destroy_actor(a)
        actors.pop(label)

# stations A and B go back to the breath that ships today
for label in ("NS_A_Breath", "NS_B_Breath"):
    actors[label].niagara_component.set_asset(SPRAYER)

plugin_on = unreal.PluginBlueprintLibrary.is_plugin_mounted("NiagaraFluids")
log("NiagaraFluids mounted", plugin_on)


def spawn(cls, loc, rot, label):
    a = EAS.spawn_actor_from_class(cls, loc, rot)
    a.set_actor_label(label)
    a.set_folder_path(FOLDER)
    return a


src_dragon = actors["HK_A_Sweep"]
src_breath = actors["NS_A_Breath"]
src_knight = actors["Knight_A_Ref"]

dragon = EAS.duplicate_actor(src_dragon, world, OFFSET)
dragon.set_actor_label("HK_C_Rock")
dragon.set_folder_path(FOLDER)

breath = spawn(unreal.NiagaraActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), "NS_C_Breath")
breath.niagara_component.set_asset(SPRAYER)
breath.attach_to_actor(dragon, "mouth", unreal.AttachmentRule.KEEP_RELATIVE, unreal.AttachmentRule.KEEP_RELATIVE,
                       unreal.AttachmentRule.KEEP_RELATIVE, False)
breath.root_component.set_editor_property("relative_location", unreal.Vector(16, 0, -5))

origin = src_breath.get_actor_location() + OFFSET
forward = src_breath.get_actor_forward_vector()
flat = unreal.Vector(forward.x, forward.y, 0).normal()
right = unreal.Vector(-flat.y, flat.x, 0)
log("origin", origin, "forward", forward)

rock_at = origin + flat * ROCK_DISTANCE
rock = spawn(ROCK, unreal.Vector(rock_at.x, rock_at.y, 0), unreal.Rotator(0, 0, 0), "Rock_C")
rock.set_actor_scale3d(unreal.Vector(ROCK_SCALE, ROCK_SCALE, ROCK_SCALE))
r_origin, r_extent = rock.get_actor_bounds(False)
log("rock bounds", r_origin, r_extent)

knight = EAS.duplicate_actor(src_knight, world, OFFSET)
knight.set_actor_label("Knight_C_Ref")
knight.set_folder_path(FOLDER)
behind = rock_at + flat * 450
knight.set_actor_location(unreal.Vector(behind.x, behind.y, 0), False, False)

# where the breath axis meets the rock
hit = unreal.SystemLibrary.line_trace_single(world, origin, origin + forward * 6000, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
                                             True, [dragon, breath], unreal.DrawDebugTrace.NONE, True)
contact, normal, dist = None, None, 0.0
if hit:
    t = hit.to_tuple()
    contact, normal, dist = t[4], t[6], t[3]
    log("hit", t[9].get_actor_label() if t[9] else None, "dist", dist, "contact", contact, "normal", normal)
else:
    log("no hit on the breath axis")


def cam(label, loc, target):
    c = spawn(unreal.CineCameraActor, loc, unreal.MathLibrary.find_look_at_rotation(loc, target), label)
    cc = c.get_cine_camera_component()
    cc.set_editor_property("current_focal_length", 24.0)
    fs = cc.get_editor_property("focus_settings")
    fs.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
    cc.set_editor_property("focus_settings", fs)
    return c


mid = origin + flat * 1800
cam("CAM_C_Side", unreal.Vector(mid.x, mid.y, 700) - right * 4800, unreal.Vector(mid.x, mid.y, 400))
cam("CAM_C_Player", unreal.Vector(behind.x, behind.y, 330) + flat * 700 + right * 250, unreal.Vector(origin.x, origin.y, 500))
cam("CAM_C_Top", unreal.Vector(mid.x, mid.y, 6500) + flat * 1, unreal.Vector(mid.x, mid.y, 0))

unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
log("END")
