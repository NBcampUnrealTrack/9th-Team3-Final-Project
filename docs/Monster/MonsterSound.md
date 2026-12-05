# 몬스터 사운드 교체 가이드 (잔열 · 잔향 · 흑관 · Minotaur)

잔열·잔향·흑관·Minotaur 소리를 새 음원으로 바꿀 때 보는 문서. 에셋 이름과 연결은 그대로 두고 **음원 파일만 바꿔서 다시 가져오기(Reimport)** 하는 것이 기본이다.

- 에셋: `/Game/Knight/Creatures/Janyeol/Sounds`, `/Game/Knight/Creatures/Janhyang/Sounds`, `/Game/Knight/Creatures/Heukgwan/Sounds`, `/Game/Knight/Creatures/Minotaur/Sounds`
- 원본 wav: `Tools/Sound/<몬스터>/CRT_<몬스터>_*.wav` (git에 올리지 않음)
- 이름 규칙: `S_<몬스터>_<이름>` ← `CRT_<몬스터>_<이름>.wav`, 여러 개 중 무작위면 `_01`, `_02` … + 큐 `SC_<몬스터>_<이름>`

---

## 1. 교체 순서

1. 새 wav를 원본 경로에 **같은 파일 이름으로** 덮어쓴다.
2. 콘텐츠 브라우저에서 해당 `S_` 에셋(폴더째 여러 개 선택해도 됨) 우클릭 → **Reimport**.
3. PIE에서 해당 동작을 확인한다(`knight.Monster.Attack <이름>`으로 원하는 공격을 바로 쓸 수 있다).

모든 `S_` 에셋의 원본 경로는 프로젝트 기준 상대 경로(`../../../../../Tools/Sound/...`)로 저장돼 있어서, 저장소 위치가 달라도 Tools 폴더에 파일만 있으면 Reimport가 된다.

예외로 원본 파일 이름이 다른 것:

| 에셋 | 원본 파일 |
|---|---|
| S_Janyeol_Slam_01 / _02 | `Tools/Sound/Janyeol/TestSound_Janyeol_Slam_1.wav` / `_2.wav` (예전 임시 소리. 팀 공용 타격음 SC_Janyeol_Slam에서 씀) |
| S_Janhyang_Sonic_Tinnitus | `CRT_Janhyang_Sonic_Tinnitus_3s.wav` |
| S_Janhyang_WingFlap_Hover | `CRT_Janhyang_WingFlap_Hover_Loop.wav` |

## 2. Reimport해도 유지되는 것 / 다시 봐야 하는 것

유지됨 (에셋에 저장된 값):
- 볼륨·반복(Looping)·사운드 클래스(SC_Knight_SFX)·감쇠(ATT_Monster_Voice)
- 노티파이 위치와 노티파이 볼륨, 큐 구성, 코드 슬롯 연결

새 음원이 아래에 해당하면 손봐야 한다:

| 바뀐 점 | 할 일 |
|---|---|
| 앞쪽 무음 길이가 다름 | 타격음 노티파이는 "발이 땅에 닿는 프레임 − wav 앞 무음"으로 맞춰 둠. 소리 시작이 늦어지면 노티파이를 그만큼 당긴다 |
| 변형 개수가 늘거나 줄어듦 | `S_..._03`을 더 가져오고 해당 `SC_` 큐의 Random 노드에 연결(빼면 반대로) |
| 단일 소리에 변형이 생김 | 큐 `SC_`를 새로 만들어 기존 `S_` 대신 연결(노티파이·데이터 에셋·GA 슬롯) |
| 반복용 소리 | 처음과 끝이 이어지게(seamless) 만든다. `_Loop` 에셋은 Looping이 켜진 채로 둔다 |
| 음량 차이 | 원본을 비슷한 크기로 맞춰 온다. 개별 조정값은 아래 표의 "현재 볼륨" |

## 3. 반복 소리와 현재 볼륨

| 에셋 | 쓰는 곳 | 비고 |
|---|---|---|
| S_Janyeol_Body_Heat_Loop | DA_Janyeol LoopSounds | 살아 있는 동안 계속. 볼륨 0.45 |
| S_Janyeol_Idle_Growl_Loop | DA_Janyeol LoopSounds | 교전 중 3초 들리고 6~10초 쉼(BurstTime/RestTime). 볼륨 0.5 |
| S_Janyeol_Breath_Fire_Loop | AM_Janyeol_Breath (Knight Loop Sound 구간) | 브레스 분출 동안 |
| S_Janyeol_Charge_Run_Loop | GA_Janyeol_Charge (RushEffects.LoopSound) | 돌진 동안 |
| S_Janhyang_Tornado_Chase_Loop | GA_Janhyang_Tornado (LoopSound) | 토네이도가 쫓는 동안 |
| S_Janhyang_WingFlap_Hover | BP_Janhyang (AirTurn HoverSound) | 반복 아님. 1.5초마다 다시 틂 |

