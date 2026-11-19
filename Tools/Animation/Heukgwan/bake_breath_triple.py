"""Configure BreathTriple ability timing without writing animation assets."""
import unreal as u

root = "/Game/Knight/Creatures/Heukgwan"
ability = u.load_asset(root + "/Abilities/GA_Heukgwan_BreathTriple")
montage = u.load_asset(root + "/Montages/AM_Heukgwan_BreathTriple")
assert ability and montage
settings = u.get_default_object(ability.generated_class())
settings.set_editor_property("montage", montage)
settings.set_editor_property("recovery_montage", None)
# Each original Skill7 loop opens its jaw and thrusts forward at loop time 1.0.
loop_start = 4.375
loop_length = 44 / 24
settings.set_editor_property("shot_times", [loop_start + i * loop_length + 1.0 for i in range(3)])
settings.set_editor_property("recovery_time", 4.5)
settings.set_editor_property("world_time_recovery", True)
u.BlueprintEditorLibrary.compile_blueprint(ability)
assert u.EditorAssetLibrary.save_loaded_asset(ability, False)
u.log("BREATH_ORIGINAL_SAVED")
