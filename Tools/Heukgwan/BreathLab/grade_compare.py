import unreal, math
L = lambda s: unreal.log_warning('TP| ' + str(s))
OUT = "__OUT__"         # 캡처를 저장할 폴더
TAG = "__TAG__"
SHIP = "/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_BreathSprayer"
LAB = "/Game/Developers/young/Heukgwan/BreathLab/NS_Lab_BreathFlow"
ASSET = SHIP
ROCK = False            # rock in front of the player (flow mode) or no rock (player engulfed)
NEAR = None             # (start, length) cm, or None = off
PARAMS = {}             # user parameter name -> float | (x,y,z) | (r,g,b,a)
WARM = 6.0
GAP = 550.0
FLOWDIR = False         # set FlowDir to the jet direction even without a rock
MAXFPS = 0
# __EXTRA__
st = {'phase': 'boot', 't': 0, 'shots': [2.7, 3.2, 3.7, 4.2], 'base': [], 'fx': []}
V = unreal.Vector

def cmd(world, pc, c):
    unreal.SystemLibrary.execute_console_command(world, c, pc)

def norm(v):
    n = math.sqrt(v.x * v.x + v.y * v.y + v.z * v.z)
    return V(v.x / n, v.y / n, v.z / n)

def look(cam, at_from, at_to):
    cam.set_actor_location(at_from, False, True)
    cam.set_actor_rotation(unreal.MathLibrary.find_look_at_rotation(at_from, at_to), True)

def apply(c):
    c.set_variable_bool("AudioON", False)
    for k, v in PARAMS.items():
        if isinstance(v, tuple) and len(v) == 4:
            c.set_variable_linear_color(k, unreal.LinearColor(v[0], v[1], v[2], v[3]))
        elif isinstance(v, tuple):
            c.set_variable_vec3(k, V(v[0], v[1], v[2]))
        else:
            c.set_variable_float(k, float(v))

