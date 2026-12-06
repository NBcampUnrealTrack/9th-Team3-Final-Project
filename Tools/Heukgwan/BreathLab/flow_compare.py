import unreal, math
L = lambda s: unreal.log_warning('TP| ' + str(s))
OUT = "__OUT__"         # 캡처를 저장할 폴더
TAG = "__TAG__"
MODE = "__MODE__"      # none | block | flow | fluid
SCEN = "__SCEN__"      # ground | air
FLOW_MARGIN = __MARGIN__
FLOW_RATE = __RATE__
SHIP = "/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_BreathSprayer"
LAB = "/Game/Developers/young/Heukgwan/BreathLab/NS_Lab_BreathFlow"
FLUID = "/Game/Developers/young/Heukgwan/BreathLab/NS_Lab_BreathFluid"
GAP = 550.0
WARM = __WARM__
FLUID_Z = 0.0; FLUID_SIZE = (1400.0, 1200.0, 900.0); FLUID_RES = 192; FLUID_BOUNDS = True; FLUID_SPRAY = False
JET_SPEED = 2000.0; JET_SCALE = 2.0; JET_RADIUS = 40.0; JET_UP = 550.0; JET_Z = 250.0; JET_TEMP = 1.0; JET_DENS = 1.0; VIEW_SCALE = 1.0; ROCK_PROFILE = ''; SEQ_VIEW = -1; SEQ_N = 25; FLOW_TALL = False; FLOW_SPREAD = 0.6; FLOW_THIN = 1.0; FLOW_SKIM = 0.0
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

