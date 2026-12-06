import unreal
L = lambda s: unreal.log_warning('TP| ' + str(s))
OUT = "__OUT__"         # 캡처를 저장할 폴더
CAMS = ["CAM_A_Side", "CAM_A_Player", "CAM_A_Top", "CAM_B_Side", "CAM_B_Player"]
st = {'phase': 'boot', 't': 0, 'i': 0}

def tick(dt):
    pc = None
    try:
        world = unreal.UnrealEditorSubsystem().get_game_world()
        pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
        if not pc or not pc.get_controlled_pawn():
            return
        now = unreal.GameplayStatics.get_time_seconds(world)
        acts = {a.get_actor_label(): a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)} if False else None
        if st['phase'] == 'boot':
            pawn = pc.get_controlled_pawn()
            pawn.set_actor_hidden_in_game(True)
            pawn.set_actor_enable_collision(False)
            st['actors'] = {}
            for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
                n = a.get_name()
                st['actors'][n] = a
            for cls in (unreal.SkeletalMeshActor, unreal.CineCameraActor, unreal.NiagaraActor):
                for a in unreal.GameplayStatics.get_all_actors_of_class(world, cls):
                    L('actor %s %s %s' % (cls.__name__, a.get_name(), a.get_actor_location()))
                    if cls is unreal.SkeletalMeshActor:
                        c = a.skeletal_mesh_component
                        c.set_editor_property('visibility_based_anim_tick_option', unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            st['cams'] = sorted(unreal.GameplayStatics.get_all_actors_of_class(world, unreal.CineCameraActor), key=lambda a: a.get_name())
            st['phase'] = 'warm'; st['t'] = now
        elif st['phase'] == 'warm' and now - st['t'] > 4:
            for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SkeletalMeshActor):
                c = a.skeletal_mesh_component
                if c.does_socket_exist('mouth'):
                    L('mouth %s %s rot %s' % (a.get_name(), c.get_socket_location('mouth'), c.get_socket_rotation('mouth')))
            st['phase'] = 'shot'; st['t'] = now
        elif st['phase'] == 'shot':
            cams = st['cams']
            if st['i'] >= len(cams) * 2:
                L('END'); unreal.unregister_slate_post_tick_callback(st['h'])
                unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False)
                return
            k = st['i']
            cam = cams[k // 2]
            if k % 2 == 0:
                pc.set_view_target_with_blend(cam, 0.0)
                st['t'] = now; st['i'] += 1
            elif now - st['t'] > 1.5:
                unreal.SystemLibrary.execute_console_command(world, 'HighResShot 1280x720 filename=%s/%s.png' % (OUT, cam.get_name()), pc)
                L('shot %s' % cam.get_name())
                st['t'] = now; st['i'] += 1
    except Exception as e:
        import traceback
        L('ERR %s %s' % (e, traceback.format_exc().replace('\n', ' / ')))
        unreal.unregister_slate_post_tick_callback(st['h'])
        try: unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False)
        except Exception: pass
st['h'] = unreal.register_slate_post_tick_callback(tick)
