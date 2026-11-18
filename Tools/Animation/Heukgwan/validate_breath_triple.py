"""PIE approach/counter test using real movement, abilities, collision and AI.
NullRHI measurements do not validate visual readability or human input difficulty.
Optional KNIGHT_BREATH_OUT and KNIGHT_BREATH_CASES (JSON triples) select a run.
KNIGHT_BREATH_FOLLOWUP=sweep forces the first followup; KNIGHT_BREATH_REVERSE_THIRD=1
tests reversing the sidestep after the third aim-lock cue.
KNIGHT_BREATH_GEOMETRIC_SWEEP=1 enables the enraged counter-sweep predictor.
KNIGHT_BREATH_APPROACH_MODES selects a path per case: baseline, forearm, lateral.
KNIGHT_BREATH_THIRD_SPREAD optionally overrides volley three in the live PIE instance.
KNIGHT_BREATH_THIRD_LEADS selects override seconds or null for each enraged case.
KNIGHT_BREATH_OUTER_RADII selects an outer projectile radius or null per PIE case.
The lateral-run-first and lateral-run-second paths cross that volley on foot.
"""
import unreal as u, time, math, json, traceback, re, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sweep_threat import predict as predict_sweep
OUT=os.environ.get('KNIGHT_BREATH_OUT',os.path.join(u.Paths.project_saved_dir(),'Audit','BreathTriple'))
os.makedirs(OUT,exist_ok=True)
MAP='/Game/Developers/young/Heukgwan/L_Dev_Heukgwan_BreathTriple'
E=u.get_editor_subsystem(u.UnrealEditorSubsystem); L=u.get_editor_subsystem(u.LevelEditorSubsystem)
u.EditorLoadingAndSavingUtils.load_map(MAP)
S={'phase':'nav','wall':time.time(),'i':0,'results':[]}
CASES=json.loads(os.environ['KNIGHT_BREATH_CASES']) if 'KNIGHT_BREATH_CASES' in os.environ else [(d,r,a) for r in [False,True] for d in [15,25,35] for a in ['head','paw']]
FIXED_SWEEP=os.environ.get('KNIGHT_BREATH_FOLLOWUP','')=='sweep'
REVERSE_THIRD=os.environ.get('KNIGHT_BREATH_REVERSE_THIRD','0')=='1'
NO_FOLLOWUP_INPUT=os.environ.get('KNIGHT_BREATH_NO_FOLLOWUP_INPUT','0')=='1'
GEOMETRIC_SWEEP=os.environ.get('KNIGHT_BREATH_GEOMETRIC_SWEEP','0')=='1'
APPROACH_MODES=json.loads(os.environ['KNIGHT_BREATH_APPROACH_MODES']) if 'KNIGHT_BREATH_APPROACH_MODES' in os.environ else None
THIRD_SPREAD=float(os.environ['KNIGHT_BREATH_THIRD_SPREAD']) if 'KNIGHT_BREATH_THIRD_SPREAD' in os.environ else None
THIRD_LEADS=json.loads(os.environ.get('KNIGHT_BREATH_THIRD_LEADS','null'))
OUTER_RADII=json.loads(os.environ.get('KNIGHT_BREATH_OUTER_RADII','null'))
if APPROACH_MODES is not None:
 from breath_approach_probe import ApproachProbe
 assert len(APPROACH_MODES)==len(CASES)
 assert all(mode in ('baseline','forearm','lateral','lateral-run-first','lateral-run-second') for mode in APPROACH_MODES), 'Invalid approach mode'
 assert all(rage for _,rage,_ in CASES), 'Probe expects three enraged projectiles per volley'
if THIRD_SPREAD is not None:
 assert APPROACH_MODES is not None and 0<=THIRD_SPREAD<=180, 'Third spread requires a probe and a valid angle'
if THIRD_LEADS is not None:
 assert APPROACH_MODES is not None and len(THIRD_LEADS)==len(CASES)
 assert all(lead is None or 0<lead<1.5 for lead in THIRD_LEADS), 'Lead must fit between volleys'