def spawn(world, asset, at, direction):
    c = unreal.NiagaraFunctionLibrary.spawn_system_at_location(world, asset, at, unreal.MathLibrary.make_rot_from_x(direction))
    c.set_variable_bool("AudioON", False)
    return c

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
            cmd(world, pc, 't.MaxFPS 0'); cmd(world, pc, 'r.VSync 0')
            st['ship'] = unreal.load_asset(SHIP)
            st['lab'] = unreal.load_asset(LAB)
            st['fluid'] = unreal.load_asset(FLUID) if MODE == 'fluid' else None
            asset = {'flow': st['lab'], 'fluid': st['fluid']}.get(MODE, st['ship'])
            st['asset'] = asset
            # warm up shaders far away so the measured run does not include compiling
            w = spawn(world, asset, V(0, 0, 30000), V(0, 0, 1))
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
            rock.set_actor_location(V(p.x, p.y, rock.get_actor_location().z) + d * GAP, False, True)
            o, e = rock.get_actor_bounds(True)
            c0 = V(rock.get_actor_location().x, rock.get_actor_location().y, 0)
            radius = (e.x + e.y) * 0.5; top = o.z + e.z
            if SCEN == 'air':
                origin = V(p.x, p.y, 0) + d * 3000 + V(0, 0, 1500)
                aim = V(p.x, p.y, 0)
            else:
                origin = c0 + d * 1500 + V(0, 0, 280)
                aim = c0 + V(0, 0, 250)
            direction = norm(aim - origin)
            cam = rocks[1]
            cam.set_actor_hidden_in_game(True); cam.set_actor_enable_collision(False)
            st.update(rock=rock, d=d, right=right, c0=c0, radius=radius, top=top, p=p, origin=origin, dir=direction, cam=cam)
            K = VIEW_SCALE
            st['views'] = [(c0 + right * 1500 * K + d * 250 * K + V(0, 0, 420), c0 + V(0, 0, 330)),
                           (V(p.x, p.y, 0) - d * 300 * K + right * 90 * K + V(0, 0, 300), c0 + V(0, 0, 300)),
                           (c0 + d * 1300 * K + right * 1100 * K + V(0, 0, 500), c0 + V(0, 0, 300)),
                           (c0 + d * 150 + V(0, 0, 2300 * K), c0 + d * 100)]
            look(cam, st['views'][0][0], st['views'][0][1])
            pc.set_view_target_with_blend(cam, 0.0)
            L('rock %s extent %.0f %.0f radius %.0f top %.0f origin %s dir %s player %s' % (c0, e.x, e.y, radius, top, origin, direction, p))
            for comp in rock.get_components_by_class(unreal.PrimitiveComponent):
                try:
                    L('rockcomp %s %s mob %s col %s profile %s objtype %s' % (comp.get_class().get_name(), comp.get_name(), comp.mobility, comp.get_collision_enabled(), comp.get_collision_profile_name(), comp.get_collision_object_type()))
                except Exception as ex:
                    L('rockcomp %s err %s' % (comp.get_name(), ex))
            if MODE == 'fluid' and ROCK_PROFILE:
                for comp in rock.get_components_by_class(unreal.PrimitiveComponent):
                    comp.set_collision_profile_name(ROCK_PROFILE)
                rock.tags = [unreal.Name('collider')]
            try:
                L('rock root %s mob %s tags %s' % (rock.root_component.get_class().get_name(), rock.root_component.mobility, [str(t) for t in rock.tags]))
            except Exception as ex:
                L('di err %s' % ex)
            st['phase'] = 'baseline'; st['t'] = now
        elif ph == 'baseline':
            if now - st['t'] > 1.0:
                st['base'].append(dt)
            if now - st['t'] > 2.5:
                c = spawn(world, st['asset'], st['origin'], st['dir'])
                o = st['origin']; dr = st['dir']; c0 = st['c0']; R = st['radius']
                flat = norm(V(dr.x, dr.y, 0)); flat_len = math.sqrt(dr.x * dr.x + dr.y * dr.y)
                tc = V(c0.x - o.x, c0.y - o.y, 0)
                along = tc.x * flat.x + tc.y * flat.y
                hit = (along - R) / flat_len
                if MODE == 'block':
                    c.set_variable_bool("isBlock", True)
                    c.set_variable_float("BlockDistance", hit)
                    c.set_variable_float("InstantBlockDistance", hit)
                    c.set_variable_vec3("BlockNormal", V(-flat.x, -flat.y, 0))
                elif MODE == 'flow':
                    R2 = R + FLOW_MARGIN
                    c.set_variable_float("FlowOn", 1.0)
                    c.set_variable_float("FlowRadius", R2)
                    c.set_variable_float("FlowHeight", 5000.0 if FLOW_TALL else max(st['top'] + FLOW_MARGIN - R2, 0.0))
                    c.set_variable_float("FlowRate", FLOW_RATE)
                    c.set_variable_vec3("FlowBase", c0)
                    c.set_variable_vec3("FlowDir", dr)
                    c.set_variable_float("FlowSpread", FLOW_SPREAD)
                    c.set_variable_float("FlowThin", FLOW_THIN)
                    c.set_variable_float("FlowSkim", FLOW_SKIM)
                elif MODE == 'fluid':
                    c.set_world_location(c0 + V(0, 0, FLUID_Z), False, False)
                    c.set_world_rotation(unreal.MathLibrary.make_rot_from_x(flat), False, False)
                    c.set_variable_vec3("WorldSpaceSize", V(FLUID_SIZE[0], FLUID_SIZE[1], FLUID_SIZE[2]))
                    c.set_variable_int("ResolutionMaxAxis", FLUID_RES)
                    c.set_variable_bool("DrawBounds", FLUID_BOUNDS)
                    c.set_variable_vec3("JetDir", dr)
                    c.set_variable_float("JetSpeed", JET_SPEED)
                    c.set_variable_float("JetScale", JET_SCALE)
                    c.set_variable_float("JetRadius", JET_RADIUS)
                    c.set_variable_float("JetTemp", JET_TEMP)
                    c.set_variable_float("JetDensity", JET_DENS)
                    c.set_variable_vec3("JetOffset", flat * (-JET_UP) + V(0, 0, JET_Z))
                    c.reinitialize_system()
                    if FLUID_SPRAY:
                        s2 = spawn(world, st['ship'], o, dr)
                        s2.set_variable_bool("isBlock", True)
                        s2.set_variable_float("BlockDistance", hit)
                        s2.set_variable_float("InstantBlockDistance", hit)
                        s2.set_variable_vec3("BlockNormal", V(-flat.x, -flat.y, 0))
                        s2.set_variable_bool("NoBlockVFX", True)
                st['fxc'] = c
                L('spawn mode %s hit distance %.0f' % (MODE, hit))
                st['phase'] = 'run'; st['t'] = now
        elif ph == 'run':
            el = now - st['t']
            if 1.5 < el < 2.5:
                st['fx'].append(dt)
            i = 4 - len(st['shots'])
            if st['shots'] and st.get('view') != i and el > 2.55 and now - st.get('hold', -9) > 0.2:
                st['view'] = i
                look(st['cam'], st['views'][i][0], st['views'][i][1])
            if st['shots'] and el >= st['shots'][0] and st.get('view') == i:
                st['shots'].pop(0)
                name = '%s_%d' % (TAG, i)
                cmd(world, pc, 'HighResShot 1280x720 filename=%s/%s.png' % (OUT, name))
                L('shot %s t %.2f' % (name, el))
                st['hold'] = now
            if not st['shots']:
                st['end'] = st.get('end', now)
                if now - st['end'] > 0.5:
                    if SEQ_VIEW >= 0:
                        look(st['cam'], st['views'][SEQ_VIEW][0], st['views'][SEQ_VIEW][1])
                        unreal.GameplayStatics.set_global_time_dilation(world, 0.2)
                        st['phase'] = 'seq'; st['t'] = now; st['n'] = 0
                    else:
                        st['phase'] = 'done'
        elif ph == 'seq':
            if st['n'] < SEQ_N and now - st['t'] >= 0.3 + st['n'] * 0.04:
                cmd(world, pc, 'HighResShot 640x360 filename=%s/seq_%s_%02d.png' % (OUT, TAG, st['n']))
                st['n'] += 1
            elif st['n'] >= SEQ_N and now - st['t'] >= 0.5 + SEQ_N * 0.04:
                unreal.GameplayStatics.set_global_time_dilation(world, 1.0)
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