그 밖의 볼륨: 큐 `SC_` 전부 0.75, 잔열 발소리 노티파이 0.6, Burn_Sizzle 0.6, **포효 노티파이 1.5**(잔열 Roar_Engage·Roar_Enrage, 잔향 Roar_Encounter·Roar_GlideAlert·Roar_Resonance).

그로기(다운) 울부짖음: 다운 몽타주 시작(0초)에 크게 겹쳐 낸다. 그로기를 만든 손맛을 주는 소리라 다른 소리보다 크다.
- 잔열 `AM_Janyeol_Down`: Roar_Enrage(볼륨 1.5, 피치 1.15) + 기존 Hit_Moan. 이어서 Down_Collapse 1.65초, GroggyBreath 2.3초
- 잔향 `AM_Janhyang_Down`: Hit_Screech_01(볼륨 1.8, 피치 0.75) + Hit_Screech_02(0.15초, 볼륨 1.2, 피치 0.9). GroggyBreath는 울부짖음과 겹치지 않게 0.1 → 1.8초로 옮김
- 전용 음원이 생기면 이 노티파이들을 그 소리 하나로 바꾼다.

잔향 근접 공격 소리 (기존 음원 재사용, 전용 음원이 생기면 교체):
- `AM_Janhyang_Bite`: 잔열 SC_Janyeol_Bite_Snap(1.02초, 피치 1.2) — 머리가 멈추는 순간
- `AM_Janhyang_ShoulderSlam`: SC_Janhyang_WingFlap(0.05초) + Exhaust_Landing_Thud(0.70초, 볼륨 1.3) — 몸이 내려꽂히는 순간
- `AM_Janhyang_WingStrike`: 날갯짓(0.35초)에 SC_Janhyang_TailStab(0.74초) 추가 — 꼬리가 앞으로 찌르는 순간

타격음 시간을 정할 때는 Play Rate 구간을 풀어 실제 시간으로 바꾼 뒤, wav 앞 무음을 빼서 소리가 커지는 순간을 접지·타격 프레임에 맞춘다.

## 4. 노티파이가 아닌 곳에 연결된 소리

노티파이는 몽타주를 열면 보이지만, 아래는 데이터 에셋·GA·BP의 슬롯에 들어 있다.

| 에셋 | 슬롯 |
|---|---|
| S_Janyeol_GroundFire_Beat / Eruption / Rumble | GA_Janyeol_GroundFire |
| SC_Janyeol_BackSpike_Fall / Impact | GA_Janyeol_BackSpike (가시 비 Fall/ImpactSound) |
| SC_Janyeol_Part_Break, S_Janyeol_Tail_Drop | DA_Janyeol_Parts (BreakSound, BreakPieceLandSound). Part_Break는 DA_Recipe_Janyeol에도 있음 |
| SC_Janyeol_Burn_Sizzle | GCN_Burn_Loop (플레이어 화상) |
| S_Janhyang_Sonic_Shot | GA_Janhyang_Sonic, GA_Janhyang_SonicShock (FireSound) |
| S_Janhyang_Sonic_Breath | GA_Janhyang_SonicBreath |
| S_Janhyang_Tornado_Spawn | GA_Janhyang_Tornado (SpawnSound) |
| S_Janhyang_Chest_Core_Break | DA_Janhyang_Parts, DA_Recipe_Janhyang (BreakSound) |
| SC_Janhyang_DarkEcho | GA_Janhyang_DarkAmbush, GA_Janhyang_Glide (DarkEchoSound) |
| S_Janhyang_Sonic_Tinnitus | 코드에서 경로로 불러옴(청각 마비). 이름을 바꾸면 `knightCameraModifier_Deafen.cpp`도 바꿔야 함 |
| S_Janhyang_Glide_Dive_Whoosh, SC_Janyeol_Swipe_Whoosh | DA_Janhyang, DA_Janyeol (NearMissSound, 공격이 스쳤을 때). 잔향 소리는 서서히 커지는 소리라 NearMissStartTime 0.42초부터 틀어 스친 순간에 가장 크게 들리게 함. 음원을 바꾸면 이 값도 다시 맞춘다 |

