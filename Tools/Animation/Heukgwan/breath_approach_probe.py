"""PIE-only approach comparisons and measurements for the remaining breath cases."""
import unreal as u


def vector(value):
    return [round(value.x, 2), round(value.y, 2), round(value.z, 2)]


class ApproachProbe:
    def __init__(self, mode, third_spread=None, third_lead=None):
        self.mode = mode
        self.projectiles = {}
        self.third_launched = False
        self.clear_at = None
        self.frames = []
        self.weapon = []
        self.weapon_montage = None
        self.trace_windows = []
        self.third_spread = third_spread
        self.spread_instance = None
        self.original_spread = None
        self.spread_armed_at = None
        self.spread_restored_at = None
        self.third_lead = third_lead
        self.original_leads = None
        self.lock_times = []

    @staticmethod
    def find_live_ability(monster):
        instances = [ability for ability in u.ObjectIterator(u.knightGameplayAbility_MonsterProjectileAttack)
                     if ability.get_outer() == monster
                     and ability.get_class().get_name() == 'GA_Heukgwan_BreathTriple_C']
        assert len(instances) == 1, 'Expected the PIE monster’s one BreathTriple instance'
        assert 'UEDPIE_' in instances[0].get_path_name(), 'Expected PIE package'
        return instances[0]

    def update_spread(self, monster, shot_count, t):
        """Temporarily override the live ability after volley two."""
        if (self.third_spread is None and self.third_lead is None) or self.spread_restored_at is not None:
            return
        if self.spread_instance is None and shot_count == 6:
            self.spread_instance = self.find_live_ability(monster)
            if self.third_spread is not None:
                self.original_spread = self.spread_instance.get_editor_property('enraged_spread_angle')
                assert abs(self.original_spread - 30) < .01, 'BreathTriple baseline spread changed'
                self.set_live_spread(self.third_spread)
            if self.third_lead is not None:
                self.original_leads = list(self.spread_instance.get_editor_property('enraged_aim_lock_lead_times'))
                assert len(self.original_leads) == 3 and abs(self.original_leads[2] - .8) < .01
                self.set_live_leads(self.original_leads[:2] + [self.third_lead])
            self.spread_armed_at = t
        elif shot_count >= 9:
            assert self.spread_instance is not None, 'Missed third-volley override window'
            if self.original_spread is not None:
                self.set_live_spread(self.original_spread)
            if self.original_leads is not None:
                self.set_live_leads(self.original_leads)
            self.spread_restored_at = t
            self.spread_instance = None

    def set_live_spread(self, angle):
        # This field is EditDefaultsOnly. Use the existing project editor
        # reflection helper only on the instance owned by the live PIE monster.
        assert 'UEDPIE_' in self.spread_instance.get_path_name(), 'Expected PIE package'
        assert u.knightMonsterRecipeLibrary.set_property_text(
            self.spread_instance, 'EnragedSpreadAngle', str(angle))
        assert abs(self.spread_instance.get_editor_property('enraged_spread_angle') - angle) < .01

    def set_live_leads(self, leads):
        values = '(' + ','.join(str(value) for value in leads) + ')'
        assert u.knightMonsterRecipeLibrary.set_property_text(
            self.spread_instance, 'EnragedAimLockLeadTimes', values)
        observed = list(self.spread_instance.get_editor_property('enraged_aim_lock_lead_times'))
        assert len(observed) == len(leads) and all(abs(a-b) < .001 for a,b in zip(observed,leads))

    @staticmethod
    def set_outer_radius(monster, radius):
        ability = ApproachProbe.find_live_ability(monster)
        assert 0 < radius <= ability.get_editor_property('projectile_radius')
        assert u.knightMonsterRecipeLibrary.set_property_text(
            ability, 'EnragedOuterProjectileRadius', str(radius))
        assert abs(ability.get_editor_property('enraged_outer_projectile_radius')-radius) < .01

    @staticmethod
    def pending_volley(player, shots, projectiles):
        if len(shots) < 3:
            return True
        names = {shot['name'] for shot in shots}
        for projectile in projectiles:
            if projectile.get_name() in names:
                delta = projectile.get_actor_location() - player
                axis = projectile.get_actor_forward_vector()
                if axis.x*delta.x + axis.y*delta.y + axis.z*delta.z <= 240:
                    return True
        return False

    def update_volley(self, t, player, movement, look, shots, projectiles, locked, lock_index):
        # Record the third volley separately so normal despawns are enough to
        # release the approach even after an evaded or damaging contact.
        recent = shots[6:9]
        names = {shot['name'] for shot in recent}
        if len(names) == 3:
            self.third_launched = True
        outstanding = []
        for projectile in projectiles:
            if projectile.get_name() not in names:
                continue
            position = projectile.get_actor_location()
            axis = projectile.get_actor_forward_vector()
            delta = position - player
            along = axis.x * delta.x + axis.y * delta.y + axis.z * delta.z
            if along <= 240:
                outstanding.append(projectile.get_name())
            self.projectiles[projectile.get_name()] = vector(axis)
        if self.third_launched and not outstanding and self.clear_at is None:
            self.clear_at = t
        if lock_index == 3 and self.clear_at is None:
            self.frames.append({'t':t, 'locked':locked, 'p':vector(player),
                                'velocity':vector(movement), 'mouth':vector(look),
                                'remaining':outstanding})

    def sample_weapon(self, t, player, monster_mesh):
        mesh = player.get_editor_property('mesh')
        anim = mesh.get_anim_instance()
        montage = anim.get_current_active_montage()
        if not montage:
            return
        if self.weapon_montage != montage:
            self.weapon_montage = montage
            self.trace_windows = []
            for event in u.AnimationLibrary.get_animation_notify_events(montage):
                state = event.get_editor_property('notify_state_class')
                if not isinstance(state, u.knightAnimNotifyState_MeleeTrace):
                    continue
                params = state.get_editor_property('trace_params')
                tag = str(params.mesh_component_tag)
                owner = mesh if tag == 'None' else next(
                    (m for m in player.get_components_by_class(u.MeshComponent)
                     if m.component_has_tag(tag)), None)
                assert owner is not None, f'No weapon mesh for {tag}'
                start = u.AnimationLibrary.get_anim_notify_event_trigger_time(event)
                end = start + u.AnimationLibrary.get_anim_notify_event_duration(event)
                self.trace_windows.append((start, end, params, owner))
        position = anim.montage_get_position(montage)
        for start, end, params, mesh in self.trace_windows:
            if start <= position <= end:
                self.weapon.append({
                    't':t, 'montage':montage.get_name(), 'montage_position':position,
                    'window':[start,end], 'radius':params.radius,
                    'blade_start':vector(mesh.get_socket_location(params.start_socket)),
                    'blade_end':vector(mesh.get_socket_location(params.end_socket)),
                    'paw':vector(monster_mesh.get_socket_location('front_paw_R')),
                    'forearm':vector(monster_mesh.get_socket_location('forearm_R')),
                })

    def result(self):
        if self.third_spread is not None or self.third_lead is not None:
            assert self.spread_restored_at is not None, 'Third-volley comparison did not finish'
        return {'mode':self.mode,'third_clear_at':self.clear_at,'volley_frames':self.frames,
                'third_axes':self.projectiles,'weapon_frames':self.weapon,
                'third_spread_override':self.third_spread,'spread_armed_at':self.spread_armed_at,
                'spread_restored_at':self.spread_restored_at,
                'third_lead_override':self.third_lead,'lock_times':self.lock_times}
