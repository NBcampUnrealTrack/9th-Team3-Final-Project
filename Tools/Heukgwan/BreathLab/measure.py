import unreal
L = lambda s: unreal.log_warning('TP| ' + str(s))
st = {'phase': 'boot', 't': 0}
PLAN = [("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_AirBreath", [6.4, 7.95, 8.6, 9.4]),
        ("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BreathSweep", [9.9, 10.8, 12.0])]

def cmd(world, pc, c):
    unreal.SystemLibrary.execute_console_command(world, c, pc)

def tick(dt):
    pc = None
    try:
        world = unreal.UnrealEditorSubsystem().get_game_world()
        pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
        if not pc or not pc.get_controlled_pawn():
            return
        now = unreal.GameplayStatics.get_time_seconds(world)
        ph = st['phase']
        if ph == 'boot':
            cmd(world, pc, 'knight.Player.Invulnerable 1')
            cmd(world, pc, 'knight.Monster.Spawn /Game/Knight/Creatures/Heukgwan/BP_Heukgwan 4000')
            st['phase'] = 'find'; st['t'] = now
        elif ph == 'find' and now - st['t'] > 3:
            cmd(world, pc, 'knight.Monster.FreezeAI 1')
            hk = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Character) if 'Heukgwan' in a.get_class().get_name()]
            st['hk'] = hk[0]
            m = hk[0].mesh
            m.set_editor_property('visibility_based_anim_tick_option', unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            L('hk actor %s meshloc %s' % (hk[0].get_actor_location(), m.get_world_location()))
            st['pi'] = 0; st['phase'] = 'play'; st['t'] = now
        elif ph == 'play' and now - st['t'] > 2:
            if st['pi'] >= len(PLAN):
                L('END'); unreal.unregister_slate_post_tick_callback(st['h'])
                unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False); return
            path, times = PLAN[st['pi']]
            mont = unreal.load_asset(path)
            hk = st['hk']
            st['start'] = hk.get_actor_location()
            hk.mesh.get_anim_instance().montage_play(mont, 1.0)
            st['mont'] = mont; st['times'] = list(times); st['phase'] = 'sample'
            L('play %s start %s' % (path.split('/')[-1], st['start']))
        elif ph == 'sample':
            hk = st['hk']; ai = hk.mesh.get_anim_instance()
            pos = ai.montage_get_position(st['mont'])
            if st['times'] and pos >= st['times'][0]:
                t = st['times'].pop(0)
                m = hk.mesh
                L('  t=%.2f pos=%.2f actor=%s mesh=%s mouth=%s mouthrot=%s' % (t, pos, hk.get_actor_location(), m.get_world_location(), m.get_socket_location('mouth'), m.get_socket_rotation('mouth')))
            if not st['times'] or not ai.montage_is_playing(st['mont']):
                ai.montage_stop(0.1, st['mont'])
                hk.set_actor_location(st['start'], False, True)
                st['pi'] += 1; st['phase'] = 'play'; st['t'] = now
    except Exception as e:
        import traceback
        L('ERR %s %s' % (e, traceback.format_exc().replace('\n', ' / ')))
        unreal.unregister_slate_post_tick_callback(st['h'])
        try: unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False)
        except Exception: pass
st['h'] = unreal.register_slate_post_tick_callback(tick)