## 5. 잔향 어둠 초음파 (SC_Janhyang_DarkEcho)

어둠이 덮인 동안 플레이어 둘레 아무 방향(800~2000cm)에서 0.4~0.9초마다 초음파를 하나씩 튼다. 소리 길이(4초)보다 간격이 짧아 여러 개가 겹쳐 사방에서 들린다. 위치 단서는 날갯짓(CircleFlapSound)이 따로 맡는다.

- 지금은 초음파 브레스 소리(S_Janhyang_Sonic_Breath, 박쥐 울음)를 피치 0.9~1.3배, 볼륨 0.4로 쓴다. 전용 음원이 생기면 큐의 Random 노드만 바꾸면 된다(여러 개 넣으면 무작위로 섞임).
- 간격·거리·피치·볼륨은 GA의 Attack|Darkness 항목 DarkEcho* 값으로 조절한다.

## 6. 흑관

모든 소리는 사운드 클래스 SC_Knight_SFX, 감쇠 ATT_Monster_Voice(3000 / 12000). 예외는 아래 표에 적었다.

포효·궁극기 계열은 멀리서도 크고 압도적으로 들리게 감쇠 ATT_Monster_Roar를 쓴다: 80m까지 줄지 않고 300m에서 0(선형), 60m 안쪽부터 방향감이 줄어 25m 안에서는 사방에서 감싸듯 들린다.

| 소리 | 볼륨 |
|---|---|
| S_Heukgwan_Roar_Encounter / Roar_Enrage | 1.4 (노티파이 1.5) |
| S_Heukgwan_Down_Howl | 1.3 (노티파이 1.5) |
| S_Heukgwan_Ult_Charge / Ult_Blast | 1.6 / 1.8 |
| SC_Heukgwan_Ult_WingFlap / Ult_Landing | 1.2 (궁극기 몽타주 전용 큐. 포효 몽타주의 날갯짓·착지는 일반 감쇠 그대로) |
| S_Heukgwan_Absorb_Start / Absorb_Loop | 1.6 / 1.2 |
| S_Heukgwan_Global_Blast | 1.8, 감쇠 없음 | 큐 `SC_Heukgwan_*`은 무작위(같은 소리 연속 없음), 볼륨 0.75.