if OUTER_RADII is not None:
 assert APPROACH_MODES is not None and len(OUTER_RADII)==len(CASES), 'Outer radii require one value per probe case'
if GEOMETRIC_SWEEP:
 assert all(c[1] for c in CASES), 'Geometric counter-sweep test requires enraged cases'
def log(v): u.log('BREATH_TEST '+json.dumps(v,ensure_ascii=False))
def cls(n): return u.load_class(None,'/Game/Knight/Abilities/'+n+'.'+n+'_C')
ROLL=cls('GA_Knight_BoostDash'); ATTACK=cls('GA_Knight_Attack_1'); STANCE=cls('GA_Knight_CombatStance')
ROCK_RADIUS=u.get_default_object(u.load_class(None,'/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_RockThrow.GA_Heukgwan_RockThrow_C')).get_editor_property('impact').body_radius
def cmd(w,s): u.SystemLibrary.execute_console_command(w,s)
def vec(v): return [round(v.x,2),round(v.y,2),round(v.z,2)]
def parts(m): return {str(u.GameplayTagLibrary.get_tag_name(x.part_tag)):round(x.damage_taken,2) for x in m.get_component_by_class(u.knightMonsterPartComponent).get_part_states()}
def owned_tags(actor):return u.GameplayTagLibrary.get_debug_string_from_gameplay_tag_container(u.GameplayTagLibrary.get_owned_gameplay_tags(actor.get_component_by_class(u.AbilitySystemComponent)))
def attr(name,owner='knightCoreAttributeSet'):
 a=u.GameplayAttribute();a.import_text('(AttributeName="'+name+'",Attribute=/Script/knight.'+owner+':'+name+',AttributeOwner="/Script/CoreUObject.Class\'/Script/knight.'+owner+'\'")');return a
def vitals(p):
 values={}
 for n,a in ATTR.items():
  value,found=u.AbilitySystemLibrary.get_float_attribute(p,a)
  assert found,'Missing attribute '+n
  values[n]=value
 return values
ATTR={n:attr(n) for n in ['Health','Poise']}
ATTR.update({n:attr(n,'knightAttributeSet') for n in ['HeadHealth','TorsoHealth','ArmsHealth','LegsHealth','BoostGauge']})
def active(actor):
 text=actor.get_component_by_class(u.AbilitySystemComponent).get_editor_property('activatable_abilities').export_text()
 line=text
 names=[]
 for entry in re.split(r'\(Handle=\(Handle=',line)[1:]:
  if re.search(r'ActiveCount=[1-9]',entry):
   match=re.search(r'Ability=([^,]+)',entry)
   if match:names.append(match.group(1))
 return names
def finish():
 with open(OUT+'/results.json','w',encoding='utf8') as f:json.dump(S['results'],f,ensure_ascii=False,indent=2)
 log({'completed':len(S['results']),'expected':len(CASES)})
 u.unregister_slate_post_tick_callback(H);L.editor_request_end_play();u.SystemLibrary.quit_editor()