def tick(dt):
    pc = None
    try:
        world = unreal.UnrealEditorSubsystem().get_game_world()
        pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
        if not pc or not pc.get_controlled_pawn():
            return
        now = unreal.GameplayStatics.get_time_seconds(world)
        ph = st['phase']; pawn = pc.get_controlled_pawn()
        if ph == 'boot':
            cmd(world, pc, 'knight.Player.SetStat MaxHealth 99999')
            cmd(world, pc, 'knight.Player.SetStat Health 99999')
            cmd(world, pc, 't.MaxFPS %d' % MAXFPS); cmd(world, pc, 'r.VSync 0')
            st['asset'] = unreal.load_asset(ASSET)
            w = unreal.NiagaraFunctionLibrary.spawn_system_at_location(world, st['asset'], V(0, 0, 30000), unreal.MathLibrary.make_rot_from_x(V(0, 0, 1)))
            apply(w)
            st['warm'] = w
            st['phase'] = 'setup'; st['t'] = now
        elif ph == 'setup' and now - st['t'] > WARM:
            try: st['warm'].deactivate()
            except Exception: pass
            rocks = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) if 'Heukgwan_Crystal' in a.get_class().get_name()]
            for i, r in enumerate(rocks):
                r.set_actor_location(V(-60000 - i * 2000, -60000, r.get_actor_location().z), False, True)
            p = pawn.get_actor_location()
            f = pawn.get_actor_forward_vector()
            d = norm(V(f.x, f.y, 0)); right = V(-d.y, d.x, 0)
            rock = rocks[0]
            c0 = V(p.x, p.y, 0)
            radius = 0.0
            if ROCK:
                rock.set_actor_location(V(p.x, p.y, rock.get_actor_location().z) + d * GAP, False, True)
                o, e = rock.get_actor_bounds(True)
                c0 = V(rock.get_actor_location().x, rock.get_actor_location().y, 0)
                radius = (e.x + e.y) * 0.5
            origin = V(p.x, p.y, 0) + d * 3000 + V(0, 0, 1500)
            aim = V(p.x, p.y, 0)
            direction = norm(aim - origin)
            cam = rocks[1]
            cam.set_actor_hidden_in_game(True); cam.set_actor_enable_collision(False)
            L('fwd %s dir %s' % (d, direction))
            st.update(d=d, right=right, c0=c0, radius=radius, p=p, origin=origin, dir=direction, cam=cam)
            # view 1 = the real player camera (None); the others are free cameras
            st['views'] = [(c0 + right * 1500 + d * 250 + V(0, 0, 420), c0 + V(0, 0, 330)),
                           None,
                           (c0 + d * 1300 + right * 1100 + V(0, 0, 500), c0 + V(0, 0, 300)),
                           (V(p.x, p.y, 0) - d * 700 + right * 250 + V(0, 0, 380), V(p.x, p.y, 0) + d * 800 + V(0, 0, 350))]
            pc.set_control_rotation(unreal.MathLibrary.find_look_at_rotation(p, p + d * 1000 + V(0, 0, 120)))
            look(cam, st['views'][0][0], st['views'][0][1])
            pc.set_view_target_with_blend(cam, 0.0)
            st['phase'] = 'baseline'; st['t'] = now
        elif ph == 'baseline':
            if now - st['t'] > 1.0:
                st['base'].append(dt)
            if now - st['t'] > 2.5:
                c = unreal.NiagaraFunctionLibrary.spawn_system_at_location(world, st['asset'], st['origin'], unreal.MathLibrary.make_rot_from_x(st['dir']))
                apply(c)
                if ROCK:
                    c.set_variable_float("FlowOn", 1.0)
                    c.set_variable_float("FlowRadius", st['radius'] + 150.0)
                    c.set_variable_float("FlowHeight", 5000.0)
                    c.set_variable_vec3("FlowBase", st['c0'])
                    c.set_variable_vec3("FlowDir", st['dir'])
                    c.set_variable_float("FlowSpread", 0.8)
                    c.set_variable_float("FlowThin", 0.5)
                    c.set_variable_float("FlowSkim", 1.0)
                if FLOWDIR:
                    c.set_variable_vec3("FlowDir", st['dir'])
                if NEAR:
                    c.set_variable_float("NearStart", NEAR[0])
                    c.set_variable_float("NearLength", NEAR[1])
                st['fxc'] = c
                st['phase'] = 'run'; st['t'] = now
        elif ph == 'run':
            el = now - st['t']
            camloc = pc.player_camera_manager.get_camera_location()
            if NEAR:
                st['fxc'].set_variable_vec3("ViewPos", camloc)
            if 1.5 < el < 2.5:
                st['fx'].append(dt)
            i = 4 - len(st['shots'])
            if st['shots'] and st.get('view') != i and el > 2.55 and now - st.get('hold', -9) > 0.2:
                st['view'] = i
                if st['views'][i] is None:
                    pc.set_view_target_with_blend(pawn, 0.0)
                else:
                    look(st['cam'], st['views'][i][0], st['views'][i][1])
                    pc.set_view_target_with_blend(st['cam'], 0.0)
            if st['shots'] and el >= st['shots'][0] and st.get('view') == i:
                st['shots'].pop(0)
                name = '%s_%d' % (TAG, i)
                cmd(world, pc, 'HighResShot 1280x720 filename=%s/%s.png' % (OUT, name))
                pl = pawn.get_actor_location()
                L('shot %s t %.2f cam-to-pawn %.0f' % (name, el, math.sqrt((camloc.x - pl.x) ** 2 + (camloc.y - pl.y) ** 2 + (camloc.z - pl.z) ** 2)))
                st['hold'] = now
            if not st['shots']:
                st['end'] = st.get('end', now)
                if now - st['end'] > 0.5:
                    st['phase'] = 'done'
        elif ph == 'done':
            b = sorted(st['base']); x = sorted(st['fx'])
            L('frame ms baseline median %.3f (n %d)  effect median %.3f (n %d)' % (b[len(b) // 2] * 1000, len(b), x[len(x) // 2] * 1000, len(x)))
            L('END'); unreal.unregister_slate_post_tick_callback(st['h'])
            unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False); return
    except Exception as e:
        import traceback
        L('ERR %s %s' % (e, traceback.format_exc().replace('\n', ' / ')))
        unreal.unregister_slate_post_tick_callback(st['h'])
        try: unreal.SystemLibrary.quit_game(pc, pc, unreal.QuitPreference.QUIT, False)
        except Exception: pass
st['h'] = unreal.register_slate_post_tick_callback(tick)