- 가져오지 않은 것: `CRT_Heukgwan_Bite_Snap.wav`(Bite_Snap_01과 같은 파일), `Rock_*` 4개(기물 던지기 #529 구현 때 연결)

| 소리 | 쓰는 곳 | 시간(애니 기준) |
|---|---|---|
| SC_Heukgwan_Claw_Whoosh / Claw_Impact | AM_Heukgwan_ClawSwipe, ClawCombo | 1.10 / 1.43 (오른 앞발 접지) |
| SC_Heukgwan_Tail_Whoosh | AM_Heukgwan_ClawSwipe | 2.35 (꼬리 판정 2.5 전에 커지게) |
| SC_Heukgwan_Bite_Snap | AM_Heukgwan_Bite | 0.85 (머리가 멈추는 순간) |
| S_Heukgwan_GrabPin_Pounce | AM_Heukgwan_GrabPin | 0.85 (도약) |
| SC_Heukgwan_PawSlam_Impact | GA_Heukgwan_PawSlam (HitAreaSound), AM_Heukgwan_BreathSweep 2.42(볼륨 0.8) | 판정 순간 |
| S_Heukgwan_GrabPin_Pin | GA_Heukgwan_GrabPin (HitAreaSound) | 판정 순간 |
| S_Heukgwan_Breath_Charge | AM_Heukgwan_BreathShot 0.00, BreathTriple 2.45, BreathSweep 0.00 | 첫 발사 직전 |
| SC_Heukgwan_Breath_Shot / Breath_Impact | 브레스 GA 3개 (FireSound, ImpactEffects.ImpactSound) | 발사·착탄마다 |
| S_Heukgwan_Sweep_Whoosh | AM_Heukgwan_BreathSweep | 8.20 (휩쓸기) |
| S_Heukgwan_Roar_Encounter / Roar_Enrage | AM_Heukgwan_Roar / EnrageStart | 2.00, 볼륨 1.5 |
| SC_Heukgwan_WingFlap_Heavy, S_Heukgwan_Landing_Thud | 포효 2.30·5.85 / 5.95 | 날갯짓, 착지 |
| SC_Heukgwan_Ult_WingFlap, Ult_Landing | AM_Heukgwan_Ult 1.65·2.00·4.30·5.70 / 12.95(볼륨 1.3) | 날갯짓, 착지 |
| S_Heukgwan_Ult_Charge, Ult_Blast | AM_Heukgwan_Ult 6.50 (기 모으기), GA_Heukgwan_Ult HitAreaSound | 공중 체공 시작, 착지 폭발 |
| SC_Heukgwan_Hit | AM_Heukgwan_Hit (부위 파괴 경직, 패링 반동) | 0.00 |
| S_Heukgwan_Down_Howl, Landing_Thud | AM_Heukgwan_Down | 0.00(볼륨 1.5), 2.15(쓰러짐) |
| S_Heukgwan_GetUp | AM_Heukgwan_GetUp | 0.90 |
| S_Heukgwan_Death, Landing_Thud | AM_Heukgwan_Death | 0.00(볼륨 1.3), 5.60 |
| S_Heukgwan_Absorb_Start | AM_Heukgwan_CrystalAbsorb | 1.40 (결정을 잇는 포효) |
| SC_Heukgwan_Footstep | Walk_Stride, Walk_L/R(옆걸음), TurnL/R_RM | 발 고정 커브가 켜지는 순간(옆걸음은 발 높이), 앞발 0.6 · 뒷발 0.45 |
| S_Heukgwan_Part_Break, Tail_Drop | DA_Heukgwan_Parts, DA_Recipe_Heukgwan (Head·ForelegR·Tail BreakSound, Tail BreakPieceLandSound) | 꼬리 조각 메시가 없어 Tail_Drop은 아직 안 남 |
| S_Heukgwan_WeakPoint_Break, Global_Blast | GA_Heukgwan_CrystalAbsorb (CancelSound, BlastSound) | Global_Blast는 감쇠 없음(맵 어디서나 같은 크기) |
| S_Heukgwan_Crystal_* | BP_Heukgwan_Crystal (Contaminate·Prime·Explosion·Deflect·HumLoopSound) | Hum_Loop는 ATT_Monster_Ambient(600 / 2400), 볼륨 0.35 |

반복 소리 (DA_Heukgwan LoopSounds):

| 에셋 | 조건 |
|---|---|
| S_Heukgwan_Idle_Growl_Loop | 교전 중 3초 들리고 6~10초 쉼. 반응·다운·결정 거두기 중에는 줄임. 볼륨 0.5 |
| S_Heukgwan_Down_GroggyBreath_Loop | RequiredTags State.HitReact.Knockdown (다운 중에만, 1.5초에 걸쳐 커짐) |
| S_Heukgwan_Absorb_Loop | RequiredTags State.Monster.CrystalAbsorbing (결정 거두기 충전 중에만) |

`RequiredTags`: 비어 있지 않으면 그 태그 중 하나가 붙어 있을 때만 들린다. MuteTags가 우선한다.

## 7. Minotaur (튜토리얼 몬스터)

원본은 `Tools/Sound/Minotaur/Monster_Minotaur_Final/` (18종 31개, 음량은 원본에서 역할별로 맞춰 옴). 사운드 클래스는 모두 SC_Knight_SFX.

- 감쇠: 목소리·휘두름은 ATT_Monster_Voice, 큰 충격(Ram_Impact, Rise_Slam, Jump_Land)과 포효는 ATT_Monster_Roar, 발소리·반복 소리는 ATT_Monster_Ambient.
- 큐 `SC_Minotaur_*` 8개는 무작위(같은 소리 연속 없음), 피치 0.95~1.05, 볼륨 0.75.
- 몽타주 시간은 레시피가 넣은 재생 속도 구간(젖히기 0.7배, 꼭대기 멈칫, 타격 1.3배)이 들어간 몽타주 기준이다. 원본 애니 시간과 다르다.

| 소리 | 쓰는 곳 | 시간(몽타주 기준) |
|---|---|---|
| SC_Minotaur_Windup_Grunt | AM_Minotaur_Attack1~5, LeapSlam 시작 / Attack5 박치기 젖히기 | 0.00 / 2.17 |
| SC_Minotaur_Fist_Whoosh | Attack1 0.35, Attack2 0.42, Attack5 0.35·0.85·1.25 | 주먹 판정 직전 |
| S_Minotaur_Ram_Charge | Attack3 0.33, Attack5 2.47, AM_Minotaur_Ram Dash 0.56 | 앞으로 나가는 순간 |
| SC_Minotaur_Fist_Impact | GA_Minotaur_Attack1·2·5 (HitParams.HitSound) | 플레이어가 그냥 맞았을 때만 |
| SC_Minotaur_Ram_Impact | GA_Minotaur_Attack3 (HitParams.HitSound), AM_Minotaur_Ram Impact 1.22 | 박치기가 맞았을 때 |
| SC_Minotaur_Rise_Slam | GA_Minotaur_Attack4 (HitAreaSound) | 범위 판정 순간 |
| S_Minotaur_Jump_Takeoff / Jump_Land | AM_Minotaur_LeapSlam | 0.42 (Rise 구간) / 1.39 (Land 구간, 판정 1.41) |
| SC_Minotaur_Hit | BP_Minotaur HitStagger 컴포넌트 (StaggerSound), AM_Minotaur_Hit 0.00 | 맞아서 경직할 때, 부위 파괴 경직·패링 반동 |
| S_Minotaur_Roar_Enrage | AM_Minotaur_EnrageStart (볼륨 1.5), AM_Minotaur_Roar (교전 포효, 볼륨 1.3, 피치 0.92) | 0.00 |
| S_Minotaur_Down_Collapse | AM_Minotaur_Down, AM_Minotaur_Exhaust | 0.35 (주저앉음) |
| S_Minotaur_GetUp | AM_Minotaur_GetUp 0.00, AM_Minotaur_ExhaustEnd 1.20 | 일어나기 시작 |
| S_Minotaur_Death | AM_Minotaur_Death | 0.00 |
| S_Minotaur_PartBreak_Horn | DA_Minotaur_Parts, DA_Recipe_Minotaur (머리 BreakSound) | 뿔 파괴 |
| SC_Minotaur_Footstep | AN_Minotaur_WalkF·WalkF2(발 고정 커브가 켜지는 순간), Run·WalkB·WalkL·WalkR(발 높이가 바닥에 닿는 순간) | 볼륨 0.7 |

반복 소리 (DA_Minotaur LoopSounds):

| 에셋 | 조건 |
|---|---|
| S_Minotaur_Idle_Growl_Loop | 교전 중 3초 들리고 6~10초 쉼. 반응·다운·탈진 중에는 줄임. 볼륨 0.4 |
| SC_Minotaur_Snort | 교전 중 6~10초마다 콧김 한 번(큐 안의 Delay로 간격을 둠. 큐 = Looping → Concatenator(Delay, Random)). 반응·다운·탈진 중에는 줄임 |
| S_Minotaur_Down_GroggyBreath_Loop | RequiredTags State.HitReact.Knockdown, State.Monster.Exhausted (그로기·탈진 중에만, 1.5초에 걸쳐 커짐) |

레시피 Build와의 관계:
- 몽타주 Sound 트랙 노티파이는 Build가 지우지 않는다(Build는 판정·재생 속도·튜토리얼 노티파이만 다시 넣는다).
- GA의 HitParams는 Build가 레시피 값으로 덮어쓴다. 그래서 적중음(HitSound)은 레시피 공격 항목(Attack1·2·3·5)의 HitParams에도 넣어 두었다. 바꿀 때는 레시피 쪽을 고친다.
- 머리 BreakSound도 레시피 Parts와 DA_Minotaur_Parts 둘 다에 있다.
- 쓰지 않는 공격 GA_Minotaur_Ram에도 소리를 달아 두었다(다시 켤 때 그대로 쓰도록).

공용 코드 슬롯(다른 몬스터에도 쓸 수 있음):
- `FknightMeleeHitParams.HitSound`: 그냥 맞았을 때(가드·패링·회피 제외) 맞은 자리에서 공용 피격 큐와 함께 난다. 헛손질에는 나지 않는다.
- `UknightMonsterHitStaggerComponent.StaggerSound` / `SoundAttachName`: 경직 애니가 시작될 때 한 번. 덧셈 움찔에는 나지 않는다.
- `UknightMonsterRecipeLibrary::SetSoundCueRepeatDelay`: 한 번짜리 Cue를 "쉬고 → 소리"를 되풀이하는 반복 Cue로 감싼다(LoopSounds에 넣기 위해).
