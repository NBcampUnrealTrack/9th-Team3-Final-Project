import unreal
L = unreal.EditorAssetLibrary
SRC = "/Game/Developers/young/Heukgwan/L_Dev_Heukgwan"
DST = "/Game/Developers/young/Heukgwan/L_Dev_Heukgwan_BreathLab"
def log(*a): unreal.log_warning("LB| " + " ".join(str(x) for x in a))

if not L.does_asset_exist(DST):
    log("dup", L.duplicate_asset(SRC, DST))
unreal.EditorLoadingAndSavingUtils.load_map(DST)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
EAS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

F = 0.0
log("floor", F)

removed = []
OURS = ("HK_", "Knight_A", "Knight_B", "CAM_", "NS_A", "NS_B", "Backdrop_", "BP_Heukgwan_Crystal")
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    lab = a.get_actor_label()
    if lab.startswith(OURS) or str(a.get_folder_path()).startswith("BreathLab"):
        removed.append(lab); EAS.destroy_actor(a)
log("removed", len(removed), sorted(set(removed)))

HK_MESH = L.load_asset("/Game/Knight/Creatures/Heukgwan/Mesh/SK_Heukgwan")
SPRAYER = L.load_asset("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_BreathSprayer")
kn_cdo = unreal.get_default_object(unreal.load_class(None, "/Game/Knight/Blueprints/Character/BP_Knight.BP_Knight_C"))
kn_mesh_comp = kn_cdo.get_editor_property("mesh")
KN_MESH = kn_mesh_comp.get_editor_property("skeletal_mesh_asset")
KN_SCALE = kn_mesh_comp.get_editor_property("relative_scale3d")
log("knight mesh", KN_MESH, KN_SCALE)

def look_rot(src, dst):
    return unreal.MathLibrary.find_look_at_rotation(src, dst)

def spawn(cls, loc, rot=unreal.Rotator(0, 0, 0), label="", folder=""):
    a = EAS.spawn_actor_from_class(cls, loc, rot)
    a.set_actor_label(label)
    a.set_folder_path(folder)
    return a

def dragon(label, folder, loc, anim_path, pos):
    a = spawn(unreal.SkeletalMeshActor, loc, unreal.Rotator(0, 0, 0), label, folder)
    c = a.skeletal_mesh_component
    c.set_skeletal_mesh_asset(HK_MESH)
    c.set_relative_scale3d(unreal.Vector(12, 12, 12))
    c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
    d = unreal.SingleAnimationPlayData()
    d.set_editor_property("anim_to_play", L.load_asset(anim_path))
    d.set_editor_property("saved_looping", True)
    d.set_editor_property("saved_playing", False)
    d.set_editor_property("saved_position", pos)
    d.set_editor_property("saved_play_rate", 1.0)
    c.set_editor_property("animation_data", d)
    try:
        c.set_editor_property("update_animation_in_editor", True)
    except Exception as e:
        log("no update_animation_in_editor", e)
    return a

def breath(label, folder, parent, offset):
    n = spawn(unreal.NiagaraActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), label, folder)
    n.niagara_component.set_asset(SPRAYER)
    n.attach_to_actor(parent, "mouth", unreal.AttachmentRule.KEEP_RELATIVE, unreal.AttachmentRule.KEEP_RELATIVE,
                      unreal.AttachmentRule.KEEP_RELATIVE, False)
    n.root_component.set_editor_property("relative_location", offset)
    n.root_component.set_editor_property("relative_rotation", unreal.Rotator(0, 0, 0))
    n.root_component.set_editor_property("relative_scale3d", unreal.Vector(1, 1, 1))
    return n

def knight(label, folder, loc, yaw):
    k = spawn(unreal.SkeletalMeshActor, loc, unreal.Rotator(0, 0, yaw), label, folder)
    k.skeletal_mesh_component.set_skeletal_mesh_asset(KN_MESH)
    k.skeletal_mesh_component.set_relative_scale3d(KN_SCALE)
    return k

def cam(label, folder, loc, target):
    c = spawn(unreal.CineCameraActor, loc, look_rot(loc, target), label, folder)
    cc = c.get_cine_camera_component()
    fb = cc.get_editor_property("filmback")
    fb.set_editor_property("sensor_width", 36.0); fb.set_editor_property("sensor_height", 20.25)
    cc.set_editor_property("filmback", fb)
    cc.set_editor_property("current_focal_length", 24.0)
    fs = cc.get_editor_property("focus_settings")
    fs.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
    cc.set_editor_property("focus_settings", fs)
    return c

def backdrop(label, folder, loc, yaw, w, h):
    b = spawn(unreal.StaticMeshActor, loc, unreal.Rotator(0, 0, yaw), label, folder)
    smc = b.static_mesh_component
    smc.set_static_mesh(L.load_asset("/Engine/BasicShapes/Cube"))
    smc.set_material(0, L.load_asset("/Engine/BasicShapes/BasicShapeMaterial"))
    b.set_actor_scale3d(unreal.Vector(w / 100.0, 0.2, h / 100.0))
    smc.set_editor_property("cast_shadow", False)
    return b

# ---- Station A: ground breath (Sweep pose)
A = "BreathLab/A_Sweep"
ha = dragon("HK_A_Sweep", A, unreal.Vector(0, 0, F), "/Game/Knight/Creatures/Heukgwan/Animations/RootMotion/AN_Heukgwan_Skill9_RM", 10.8)
breath("NS_A_Breath", A, ha, unreal.Vector(16, 0, -5))
knight("Knight_A_Ref", A, unreal.Vector(4300, 500, F), 190)
cam("CAM_A_Side", A, unreal.Vector(2000, -4800, F + 700), unreal.Vector(2000, 300, F + 350))
cam("CAM_A_Player", A, unreal.Vector(5000, 750, F + 340), unreal.Vector(900, 300, F + 500))
cam("CAM_A_Front45", A, unreal.Vector(6000, -3600, F + 900), unreal.Vector(1600, 300, F + 300))
cam("CAM_A_Top", A, unreal.Vector(2000, 299, F + 7000), unreal.Vector(2000, 300, F))
backdrop("Backdrop_A_Bright", A, unreal.Vector(2000, 3500, F + 1500), 0, 9000, 3000)

# ---- Station B: air breath (Fly pose), 15 m to the side
B = "BreathLab/B_Air"
OY = 15000
hb = dragon("HK_B_Air", B, unreal.Vector(0, OY, F), "/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly", 8.6)
breath("NS_B_Breath", B, hb, unreal.Vector(12, 0, -5))
knight("Knight_B_Ref", B, unreal.Vector(4000, OY + 300, F), 190)
cam("CAM_B_Side", B, unreal.Vector(1800, OY - 5500, F + 1200), unreal.Vector(1800, OY, F + 700))
cam("CAM_B_Player", B, unreal.Vector(4700, OY + 550, F + 340), unreal.Vector(700, OY, F + 900))
backdrop("Backdrop_B_Bright", B, unreal.Vector(1800, OY + 3500, F + 2000), 0, 9000, 4000)

unreal.EditorLoadingAndSavingUtils.save_current_level()
log("END")