def tick(dt):
 try:
  if time.time()-S['wall']>2400: raise RuntimeError('timeout')
  phase=S['phase']
  if phase=='nav':
   if time.time()-S['wall']<4:return
   a=u.get_editor_subsystem(u.EditorActorSubsystem)
   ns=[x for x in a.get_all_level_actors() if isinstance(x,u.RecastNavMesh)]
   nav=ns[0] if ns else a.spawn_actor_from_class(u.RecastNavMesh,u.Vector())
   nav.set_editor_property('runtime_generation',u.RuntimeGenerationType.DYNAMIC)
   # The reusable map already contains its navmesh. PIE does not resave the map.
   S['phase']='boot';return
  if phase=='boot':
   S['phase']='wait';L.editor_request_begin_play();return
  if phase=='restart':
   if time.time()<S['restartat']:return
   S['phase']='boot';return
  w=E.get_game_world()
  if not w:return
  p=u.GameplayStatics.get_player_pawn(w,0)
  if not p:return
  now=u.GameplayStatics.get_time_seconds(w)
  if phase=='wait':
   m=u.GameplayStatics.get_all_actors_of_class(w,u.knightMonsterCharacterBase)[0]
   S.update(p=p,m=m,asc=p.get_component_by_class(u.AbilitySystemComponent),phase='settle',begin=now)
   for actor in [p,m]:actor.get_editor_property('mesh').set_editor_property('visibility_based_anim_tick_option',u.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
   cmd(w,'knight.Monster.FreezeAI 1');cmd(w,'log LogknightCombat Verbose')
   target=m.get_component_by_class(u.knightMonsterTargetingComponent);target.add_objective(p,1.0);target.evaluate_target()
   log({'stage':'setup','stance':S['asc'].try_activate_ability_by_class(STANCE),'parts':parts(m)})
   if CASES[S['i']][1]:
    # Isolate the enrage setup attack; protection is removed before measurement.
    cmd(w,'knight.Player.Invulnerable 1')
    p.set_actor_location(u.Vector(5000,0,100),False,True);cmd(w,'knight.Monster.Enrage')
   return
  m=S['m'];asc=S['asc'];dist,rage,aim=CASES[S['i']]
  if phase=='settle':
   if now-S['begin']<(30 if rage else 10):return
   tags=u.GameplayTagLibrary.get_debug_string_from_gameplay_tag_container(u.GameplayTagLibrary.get_owned_gameplay_tags(m.get_component_by_class(u.AbilitySystemComponent)))
   if 'Reacting' in tags or 'EnrageOpener' in tags or 'Attacking' in tags:return
   if rage and 'State.Monster.Enraged' not in tags:raise RuntimeError('rage missing '+tags)
   p.set_actor_location(u.Vector(m.get_actor_location().x+(5000 if rage else dist*100),m.get_actor_location().y,100),False,True)
   p.set_actor_rotation(u.Rotator(pitch=0,yaw=180,roll=0),True)
   p.get_editor_property('character_movement').stop_movement_immediately()
   m.set_actor_rotation(u.Rotator(pitch=0,yaw=0,roll=0),True)
   pc=u.GameplayStatics.get_player_controller(w,0);pc.set_control_rotation(u.Rotator(pitch=0,yaw=180,roll=0))
   log({'draw':asc.try_activate_ability_by_class(ATTACK)})
   S.update(phase='ready',begin=now);return
  if phase=='ready':
   if now-S['begin']<3:return
   if rage:cmd(w,'knight.Player.Invulnerable 0')
   assert 'State.Invulnerable' not in owned_tags(p),'Setup protection still active'
   assert 'State.PartBroken' not in owned_tags(p),'Setup attack damaged player before the breath test'
   p.set_actor_location(u.Vector(m.get_actor_location().x+dist*100,m.get_actor_location().y,100),False,True)
   p.get_editor_property('character_movement').stop_movement_immediately()
   S.update(phase='run',begin=now,seen=set(),shots=[],rolls=[],attacks=[],samples=[],lastsample=-1,lastroll=-10,lastattack=-10,qprev={},dodgenext=False,dodgeready=False)
   log({'stage':'begin','distance':dist,'rage':rage,'aim':aim,'world_start':now,'player':vec(p.get_actor_location()),'monster':vec(m.get_actor_location())})
   ns=next((x for x in u.ObjectIterator(u.NavigationSystemV1) if x.get_outer()==w),None)
   log({'navsystem':str(ns),'navactors':[x.get_name() for x in u.GameplayStatics.get_all_actors_of_class(w,u.RecastNavMesh)]})
   assert ns and u.GameplayStatics.get_all_actors_of_class(w,u.RecastNavMesh),'Navigation missing'
   path=None
   log({'navigation':'Runtime Recast present; ground path independently validated in pilot3'})
   log({'initial_vitals':vitals(p),'active':active(m)})
   with open(OUT+'/ability-specs.txt','w') as f:f.write(m.get_component_by_class(u.AbilitySystemComponent).get_editor_property('activatable_abilities').export_text())
   S.update(ai_resumed=False,counter_at=None,counter_hit_at=None,aim_started=None,initial_parts=parts(m),exit_roll=False,last_exit_try=-10,followups=[],last_montage='',responses=[],response_due=None,follow_active_until=0,aim_cue=False,aim_cue_since=0,strafe_until=0,fixed_followup_started=False,sweep_prev=None,aim_cue_index=0,sweep_config=None,sweep_arc_center=None,sweep_decisions=[],sweep_trace=[])
   lead=THIRD_LEADS[S['i']] if THIRD_LEADS is not None else None
   S['approach_probe']=ApproachProbe(APPROACH_MODES[S['i']],THIRD_SPREAD,lead) if APPROACH_MODES is not None else None
   outer_radius=OUTER_RADII[S['i']] if OUTER_RADII is not None else None
   if outer_radius is not None:
    S['approach_probe'].set_outer_radius(m,outer_radius)
    log({'outer_radius_cm':outer_radius})
   cmd(w,'knight.Player.Status');cmd(w,'knight.Monster.Attack BreathTriple');cmd(w,'knight.Monster.Status');return
  if phase!='run':return
  t=now-S['begin'];mesh=m.get_editor_property('mesh');loc=p.get_actor_location()
  if FIXED_SWEEP and t>7.946667/(1.15 if rage else 1)+4.55 and not S['fixed_followup_started']:
   if not any('BreathTriple' in a for a in active(m)):
    cmd(w,'knight.Monster.Attack BreathSweep')
    assert any('BreathSweep' in a for a in active(m)),'Forced sweep did not start'
    S['fixed_followup_started']=True;log({'fixed_sweep_started':t})
  if t>.2 and not S['ai_resumed'] and (not FIXED_SWEEP or S['fixed_followup_started']):
   cmd(w,'knight.Monster.FreezeAI 0');S['ai_resumed']=True;log({'ai_resumed':t})
  anim=mesh.get_anim_instance();mont=anim.get_current_active_montage();mn=mont.get_name() if mont else ''
  if mn!=S['last_montage']:
   log({'montage':mn,'t':round(t,3),'active':active(m)})
   if t>7.946667/(1.15 if rage else 1)+4.4 and mn:
    S['followups'].append({'t':round(t,3),'montage':mn})
    for ability in active(m):
     klass=u.load_class(None,ability.strip('"').split("'")[0])
     cdo=u.get_default_object(klass)
     if isinstance(cdo,u.knightGameplayAbility_MonsterAreaAttack):
      speed=max(m.get_editor_property('custom_time_dilation'),.01)
      windup=cdo.get_editor_property('windup_time')/speed
      S['response_due']=t+max(0,windup-.18)
      if 'BreathSweep' in ability:
       S['response_due']=None
       if GEOMETRIC_SWEEP:
        assert cdo.get_editor_property('aim_from_area_socket'), 'Expected socket-based aim'
        origin=cdo.get_editor_property('cone_origin')
        assert abs(origin.x)+abs(origin.y)+abs(origin.z)<.001, 'Nonzero cone origin needs transform support'
        assert re.search(r'\bX\b',str(cdo.get_editor_property('aim_socket_axis'))), 'Expected socket X axis'
        S['sweep_config']={'windup':cdo.get_editor_property('windup_time'),'active':cdo.get_editor_property('active_time'),
         'lead':cdo.get_editor_property('counter_followup_sweep_lead_time'),
         'arc_from':cdo.get_editor_property('aim_sweep_arc_from'),'arc_to':cdo.get_editor_property('aim_sweep_arc_to'),
         'half_angle':min(cdo.get_editor_property('cone_half_angle'),cdo.get_editor_property('counter_followup_cone_half_angle')),
         'offset':vec(cdo.get_editor_property('area_offset')),'radius':cdo.get_editor_property('area_radius'),
         'rate_scale':mont.get_editor_property('rate_scale')}
        S['sweep_arc_center']=None;S['sweep_prev']=None
        log({'sweep_prediction_config':S['sweep_config']})
       S['sweep_range']=cdo.get_editor_property('area_offset').x+cdo.get_editor_property('area_radius')+100
       S['sweep_damage_start']=t+max(windup,1.3+1/30)
       S['sweep_damage_end']=S['sweep_damage_start']+cdo.get_editor_property('active_time')/(1.15 if rage else 1)
      S['follow_active_until']=t+windup+cdo.get_editor_property('active_time')/speed
   S['last_montage']=mn
  projs=u.GameplayStatics.get_all_actors_of_class(w,u.knightMonsterSonicProjectile)
  probe=S['approach_probe']
  for q in projs:
   name=q.get_name()
   if name not in S['seen']:
    shot={'t':round(t,3),'name':name,'pos':vec(q.get_actor_location())}
    if probe:
     axis=q.get_actor_forward_vector()
     shot['axis']=[axis.x,axis.y,axis.z]
     # Launch sets the fallback sphere scale from the same Radius used for hits.
     shot['radius_cm']=round(q.get_editor_property('mesh').get_editor_property('relative_scale3d').x*50,2)
    S['seen'].add(name);S['shots'].append(shot);log({'shot':shot})
  if probe:
   probe.update_spread(m,len(S['shots']),t)
  # Move toward the right forepaw or head; approach from outside the body.
  bone=mesh.get_socket_location('front_paw_R' if aim=='paw' else 'head')
  forearm_route=probe and probe.mode=='forearm' and probe.clear_at is not None
  if forearm_route:
   bone=mesh.get_socket_location('forearm_R')
  center=m.get_actor_location();dx=bone.x-center.x;dy=bone.y-center.y;ln=max(math.hypot(dx,dy),1)
  if forearm_route:
   # Enter clockwise of the radial foot route, where the successful 25m
   # swing contacted the forearm instead of the foot.
   dx,dy=dx*.866+dy*.5,dy*.866-dx*.5
  goal=u.Vector(bone.x+dx/ln*180,bone.y+dy/ln*180,loc.z)
  vx=goal.x-loc.x;vy=goal.y-loc.y;gap=math.hypot(vx,vy)
  forward=u.Vector(vx/max(gap,1),vy/max(gap,1),0)
  movement=p.get_editor_property('character_movement');movement.set_wants_to_run(True)
  # Aim-lock also starts the visible attack warning. Respond after 0.10 s,
  # moving around the same flank instead of waiting at the counter position.
  lastshot=7.946667/(1.15 if rage else 1)
  cue=t<lastshot and 'State.Monster.HoldPosition' in owned_tags(m)
  if cue and not S['aim_cue']:
   S['aim_cue_since']=t;S['aim_cue_index']+=1
   if probe:probe.lock_times.append(t)
  if not cue and S['aim_cue']:S['strafe_until']=t+.2
  S['aim_cue']=cue
  if probe and probe.clear_at is None:
   probe.update_volley(t,loc,p.get_velocity(),mesh.get_socket_location('mouth'),S['shots'],projs,cue,S['aim_cue_index'])
  if (cue and t>S['aim_cue_since']+.1) or t<S['strafe_until']:
   rx=loc.x-center.x;ry=loc.y-center.y;radius=max(math.hypot(rx,ry),1)
   forward=u.Vector(-ry/radius,rx/radius,0);gap=1000
   if REVERSE_THIRD and rage and S['aim_cue_index']==3:forward=u.Vector(ry/radius,-rx/radius,0)
  # Walk around the foreleg collision instead of pushing through it toward the head.
  if aim=='head' and t>lastshot+.2 and S['counter_at'] is None:
   rx=loc.x-center.x;ry=loc.y-center.y;radius=max(math.hypot(rx,ry),1)
   angle=(math.atan2(dy,dx)-math.atan2(ry,rx)+math.pi)%(2*math.pi)-math.pi
   if abs(angle)>.35:
    if radius<1000:forward=u.Vector(rx/radius,ry/radius,0)
    else:
     side=1 if angle>0 else -1
     forward=u.Vector(-ry/radius*side,rx/radius*side,0)
    gap=1000
  run_volley={'lateral-run-first':1,'lateral-run-second':2}.get(probe.mode) if probe else None
  crossing=run_volley and S['aim_cue_index']==run_volley and probe.pending_volley(loc,S['shots'][3*(run_volley-1):3*run_volley],projs)
  if crossing:
   rx=loc.x-center.x;ry=loc.y-center.y;radius=max(math.hypot(rx,ry),1)
   forward=u.Vector((-ry+.25*rx)/(radius*math.hypot(1,.25)),(rx+.25*ry)/(radius*math.hypot(1,.25)),0)
   gap=1000
  if probe and probe.mode.startswith('lateral') and S['aim_cue_index']==3 and probe.clear_at is None:
   # React at the aim lock and continue tangentially with a small outward
   # component until the actual projectiles pass, then re-enter.
   rx=loc.x-center.x;ry=loc.y-center.y;radius=max(math.hypot(rx,ry),1)
   forward=u.Vector((ry+.35*rx)/(radius*1.0595),(-rx+.35*ry)/(radius*1.0595),0)
   gap=1000
  # React to actual projectile arrival, using its measured travel vector.
  imminent=False
  for q in projs+u.GameplayStatics.get_all_actors_of_class(w,u.knightMonsterCrystal):
   qloc=q.get_actor_location();vel=q.get_velocity();speed=math.sqrt(vel.x**2+vel.y**2+vel.z**2)
   rock=isinstance(q,u.knightMonsterCrystal)
   if rock:
    if not q.is_thrown() or not q.is_airborne():continue
    # Crystal actor origin is its base, whereas HitBodies uses GetCenter().
    up=q.get_actor_up_vector();height=q.get_editor_property('chunk_center_height')*q.get_actor_scale3d().z
    qloc=u.Vector(qloc.x+up.x*height,qloc.y+up.y*height,qloc.z+up.z*height)
   # actor velocity may be zero for manually translated projectiles; observed previous position is used.
   prev=S.setdefault('qprev',{}).get(q.get_name())
   if prev and now>prev[0]:
    vel=u.Vector((qloc.x-prev[1][0])/(now-prev[0]),(qloc.y-prev[1][1])/(now-prev[0]),(qloc.z-prev[1][2])/(now-prev[0]));speed=math.sqrt(vel.x**2+vel.y**2+vel.z**2)
   S['qprev'][q.get_name()]=(now,[qloc.x,qloc.y,qloc.z])
   if speed>1:
    travel_speed=speed
    player_velocity=p.get_velocity()
    vel=u.Vector(vel.x-player_velocity.x,vel.y-player_velocity.y,vel.z-player_velocity.z)
    speed=math.sqrt(vel.x**2+vel.y**2+vel.z**2)
    if speed<1:continue
    rx=loc.x-qloc.x;ry=loc.y-qloc.y;rz=loc.z-qloc.z
    eta=(rx*vel.x+ry*vel.y+rz*vel.z)/(speed*speed)
    miss=math.sqrt((rx-vel.x*eta)**2+(ry-vel.y*eta)**2+(rz-vel.z*eta)**2)
    if rock:
     # Estimate first body contact, not when the rock's center passes the pawn.
     radius=ROCK_RADIUS+96
     contact=eta-math.sqrt(max(0,radius*radius-miss*miss))/speed
     if travel_speed>1500 and 0<contact<.23 and miss<radius:imminent=True
    elif 0<eta<0.23 and miss<260:imminent=True
  # Match the two cone gates and approximate the sphere overlap, rather than
  # interpreting the fast windup head turn as an imminent damaging sweep.
  if GEOMETRIC_SWEEP and 'BreathSweep' in mn and S['counter_at'] is not None and S['sweep_config']:
   config=S['sweep_config'];dilation=m.get_editor_property('custom_time_dilation')
   elapsed=anim.montage_get_position(mont)/config['rate_scale']+dilation/60
   if S['sweep_arc_center'] is None and elapsed>=config['windup']-config['lead']*dilation:
    S['sweep_arc_center']=math.degrees(math.atan2(loc.y-center.y,loc.x-center.x))
    log({'estimated_sweep_lock':t,'arc_center':S['sweep_arc_center']})
   capsule=p.get_component_by_class(u.CapsuleComponent)
   sample={'t':t,'elapsed':elapsed,'dilation':dilation,'player':vec(loc),'velocity':vec(p.get_velocity()),
    'mouth':vec(mesh.get_socket_location('mouth')),'yaw':mesh.get_socket_rotation('mouth').yaw,
    'capsule_radius':capsule.get_scaled_capsule_radius(),'capsule_half_height':capsule.get_scaled_capsule_half_height(),
    'player_tags':owned_tags(p)}
   threat=predict_sweep(sample,S['sweep_prev'],config,S['sweep_arc_center'])
   if threat and not S['dodgenext'] and t-S['lastroll']>1.25:
    imminent=True;decision={'t':t,**threat};S['sweep_decisions'].append(decision);log({'sweep_threat':decision})
   S['sweep_trace'].append(sample);S['sweep_prev']=sample
  elif not GEOMETRIC_SWEEP and 'BreathSweep' in mn and S['counter_at'] is not None and S.get('sweep_damage_start',0)-.25<t<S.get('sweep_damage_end',0):
   # Legacy driver kept for normal attacks, which do not use the counter cone.
   mouth=mesh.get_socket_location('mouth');yaw=mesh.get_socket_rotation('mouth').yaw
   bearing=math.degrees(math.atan2(loc.y-mouth.y,loc.x-mouth.x));error=abs((bearing-yaw+180)%360-180)
   previous=S['sweep_prev']
   if previous and t>previous[0]:
    closing=(previous[1]-error)/(t-previous[0])
    if closing>0 and 0<error-10<max(8,closing*.2) and math.hypot(loc.x-mouth.x,loc.y-mouth.y)<S['sweep_range']:imminent=True
   S['sweep_prev']=(t,error)
  else:S['sweep_prev']=None
  approach_rolls=sum(1 for r in S['rolls'] if r['ok'] and r['t']<8)
  approach_budget=1 if run_volley else 2
  if imminent and not crossing and t-S['lastroll']>1.25 and (S['counter_at'] is not None or approach_rolls<approach_budget):
   # Start diagonal input one frame before activating, since dash reads last input.
   S['dodgenext']=True;S['dodgevec']=u.Vector((forward.x-forward.y)*0.707,(forward.y+forward.x)*0.707,0)
   if 'BreathSweep' in mn:
    rx=loc.x-center.x;ry=loc.y-center.y;radius=max(math.hypot(rx,ry),1)
    S['dodgevec']=u.Vector(ry/radius,-rx/radius,0)
  if S['counter_at'] is not None and S['counter_hit_at'] is None:
   if any(v>S['initial_parts'].get(k,0) for k,v in parts(m).items()):S['counter_hit_at']=t
  if probe and aim=='paw' and dist==15 and S['counter_at'] is not None and t<S['counter_at']+1.4:
   probe.sample_weapon(t,p,mesh)
  if S['counter_at'] is not None and ((S['counter_hit_at'] is not None and t>S['counter_hit_at']+.15) or t>S['counter_at']+2.6):
   away=u.Vector(loc.x-center.x,loc.y-center.y,0);ll=max(math.hypot(away.x,away.y),1)
   forward=u.Vector(away.x/ll*.7-away.y/ll*.7,away.y/ll*.7+away.x/ll*.7,0);gap=1000
   if 'BreathSweep' in mn:
    # The configured arc travels from -60 to +60 degrees. Exit toward the
    # already swept side, rather than running alongside its advancing front.
    forward=u.Vector(away.x/ll*.7+away.y/ll*.7,away.y/ll*.7-away.x/ll*.7,0)
   # Use movement to leave the aura radius and keep energy for the next attack.
   if S['response_due'] is not None and t>=S['response_due']:
    ok=asc.try_activate_ability_by_class(ROLL);S['responses'].append({'t':round(t,3),'ok':ok,'kind':'followup'});log({'response':S['responses'][-1]});S['response_due']=None
  lastshot=7.946667/(1.15 if rage else 1)
  if S['counter_at'] is None and t>lastshot+1.2 and gap<180:
   if S['aim_started'] is None:S['aim_started']=t
   look=math.atan2(bone.y-loc.y,bone.x-loc.x)
   forward=u.Vector(math.cos(look),math.sin(look),0);gap=max(gap,36)
   movement.set_wants_to_run(False)
  if NO_FOLLOWUP_INPUT and S['counter_hit_at'] is not None:
   gap=0;S['dodgenext']=False;S['response_due']=None
   movement.set_wants_to_run(False)
  if S.get('dodgenext'):
   p.add_movement_input(S['dodgevec'],1,False)
   if S.get('dodgeready'):
    ok=asc.try_activate_ability_by_class(ROLL);S['rolls'].append({'t':round(t,3),'ok':ok});log({'roll':S['rolls'][-1]})
    S.update(lastroll=t,dodgenext=False,dodgeready=False)
   else:S['dodgeready']=True
  elif gap>35:p.add_movement_input(forward,1,False)
  # One real swing after shot three; repeat only after previous montage has ended.
  lastshot=7.946667/(1.15 if rage else 1)
  if S['counter_at'] is None and S['aim_started'] is not None and t>S['aim_started']+.1 and gap<180 and t-S['lastattack']>0.2:
   look=math.degrees(math.atan2(bone.y-loc.y,bone.x-loc.x));u.GameplayStatics.get_player_controller(w,0).set_control_rotation(u.Rotator(pitch=0,yaw=look,roll=0))
   facing_error=abs((look-p.get_actor_rotation().yaw+180)%360-180)
   if facing_error<15:
    ok=asc.try_activate_ability_by_class(ATTACK);S['attacks'].append({'t':round(t,3),'ok':ok,'gap':round(gap,1),'facing_error':round(facing_error,2)});log({'attack':S['attacks'][-1]});S['lastattack']=t
    if ok:S['counter_at']=t
  if t-S['lastsample']>0.1:
   S['samples'].append({'t':round(t,3),'p':vec(loc),'head':vec(mesh.get_socket_location('head')),'paw':vec(mesh.get_socket_location('front_paw_R')),'gap':round(gap,1),'parts':parts(m),'vitals':vitals(p),'player_tags':owned_tags(p),'monster_tags':owned_tags(m),'monster_dilation':m.get_editor_property('custom_time_dilation'),'active':active(m),'montage':mn});S['lastsample']=t
   S['samples'][-1]['ground_fire_count']=len(u.GameplayStatics.get_all_actors_of_class(w,u.knightMonsterGroundFire))
   S['samples'][-1]['effects']=[u.AbilitySystemLibrary.get_active_gameplay_effect_debug_string(h) for h in asc.get_active_effects(u.GameplayEffectQuery())]
  if t>30:
   cmd(w,'knight.Player.Status');cmd(w,'knight.Monster.Status')
   result={k:S[k] for k in ['shots','rolls','attacks','samples','followups','responses','counter_hit_at','ai_resumed','sweep_decisions','sweep_trace']};result.update(distance=dist,rage=rage,aim=aim,fixed_sweep=FIXED_SWEEP,reverse_third=REVERSE_THIRD,no_followup_input=NO_FOLLOWUP_INPUT,geometric_sweep=GEOMETRIC_SWEEP);S['results'].append(result)
   if probe:result['approach_probe']=probe.result()
   log({'stage':'end','distance':dist,'rage':rage,'aim':aim,'parts':parts(m)})
   with open(OUT+'/results.json','w',encoding='utf8') as f:json.dump(S['results'],f,ensure_ascii=False,indent=2)
   S['i']+=1
   if S['i']>=len(CASES):finish()
   else:L.editor_request_end_play();S.update(phase='restart',restartat=time.time()+3)
 except Exception:
  log({'error':traceback.format_exc()});finish()
H=u.register_slate_post_tick_callback(tick)
