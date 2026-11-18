"""Author per-boss entrance tracks with the editor, preserving source animations/maps/combat rules."""
import unreal, re, json
out = re.search(r'-BossIntroOut=([^ ]+)', unreal.SystemLibrary.get_command_line()).group(1)
folder='/Game/Knight/Cinematics/Intros'
unreal.EditorAssetLibrary.make_directory(folder)
profiles = [
    dict(boss='Janyeol',idle='Animations/V2/AN_Janyeol_V2_015_idle',walk='Animations/V2/AN_Janyeol_V2_030_walk_forward',
         roar='Animations/V2/AN_Janyeol_V2_001_alarm',sound='Sounds/S_Janyeol_Roar_Engage',start=5.3,rate=.8966666,delay=.25,stride=864.,cycles=1.5,
         close=(1500,850,150),wide=(2600,1100,250),low=(2500,1000,-60)),
    dict(boss='Janhyang',idle='Animations/States/AN_Janhyang_V2_023_idle',walk='Animations/Locomotion/AN_Janhyang_V2_045_walk_forward',
         roar='Animations/Attacks/AN_Janhyang_V2_017_sonic_wave',sound='Sounds/S_Janhyang_Roar_Encounter',start=0,rate=1.5,delay=.6,stride=142.,cycles=2.,
         close=(900,500,80),wide=(1900,700,180),low=(1850,650,-60)),
    dict(boss='Heukgwan',idle='Animations/AN_Heukgwan_Stand',walk='Animations/Locomotion/AN_Heukgwan_Walk_Stride',
         roar='Animations/RootMotion/AN_Heukgwan_Equip_RM',sound='Sounds/S_Heukgwan_Roar_Encounter',start=5.8,rate=1.,delay=.45,stride=770.,cycles=1.,
         close=(1900,650,150),wide=(2400,700,240),low=(2300,650,-60))]
report=[]
for i,p in enumerate(profiles,1):
    root='/Game/Knight/Creatures/'+p['boss']+'/'
    path=folder+'/DA_Intro_'+p['boss']
    asset=unreal.load_asset(path)
    if not asset:
        factory=unreal.DataAssetFactory()
        factory.set_editor_property('data_asset_class',unreal.knightRaidIntroDefinition)
        asset=unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Intro_'+p['boss'],folder,unreal.knightRaidIntroDefinition,factory)
    for prop in ('idle','walk','roar'):
        source=unreal.load_asset(root+p[prop])
        assert source,root+p[prop]
        # Dedicated pose-only copies: lock source root translation without changing any combat animation.
        target=folder+'/AN_Intro_'+p['boss']+'_'+prop.title()
        anim=unreal.load_asset(target)
        if not anim:
            anim=unreal.EditorAssetLibrary.duplicate_asset(root+p[prop],target)
            unreal.AnimationLibrary.set_root_motion_enabled(anim,False)
            unreal.AnimationLibrary.set_is_root_motion_lock_forced(anim,True)
            unreal.EditorAssetLibrary.save_loaded_asset(anim)
        asset.set_editor_property(prop,anim)
    for prop,value in dict(head_bone='head',close_duration=2.,walk_duration=3.,roar_duration=2.5,return_duration=.5,
                           walk_cycles=p['cycles'],stride_distance=p['stride'],roar_start_time=p['start'],roar_play_rate=p['rate'],sound_delay=p['delay'],
                           close_offset=unreal.Vector(*p['close']),wide_offset=unreal.Vector(*p['wide']),roar_offset=unreal.Vector(*p['low']),
                           roar_sound=unreal.load_asset(root+p['sound']),field_of_view=45.,fill_intensity=200. if i==2 else 0.,
                           fill_color=unreal.LinearColor(.7,.82,1.,1.) if i==2 else unreal.LinearColor(1.,.88,.72,1.),
                           focus_offset=unreal.Vector(120,0,-60) if i==1 else unreal.Vector(220,0,-80) if i==3 else unreal.Vector(0,0,0),exposure_bias=-1. if i==1 else 0.).items():
        asset.set_editor_property(prop,value)
    assert asset.get_editor_property('roar_sound'),p['sound']
    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    raid=unreal.load_asset('/Game/Knight/Raids/DA_RaidStage0'+str(i))
    raid.set_editor_property('entrance',asset)
    unreal.EditorAssetLibrary.save_loaded_asset(raid)
    report.append({'profile':path,'raid':raid.get_path_name(),'source':p,
                   'sound_duration':asset.get_editor_property('roar_sound').get_editor_property('duration'),
                   'animation_lengths':{key:asset.get_editor_property(key).get_play_length() for key in ('idle','walk','roar')}})
with open(out+'/Authored.json','w',encoding='utf-8') as f:json.dump(report,f,ensure_ascii=False,indent=2)
unreal.log('BOSS_INTRO_ASSETS_SAVED')
