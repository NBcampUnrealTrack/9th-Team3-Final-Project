import unreal
ok = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()
unreal.log_warning("SV: saved=%s" % ok)
