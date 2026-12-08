# 흑관 최후 궁극기 순간이동 연기 장막(NS_Heukgwan_BlinkVeil)을 만든다. 여러 번 돌려도 같은 결과가 나온다.
#
# 출발과 도착이 같은 장막을 쓴다(knightGameplayAbility_HeukgwanCrystalCollapse::SpawnSoulSmoke).
# 출발: 몸이 보라 불꽃 영혼으로 접히는 동안 가슴 높이에서 피어 접히는 모습을 가린다.
# 도착: 영혼이 도착점 가슴 높이에 닿으면 피고, 몸은 그 안에서 0.5초 동안 맺힌다(BlinkBodyReformSeconds).
# 반지름 1800: 연기 텍스처 가장자리가 투명해서 900으로는 장막이 흑관 몸(약 10m)보다 훨씬 작게 보였다.
# 이펙트 품질(sg.EffectsQuality 0~3): 연기 장막과 보랏빛은 "여기 나타났다"는 신호라 모든 단계, 잔연기는 중간부터, 불티는 높음부터.
import unreal

PATH = '/Game/Knight/Creatures/Heukgwan/VFX/Blink/NS_Heukgwan_BlinkVeil'
L = lambda s: unreal.log_warning('BV| ' + str(s))
B = unreal.knightMonsterFXBuilder
EAL = unreal.EditorAssetLibrary

smoke = unreal.load_asset('/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_BreathSmoke')
glow = unreal.load_asset('/Game/Knight/Creatures/Heukgwan/VFX/Materials/MI_Heukgwan_BreathCore_Rage')
ember = unreal.load_asset('/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_Ember')
ns = B.build_dark_blink_veil_system(PATH, smoke, glow, ember, 1800.0, unreal.LinearColor(0.6, 0.42, 0.85, 1.0))

signal = unreal.load_asset('/Game/Knight/Creatures/Shared/Effects/NET_Monster_Signal')
for name, min_q, scales in (('Veil', 0, (1.0, 1.0, 1.0, 1.0)), ('Glow', 0, (1.0, 1.0, 1.0, 1.0)),
                            ('Wisps', 1, (0.0, 0.6, 0.85, 1.0)), ('Embers', 2, (0.0, 0.0, 0.8, 1.0))):
    if not B.configure_emitter_scalability(ns, signal, name, min_q, *scales):
        L('ERR emitter %s' % name)
EAL.save_loaded_asset(ns)
L('system %s' % ns.get_path_name())
L('DONE')
