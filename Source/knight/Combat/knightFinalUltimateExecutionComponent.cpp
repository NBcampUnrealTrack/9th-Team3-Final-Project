#include "Combat/knightFinalUltimateExecutionComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/LineBatchComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightPartsComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "MotionWarpingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	TAutoConsoleVariable<int32> CVarExecutionBossReaction(TEXT("knight.FinalUltimate.BossReaction"), 1,
		TEXT("1 = the boss flinches, cries out and (final blow) snaps its neck chain by physics on each execution strike, 0 = off (for comparison)."),
		ECVF_Cheat);

	FknightExecutionBossReaction MakeBossReaction(float TriggerTime, float FlinchStrength, float FlinchSeconds, bool bFinalBlow = false,
		float PhysicsKick = 0.f, float PhysicsKickUp = 0.f, float PhysicsBlend = 0.75f, float PhysicsSeconds = 0.7f)
	{
		FknightExecutionBossReaction Reaction;
		Reaction.TriggerTime = TriggerTime;
		Reaction.FlinchStrength = FlinchStrength;
		Reaction.FlinchSeconds = FlinchSeconds;
		Reaction.bFinalBlow = bFinalBlow;
		Reaction.PhysicsKick = PhysicsKick;
		Reaction.PhysicsKickUp = PhysicsKickUp;
		Reaction.PhysicsBlend = PhysicsBlend;
		Reaction.PhysicsSeconds = PhysicsSeconds;
		return Reaction;
	}

	FknightFinalUltimateShot MakeDefaultShot(float Yaw, float DistanceScale, float HeightScale, float AimHeightScale, float FieldOfView,
		float FollowTime, float BlendIn, float BlendOut, bool bAlignToPlayerAxis = false, float AimPlayerWeight = 0.f, float DriftIn = 0.f)
	{
		FknightFinalUltimateShot Shot;
		Shot.Yaw = Yaw;
		Shot.DistanceScale = DistanceScale;
		Shot.HeightScale = HeightScale;
		Shot.AimHeightScale = AimHeightScale;
		Shot.FieldOfView = FieldOfView;
		Shot.FollowTime = FollowTime;
		Shot.BlendIn = BlendIn;
		Shot.BlendOut = BlendOut;
		Shot.bBlockInput = true;
		Shot.bAlignToPlayerAxis = bAlignToPlayerAxis;
		Shot.AimPlayerWeight = AimPlayerWeight;
		Shot.DriftIn = DriftIn;
		return Shot;
	}

	FknightExecutionCut MakeCut(float StartTime, const FknightFinalUltimateShot& Shot)
	{
		FknightExecutionCut Cut;
		Cut.StartTime = StartTime;
		Cut.Shot = Shot;
		return Cut;
	}

	FknightExecutionMotionStep MakeMotionStep(float StartTime, float PlayRate, float StartPosition = 0.f, float StartPosition1H = -1.f,
		float HoldAtPosition = -1.f)
	{
		FknightExecutionMotionStep Step;
		Step.StartTime = StartTime;
		Step.PlayRate = PlayRate;
		Step.StartPosition = StartPosition;
		Step.StartPosition1H = StartPosition1H;
		Step.HoldAtPosition = HoldAtPosition;
		Step.bFaceBoss = true;
		return Step;
	}

	FknightExecutionBossMotion MakeBossMotion(float StartTime, float PlayRate, float StartPosition = 0.f, float HoldAtPosition = -1.f)
	{
		FknightExecutionBossMotion Motion;
		Motion.StartTime = StartTime;
		Motion.PlayRate = PlayRate;
		Motion.StartPosition = StartPosition;
		Motion.HoldAtPosition = HoldAtPosition;
		Motion.bDisableRootMotion = true;
		return Motion;
	}

	FknightExecutionImpactEvent MakeImpactEvent(float TriggerTime, float HitStop, float SlowDilation, float SlowSeconds, float Shake,
		float FlashAlpha, float FlashDuration, float EffectScale = 1.5f, float SecondaryScale = 1.5f, bool bOnPlayer = false,
		bool bAtBladeContact = false)
	{
		FknightExecutionImpactEvent Event;
		Event.TriggerTime = TriggerTime;
		Event.HitStop = HitStop;
		Event.SlowMotionDilation = SlowDilation;
		Event.SlowMotionSeconds = SlowSeconds;
		Event.ShakeIntensity = Shake;
		Event.FlashAlpha = FlashAlpha;
		Event.FlashDuration = FlashDuration;
		Event.EffectScale = EffectScale;
		Event.SecondaryEffectScale = SecondaryScale;
		Event.bSpawnEffectOnPlayer = bOnPlayer;
		Event.bSpawnEffectAtBladeContact = bAtBladeContact;
		return Event;
	}
}

UknightFinalUltimateExecutionComponent::UknightFinalUltimateExecutionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 옆에서 보스와 나이트를 함께 잡는 노심 찌르기 컷, 기본 처형 컷(BP_Knight → FinalUltimateExecution에서 조절).
	CoreStabDuration = 1.10f;
	CoreStabImpactDelay = 0.46f;
	CoreStabHitStop = 0.09f;
	CoreStabSlowMotionDilation = 0.50f;
	CoreStabSlowMotionSeconds = 0.22f;
	CoreStabShake = 0.65f;
	CoreStabFlashAlpha = 0.22f;
	CoreStabMontagePlayRate = 1.15f;
	CoreStabImpactEffectScale = 1.55f;
	CoreStabShot = MakeDefaultShot(38.f, 1.48f, -0.02f, -0.22f, 50.f, 0.22f, 0.16f, 0.35f, true, 0.65f, 0.14f);
	ExecutionShot = MakeDefaultShot(-55.f, 1.9f, 0.2f, 0.f, 54.f, 0.35f, 0.22f, 0.4f, true, 0.4f, 0.1f);

	// 잔열 3회차 처형 4컷+여운: 강베기 2타·물어뜯기 가드 진입(Cut1) → 힘겨루기 측면 미디엄(Cut2)
	//   → 밀쳐 내기·도약 체공·"/" 사선 막타 로우앵글 미디엄(Cut3) → 일어선 잔열 전신 와이드(Cut4) → 원경 측면 크레인 업 여운(Finale).
	// 처형 자리: 세 보스 모두 머리 앞. 서서 헐떡이는 잔열은 정면, 쓰러진 잔향·흑관은 머리가 놓인 쪽 바깥이 된다.
	// 몽타주·이펙트·소리는 BP_Knight → FinalUltimateExecution → JanyeolExecution에서 정한다.
	JanyeolExecution.ExecutionSpotBone = TEXT("head");
	JanyeolExecution.Duration = 5.75f;
	JanyeolExecution.ImpactDelay = 4.28f;
	JanyeolExecution.MontagePlayRate = 0.82f;
	JanyeolExecution.HitStop = 0.22f;
	JanyeolExecution.SlowMotionDilation = 0.20f;
	JanyeolExecution.SlowMotionSeconds = 0.75f;
	JanyeolExecution.ShakeIntensity = 1.40f;
	JanyeolExecution.FlashAlpha = 0.36f;
	JanyeolExecution.FlashDuration = 0.24f;
	// 나이트: 강베기 2타 → 왼손 손바닥을 검날에 댄 대검 패링 가드(AS_Knight_Execution_ParryBrace) → 힘겨루기 버티기
	//   → 밀쳐 낸 뒤 지상에서 자연스럽게 도약해 공중 정점에서 체공한 뒤 사선("/")으로 내려찍는 막타(AM_Knight_1H_ParryCounter_C).
	// 가드 진입(1.40)은 강베기 2타(Heavy_3)가 팔로스루로 칼을 수직으로 치켜드는 구간보다 앞서 시작한다.
	// 1.50에 시작하면 블렌드 초반에 그 수직 자세가 섞여 칼끝이 잠깐 위로 튀었다. 배속을 낮춰 버티기 자세(0.22)에 닿는 시각(약 1.84)은 그대로 둔다.
	JanyeolExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.40f, 0.50f, 0.f, -1.f, 0.22f),
		MakeMotionStep(2.00f, 0.45f, 0.22f, 0.22f, 0.22f),
		MakeMotionStep(3.40f, 0.88f, 0.00f, 0.00f)
	};
	// 보스: 두 번째 강베기에 머리를 빼는 듯 예비 동작을 시작해 바로 물어뜯는다(Bite). 맞물리는 순간(2.00) 직전에 멈춘 자세가 되어야
	// 힘겨루기 컷(Cut2)이 그 자세로 가림 없는 각도를 고른다(강베기 히트스톱까지 약 0.7초 걸린다). 앞으로 덮치는 턱이 나이트 머리 위 칼 높이에 오는 자세(0.70)에서
	// 칼에 막혀 멈춰 누르고, 밀쳐지면 그 자세로 움찔(보스 반응)만 한다. 휘청임 몽타주(ParryRecoil)는 머리를 옆으로 3.5m 보내
	// 반격 일섬이 허공을 치므로 쓰지 않는다. 루트 모션은 끄고 제자리에서 재생한다.
	JanyeolExecution.BossMotions = {
		MakeBossMotion(1.22f, 1.40f, 0.12f, 0.70f)
	};
	// 힘겨루기: 맞물리는 순간(2.00) Cut2 하드컷과 함께 입 앞으로 받쳐 서고, 누르는 턱을 따라 밀렸다가(구간 65%)
	//   끝에 되밀어 낸다. 맞물림 직후의 연속 갈림·굉음 사운드 베드 위에 듬성듬성한 금속 불똥 스파크를 얹는다.
	// 물어뜯기는 이 구간에서 입이 아주 빨리 움직여(0.05초에 약 1.5m) 멈춘 몽타주 흔들림은 작게 둔다.
	JanyeolExecution.Struggle.StartTime = 2.00f;
	JanyeolExecution.Struggle.EndTime = 3.40f;
	JanyeolExecution.Struggle.ContactBone = TEXT("mouth");
	JanyeolExecution.Struggle.ContactStandOff = 54.f;
	JanyeolExecution.Struggle.ApproachSeconds = 0.f;
	JanyeolExecution.Struggle.KnightPushback = 16.f;
	JanyeolExecution.Struggle.PushPeakProgress = 0.65f;
	JanyeolExecution.Struggle.PushEaseExponent = 1.6f;
	JanyeolExecution.Struggle.PushEndAmount = -0.25f;
	JanyeolExecution.Struggle.PushReturnEaseExponent = 2.0f;
	JanyeolExecution.Struggle.TrembleDistance = 4.5f;
	JanyeolExecution.Struggle.TrembleFrequency = 11.f;
	JanyeolExecution.Struggle.TrembleScaleStart = 0.75f;
	JanyeolExecution.Struggle.TrembleScalePeak = 1.3f;
	JanyeolExecution.Struggle.MontageStrain = 0.010f;
	JanyeolExecution.Struggle.SparkEffectScale = 0.50f;
	JanyeolExecution.Struggle.SparkVolume = 0.24f;
	JanyeolExecution.Struggle.SparkInterval = 0.34f;
	JanyeolExecution.Struggle.SparkIntervalEndScale = 0.65f;
	JanyeolExecution.Struggle.SparkIntervalJitter = 0.35f;
	JanyeolExecution.Struggle.SparkScaleJitter = 0.35f;
	JanyeolExecution.Struggle.SparkShake = 0.08f;
	// 타격: 강베기 2타(0.46·1.36, 칼날이 닿는 몸 표면에서) → 1.40 사선 가드 올리기 효과음 → 2.00 물어뜯기를 칼로 받는 순간(패링 섬광·충돌·힘겨루기 음향)
	//   → 3.40 밀쳐 내기 → 3.85 도약 정점 공중 체공 슬로모션(0.42배·0.55초) → 4.28 "/" 사선 막타가 턱에 박히는 순간 가장 큰 히트스톱·섬광·슬로모션.
	//   밀쳐 내는 순간 슬로모션을 넣으면 지상 도약 리듬이 끊어지므로, 정점 체공(3.85)에만 슬로모션을 걸어 도약의 체공감을 살린다.
	//   마지막 일격(4.28)은 0.35배로 0.55초 늦춰 잔열이 일어서기 시작하는 움직임이 슬로모션 안에서도 읽히게 하고, 섬광은 모래 배경 위로 번지지 않게 제어한다.
	JanyeolExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.07f, 0.65f, 0.16f, 0.52f, 0.12f, 0.14f, 1.45f, 0.75f, false, true),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.72f, 0.16f, 0.15f, 1.60f, 0.90f, false, true),
		MakeImpactEvent(1.40f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(2.00f, 0.10f, 0.60f, 0.15f, 0.48f, 0.14f, 0.14f, 1.45f, 0.95f, false, true),
		MakeImpactEvent(3.40f, 0.06f, 1.f, 0.f, 0.95f, 0.16f, 0.16f, 1.85f, 1.15f, false, true),
		MakeImpactEvent(3.85f, 0.f, 0.42f, 0.55f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(4.28f, 0.16f, 0.35f, 0.55f, 1.25f, 0.26f, 0.20f, 2.20f, 1.40f, false, true)
	};
	// 컷: 0.00 강베기 2타·물어뜯기 예비·가드 올리기(Cut1 연속 컷) → 2.00 힘겨루기 측면 미디엄(Cut2 하드컷)
	//   → 3.40 밀쳐 내기·도약 체공·"/" 사선 막타 로우앵글 미디엄(Cut3 하드컷) → 4.45 일어선 잔열 전신 와이드(Cut4 하드컷).
	JanyeolExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(42.f, 1.65f, 0.08f, -0.14f, 58.f, 0.35f, 0.30f, 0.3f, true, 0.65f, 0.05f)),
		MakeCut(2.00f, MakeDefaultShot(50.f, 1.55f, 0.08f, -0.10f, 56.f, 0.35f, 0.f, 0.3f, true, 0.55f, 0.08f)),
		MakeCut(3.40f, MakeDefaultShot(64.f, 1.75f, 0.12f, -0.04f, 56.f, 0.35f, 0.f, 0.3f, true, 0.45f, 0.06f)),
		MakeCut(4.45f, MakeDefaultShot(40.f, 2.30f, 0.30f, -0.02f, 56.f, 0.35f, 0.f, 0.4f, true, 0.26f, -0.06f))
	};
	// 보스 반응: 두 강베기에 움찔·신음, 밀쳐지는 순간 멈춘 물어뜯기 자세 그대로 아주 짧게 움찔·신음(곧바로 들어오는 반격 일섬 전에
	// 턱이 제자리로 돌아오게), 반격 일섬이 턱에 박히는 순간 머리 위에 멈춘 목·머리를 뒤·위로 쳐 젖힌다.
	// 서 있는 잔열의 정면 피격 애니(behit_back)는 상체를 크게 일으켜(세기 0.45에 머리가 약 2.6m 솟는다) 강베기는 약하게 둬서
	// 근접 컷에서 머리가 화면 밖으로 나가지 않게 하고, 마지막 일격만 크게 일어서게 둔다.
	JanyeolExecution.BossPhysicsBone = TEXT("neck_02");
	JanyeolExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.20f, 0.55f),
		MakeBossReaction(1.36f, 0.28f, 0.65f),
		MakeBossReaction(3.40f, 0.10f, 0.25f),
		MakeBossReaction(4.28f, 0.85f, 0.90f, true, 950.f, 0.35f, 0.80f, 0.75f)
	};
	// 여운: 먼 측면(78°, 거리 1250cm·높이 320cm)에서 크레인 업(+300cm)으로 올라가며 웅크리는 잔열 전신과 나이트를 내려다본다.
	JanyeolExecution.FinaleSeconds = 2.4f;
	JanyeolExecution.FinaleShot = MakeDefaultShot(26.f, 2.0f, 0.1f, 0.25f, 54.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanyeolExecution.FinaleSlowMotionDilation = 0.6f;
	JanyeolExecution.FinaleSlowMotionSeconds = 0.5f;

	// 잔향 처형(잔열과 같은 4컷 + 여운): 수면 2연속 강베기(Heavy_2 → Heavy_3, Cut1 연속 컷) → 초근접 호흡 차지(Charge_Loop, Cut2 측면 미디엄 하드컷)
	//   → 최후 공명 발도 일섬(Charge_Release, Cut3 로우앵글 미디엄 하드컷) → 일섬 직후 와이드(Cut4 하드컷) → 여운(Finale).
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 잔향 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Janhyang_CutN").
	// 첫 컷은 플레이어 카메라에서 바로 끊고 들어가 수면 로우앵글 돌리 줌으로 나이트를 등장시킨 뒤 두 강베기를 끊지 않고 따라간다.
	JanhyangExecution.ExecutionSpotBone = TEXT("head");
	JanhyangExecution.Duration = 4.75f;
	JanhyangExecution.ImpactDelay = 3.28f;
	JanhyangExecution.MontagePlayRate = 0.76f;
	JanhyangExecution.HitStop = 0.16f;
	JanhyangExecution.SlowMotionDilation = 0.35f;
	JanhyangExecution.SlowMotionSeconds = 0.55f;
	JanhyangExecution.ShakeIntensity = 1.25f;
	JanhyangExecution.FlashAlpha = 0.26f;
	JanhyangExecution.FlashDuration = 0.20f;
	// 차지(Charge_Loop)로 0.84초 숨을 고른 뒤 발도한다. 발도 몽타주의 베기 판정(0.55초)이 0.76배속에서 0.72초 뒤라 막타는 3.28.
	JanhyangExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.72f, 0.85f),
		MakeMotionStep(2.56f, 0.76f)
	};
	// 타격: 강베기 2타(0.46·1.36, 칼날이 닿는 몸 표면에서) → 1.86 차지 기합(슬로모션 없음. 밝은 수면에서는 등 뒤 불꽃이 Cut2 발치를 하얗게 덮어
	//   BP에서 이펙트는 빼고 소리·약한 흔들림만 둔다) → 3.28 발도 일섬이 머리에 박히는 순간
	//   잔열 막타와 같은 히트스톱(0.16)·슬로모션(0.35배·0.55초). 예전 0.2배·0.74초 정지와 수면 충격 고리(SlamRing)는 근접 컷 화면을 하얗게 덮었다.
	JanhyangExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.07f, 0.65f, 0.16f, 0.52f, 0.12f, 0.13f, 1.45f, 0.75f, false, true),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.72f, 0.16f, 0.15f, 1.60f, 0.90f, false, true),
		MakeImpactEvent(1.86f, 0.f, 1.f, 0.f, 0.26f, 0.f, 0.10f, 0.60f, 1.f, true, false),
		MakeImpactEvent(3.28f, 0.16f, 0.35f, 0.55f, 1.25f, 0.26f, 0.20f, 2.20f, 1.40f, false, true)
	};
	// 컷: 0.00 강베기 2타(Cut1 연속 컷) → 1.72 차지 측면 미디엄(Cut2) → 2.56 발도 일섬 로우앵글 미디엄(Cut3) → 3.45 일섬 직후 와이드(Cut4).
	JanhyangExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-24.f, 1.55f, -0.05f, -0.1f, 44.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.20f)),
		MakeCut(1.72f, MakeDefaultShot(-62.f, 1.3f, 0.1f, -0.08f, 50.f, 0.2f, 0.f, 0.3f, true, 0.60f, 0.08f)),
		MakeCut(2.56f, MakeDefaultShot(-80.f, 1.4f, 0.05f, -0.05f, 54.f, 0.25f, 0.f, 0.3f, true, 0.45f, 0.06f)),
		MakeCut(3.45f, MakeDefaultShot(-45.f, 2.2f, 0.4f, -0.05f, 56.f, 0.35f, 0.f, 0.4f, true, 0.26f, -0.06f))
	};
	// 보스 반응: 두 강베기에 움찔·비명, 발도 일섬에는 목·머리를 옆으로 쳐 날려 꺾는다(목 바디가 하나라 neck_01부터).
	JanhyangExecution.BossPhysicsBone = TEXT("neck_01");
	JanhyangExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.45f, 0.55f),
		MakeBossReaction(1.36f, 0.60f, 0.65f),
		MakeBossReaction(3.28f, 0.85f, 0.90f, true, 900.f, 0.15f, 0.80f, 0.75f)
	};
	// 여운: 몸부림치는 잔향은 컷 쪽(Yaw 음수)으로 날개·꼬리를 휘두르며 다가와 그쪽 카메라를 가린다.
	//   여운만 반대쪽(Yaw 양수) 높은 자리에서 내려다봐 멀어져 가는 몸부림을 나이트와 함께 담는다(구도는 "Exec_Janhyang_Finale").
	JanhyangExecution.FinaleSeconds = 2.4f;
	JanhyangExecution.FinaleShot = MakeDefaultShot(24.f, 2.0f, 0.1f, 0.2f, 56.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanhyangExecution.FinaleSlowMotionDilation = 0.6f;
	JanhyangExecution.FinaleSlowMotionSeconds = 0.5f;

	// 흑관 처형(잔열과 같은 4컷 + 여운): 외갑 강베기 2타(Heavy_2 → Heavy_3, Cut1 연속 컷) → 초근접 과부하 기합(Charge_Loop, Cut2 측면 미디엄 하드컷)
	//   → 최후 대지 분쇄 스매시(HeavySmash, Cut3 로우앵글 미디엄 하드컷) → 스매시 직후 전신 와이드(Cut4 하드컷) → 여운(Finale).
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 흑관 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Heukgwan_CutN").
	// 양수 쪽에서는 강베기에 움찔하는 앞발·발톱이 카메라와 나이트 사이를 가렸다.
	HeukgwanExecution.ExecutionSpotBone = TEXT("head");
	HeukgwanExecution.Duration = 4.92f;
	HeukgwanExecution.ImpactDelay = 3.45f;
	HeukgwanExecution.MontagePlayRate = 0.72f;
	HeukgwanExecution.HitStop = 0.16f;
	HeukgwanExecution.SlowMotionDilation = 0.35f;
	HeukgwanExecution.SlowMotionSeconds = 0.55f;
	HeukgwanExecution.ShakeIntensity = 1.35f;
	HeukgwanExecution.FlashAlpha = 0.26f;
	HeukgwanExecution.FlashDuration = 0.20f;
	// 강베기 2타는 잔열·잔향과 같은 리듬(0.86에 Heavy_3). 차지로 0.84초 기를 모은 뒤 스매시한다.
	// 스매시 몽타주의 땅 충격(0.64초)이 0.72배속에서 0.89초 뒤라 막타는 3.45.
	HeukgwanExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.92f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.72f, 0.85f),
		MakeMotionStep(2.56f, 0.72f)
	};
	// 타격: 강베기 2타(0.47·1.36, 칼날이 닿는 외갑 표면에서) → 1.86 과부하 기합(나이트 등 뒤, 슬로모션 없음) → 3.45 스매시가 머리에 박히는 순간
	//   잔열 막타와 같은 히트스톱(0.16)·슬로모션(0.35배·0.55초). 예전 0.2배·0.76초 정지는 너무 길었다.
	HeukgwanExecution.Impacts = {
		MakeImpactEvent(0.47f, 0.08f, 0.62f, 0.16f, 0.65f, 0.14f, 0.14f, 1.55f, 0.75f, false, true),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.75f, 0.16f, 0.15f, 1.60f, 0.90f, false, true),
		MakeImpactEvent(1.86f, 0.f, 1.f, 0.f, 0.30f, 0.f, 0.10f, 0.90f, 1.f, true, false),
		MakeImpactEvent(3.45f, 0.16f, 0.35f, 0.55f, 1.35f, 0.26f, 0.20f, 2.20f, 1.40f, false, true)
	};
	// 컷: 0.00 강베기 2타(Cut1 연속 컷) → 1.72 기합 측면 미디엄(Cut2) → 2.56 스매시 로우앵글 미디엄(Cut3) → 3.62 스매시 직후 전신 와이드(Cut4).
	HeukgwanExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-40.f, 2.15f, -0.22f, -0.42f, 56.f, 0.25f, 0.22f, 0.3f, true, 0.50f, 0.05f)),
		MakeCut(1.72f, MakeDefaultShot(-62.f, 1.5f, -0.30f, -0.45f, 50.f, 0.25f, 0.f, 0.3f, true, 0.60f, 0.08f)),
		MakeCut(2.56f, MakeDefaultShot(-70.f, 1.75f, -0.20f, -0.40f, 56.f, 0.25f, 0.f, 0.3f, true, 0.45f, 0.06f)),
		MakeCut(3.62f, MakeDefaultShot(-45.f, 2.55f, 0.1f, -0.35f, 58.f, 0.35f, 0.f, 0.4f, true, 0.24f, -0.06f))
	};
	// 보스 반응: 외갑 강베기에 움찔·신음, 대지 분쇄 스매시에는 목·머리를 바닥으로 내리찍는다(사망 래그돌과 같은 neck_02 사슬).
	HeukgwanExecution.BossPhysicsBone = TEXT("neck_02");
	HeukgwanExecution.BossReactions = {
		MakeBossReaction(0.47f, 0.55f, 0.65f),
		MakeBossReaction(1.36f, 0.60f, 0.65f),
		MakeBossReaction(3.45f, 0.85f, 0.90f, true, 1000.f, -0.70f, 0.80f, 0.75f)
	};
	// 여운: 큰 몸이 무너지는 데 시간이 걸려 조금 길게, 시야각을 넓혀 날개까지 담는다.
	//   여운만 반대쪽(Yaw 양수)에서 잡는다. 컷 쪽(음수)에서는 무너진 머리·앞발 뒤로 나이트가 화면 구석에 가려졌다.
	HeukgwanExecution.FinaleSeconds = 2.6f;
	HeukgwanExecution.FinaleShot = MakeDefaultShot(22.f, 2.2f, 0.1f, 0.35f, 60.f, 0.5f, 0.f, 1.2f, true, 0.f, 0.05f);
	HeukgwanExecution.FinaleSlowMotionDilation = 0.6f;
	HeukgwanExecution.FinaleSlowMotionSeconds = 0.5f;

	// 기본 처형 프로필(새 보스·예외 보스용 2컷).
	DefaultExecution.Duration = 2.2f;
	DefaultExecution.ImpactDelay = 0.85f;
	DefaultExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-55.f, 1.6f, 0.15f, 0.f, 54.f, 0.25f, 0.2f, 0.3f, true, 0.45f, 0.12f)),
		MakeCut(0.8f, MakeDefaultShot(45.f, 1.25f, 0.1f, 0.f, 46.f, 0.25f, 0.f, 0.4f, true, 0.5f, 0.1f))
	};
	DefaultExecution.FinaleSeconds = 2.0f;
	DefaultExecution.FinaleShot = MakeDefaultShot(30.f, 2.0f, 0.1f, 0.2f, 56.f, 0.5f, 0.f, 1.0f, true, 0.f, 0.05f);
}

void UknightFinalUltimateExecutionComponent::BeginPlay()
{
	Super::BeginPlay();
	if (auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
	{
		Raid->OnUltimateInteractionRequested.AddUniqueDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = GetWorld()->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidPhaseChanged);
		SetComponentTickEnabled(true);
	}
}

void UknightFinalUltimateExecutionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelSequence(TEXT("end play"));
	HideRangeMarker();
	if (auto* World = GetWorld())
	{
		if (auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>())
			Raid->OnUltimateInteractionRequested.RemoveDynamic(this, &ThisClass::HandleInteractionRequested);
		if (auto* State = World->GetGameState<AknightRaidGameState>())
			State->OnRaidPhaseChanged.RemoveDynamic(this, &ThisClass::HandleRaidPhaseChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void UknightFinalUltimateExecutionComponent::HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase)
{
	if (NewPhase == EknightRaidPhase::Success || NewPhase == EknightRaidPhase::Failed || NewPhase == EknightRaidPhase::Returning)
	{
		CancelSequence(TEXT("raid ended"));
		HideRangeMarker();
	}
}

void UknightFinalUltimateExecutionComponent::HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round,
	EknightUltimateInteraction Interaction, FGuid RequestId)
{
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled() || !Monster || !RequestId.IsValid() || IsSequenceActive()) return;

	HideRangeMarker();
	SequenceRequestId = RequestId;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: approved request %s round=%d kind=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Interaction));
	if (Interaction == EknightUltimateInteraction::CoreStab)
		StartCoreStabSequence(*Monster, *Player, Round);
	else if (Interaction == EknightUltimateInteraction::Execution)
		StartExecutionSequence(*Monster, *Player);
}

void UknightFinalUltimateExecutionComponent::HideRangeMarker()
{
	if (!bRangeMarkerVisible) return;
	bRangeMarkerVisible = false;
	MarkerKind = EknightUltimateInteraction::None;
	if (RangeLines) RangeLines->Flush();
	if (RangeEffect) RangeEffect->DeactivateImmediate();
}

void UknightFinalUltimateExecutionComponent::UpdateRangeMarker(APawn* Player)
{
	auto* World = GetWorld();
	const auto* Raid = World->GetAuthGameMode<AknightRaidGameMode>();
	const auto* Monster = Raid ? Raid->GetUltimateBoss() : nullptr;
	auto Kind = Monster ? Raid->GetAvailableUltimateInteraction(Player) : EknightUltimateInteraction::None;
	// 처형 자리가 있는 보스는 자리 밖에 있어도 처형 대기 동안 그 자리를 바닥에 보여 준다(F는 그 원 안에서만).
	FVector SpotLocation = FVector::ZeroVector;
	float SpotRadius = 0.f;
	const bool bSpot = Monster && Raid->IsUltimateExecutionOffered() && GetExecutionSpot(*Monster, *Player, SpotLocation, SpotRadius);
	if (bSpot)
	{
		Kind = EknightUltimateInteraction::Execution;
	}
	if (Kind == EknightUltimateInteraction::None)
	{
		HideRangeMarker();
		return;
	}

	const FVector Center = bSpot ? SpotLocation - FVector::UpVector * Player->GetSimpleCollisionHalfHeight()
		: Monster->GetActorLocation() - FVector::UpVector * Monster->GetSimpleCollisionHalfHeight();
	const bool bNewMarker = Kind != MarkerKind;
	if (!bNewMarker && Center.Equals(MarkerCenter, 8.)) return;
	if (bNewMarker) HideRangeMarker();
	MarkerCenter = Center;
	MarkerKind = Kind;
	bRangeMarkerVisible = true;
	const float Radius = bSpot ? SpotRadius : Raid->GetUltimateInteractionRadius(Kind);
	FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(KnightUltimateMarker), false, Monster);
	GroundQuery.AddIgnoredActor(Player);
	const FCollisionObjectQueryParams GroundObjects(ECC_WorldStatic);
	const auto TraceGround = [World, &GroundObjects, &GroundQuery](const FVector& Point, FVector& OutGround)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Point + FVector(0, 0, 300), Point - FVector(0, 0, 950),
			GroundObjects, GroundQuery)) return false;
		OutGround = Hit.ImpactPoint + FVector(0, 0, 4);
		return true;
	};

	if (auto* Effect = Kind == EknightUltimateInteraction::CoreStab ? CoreStabMarkerEffect.Get() : ExecutionMarkerEffect.Get())
	{
		if (!RangeEffect)
		{
			RangeEffect = NewObject<UNiagaraComponent>(GetOwner());
			RangeEffect->SetAutoActivate(false);
			RangeEffect->RegisterComponent();
		}
		FVector Ground = Center;
		TraceGround(Center, Ground);
		RangeEffect->SetWorldLocation(Ground);
		RangeEffect->SetWorldScale3D(FVector(MarkerEffectScale));
		if (bNewMarker)
		{
			RangeEffect->SetAsset(Effect);
			RangeEffect->SetVariableFloat(TEXT("User.Radius"), Radius);
			RangeEffect->Activate(true);
		}
		return;
	}

	if (!RangeLines)
	{
		RangeLines = NewObject<ULineBatchComponent>(GetOwner());
		RangeLines->RegisterComponent();
	}
	RangeLines->Flush();
	constexpr int32 Segments = 48;
	TArray<FBatchedLine, TInlineAllocator<Segments>> Lines;
	FVector Previous;
	bool bPreviousOnGround = false;
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, 2.f * PI * Index / Segments);
		FVector Contact;
		const bool bOnGround = TraceGround(Center + FVector(Cos * Radius, Sin * Radius, 0), Contact);
		if (bPreviousOnGround && bOnGround)
			Lines.Emplace(Previous, Contact, FLinearColor(.82f, .45f, .17f), -1.f, 3.f, SDPG_World);
		bPreviousOnGround = bOnGround;
		if (bOnGround) Previous = Contact;
	}
	RangeLines->DrawLines(Lines);
}

void UknightFinalUltimateExecutionComponent::StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightUltimateInteraction::CoreStab;
	SequenceStabRound = Round;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Reset();
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + CoreStabDuration;

	if (!bCoreStabKeepsPlayerAttack)
	{
		if (ACharacter* const Character = Cast<ACharacter>(&Player))
		{
			if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
			}
		}
		EnsureWeaponInHand(Player);
		AlignPlayerToStrikeSurface(Monster, Player, true);
	}
	ApplyPlayerProtection(true, true);
	// 휘두른 공격을 그대로 보여 줄 때는 몽타주를 바꾸지 않는다(카메라·슬로모션·충격만).
	if (!bCoreStabKeepsPlayerAttack)
	{
		PlayMontageSafe(Player, SelectStanceMontage(Player, CoreStabMontage, CoreStabMontage1H), CoreStabMontagePlayRate);
	}

	if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
	{
		// 슬로모션 중 카메라가 먼저 꺼지지 않게 여유 시간을 주고 FinishCoreStabSequence에서 정확히 종료한다.
		UltimateCamera->PlayExternalShot(&Monster, CoreStabShot, CoreStabDuration + 2.f, TEXT("CoreStab"));
	}

	const float ImpactDelay = FMath::Clamp(CoreStabImpactDelay, 0.f, FMath::Max(0.f, CoreStabDuration - 0.05f));
	const bool bHasImpact = CoreStabHitStop > 0.f || CoreStabShake > 0.f || CoreStabFlashAlpha > 0.f
		|| CoreStabSlowMotionSeconds > 0.f || CoreStabImpactEffect != nullptr || CoreStabImpactSound != nullptr;
	if (bHasImpact)
	{
		if (ImpactDelay > 0.f)
		{
			World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
		}
		else
		{
			HandleSequenceImpact();
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, CoreStabDuration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: core stab start on %s (round %d, %.2fs)"), *Monster.GetName(), Round, CoreStabDuration);
}

void UknightFinalUltimateExecutionComponent::StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	FName ProfileName = NAME_None;
	const FknightFinalExecutionProfile& Profile = SelectExecutionProfile(Monster, ProfileName);

	SequenceBoss = &Monster;
	SequencePlayer = &Player;
	SequenceMode = EknightUltimateInteraction::Execution;
	SequenceStabRound = 0;
	ActiveExecutionProfile = &Profile;
	ActiveExecutionProfileName = ProfileName;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Init(false, Profile.Impacts.Num());
	TriggeredBossReactionFlags.Init(false, Profile.BossReactions.Num());
	StopBossPhysicsKick();
	ReleaseMontageHolds(false);
	SequenceStartTime = World->GetTimeSeconds();
	SequenceEndTime = SequenceStartTime + Profile.Duration;

	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	EnsureWeaponInHand(Player);
	AlignPlayerToStrikeSurface(Monster, Player, false);
	ApplyPlayerProtection(true, true);
	if (Profile.MotionSteps.IsEmpty())
	{
		PlayMontageSafe(Player, SelectStanceMontage(Player, Profile.Montage2H, Profile.Montage1H), Profile.MontagePlayRate);
	}
	AdvanceExecutionTimeline(0.0);

	if (Profile.Impacts.IsEmpty())
	{
		const float ImpactDelay = FMath::Clamp(Profile.ImpactDelay, 0.f, FMath::Max(0.f, Profile.Duration - 0.05f));
		const bool bHasImpact = Profile.HitStop > 0.f || Profile.ShakeIntensity > 0.f || Profile.FlashAlpha > 0.f
			|| Profile.SlowMotionSeconds > 0.f || Profile.ImpactEffect != nullptr || Profile.ImpactSound != nullptr;
		if (bHasImpact)
		{
			if (ImpactDelay > 0.f)
			{
				World->GetTimerManager().SetTimer(ImpactTimer, this, &ThisClass::HandleSequenceImpact, ImpactDelay, false);
			}
			else
			{
				HandleSequenceImpact();
			}
		}
	}
	World->GetTimerManager().SetTimer(SequenceTimer, this, &ThisClass::FinishSequence, Profile.Duration, false);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution start on %s [profile %s, %d steps, %d boss motions, %d impacts, %d cuts, struggle %.2f~%.2fs, %.2fs]"),
		*Monster.GetName(), *ProfileName.ToString(), Profile.MotionSteps.Num(), Profile.BossMotions.Num(), Profile.Impacts.Num(), Profile.Cuts.Num(),
		Profile.Struggle.StartTime, Profile.Struggle.EndTime, Profile.Duration);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionTimeline(double Elapsed)
{
	// 몽타주를 먼저 바꾼 뒤 힘겨루기 자리·흔들림을 정하고, 멈춘 몽타주를 그 흔들림에 맞춰 붙잡는다.
	AdvanceExecutionMotion(Elapsed);
	AdvanceBossMotions(Elapsed);
	AdvanceStruggle(Elapsed);
	UpdateMontageHolds();
	AdvanceExecutionImpacts(Elapsed);
	AdvanceBossReactions(Elapsed);
	AdvanceExecutionCut(Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceBossMotions(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->BossMotions.IsEmpty())
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anim)
	{
		return;
	}
	const TArray<FknightExecutionBossMotion>& Motions = ActiveExecutionProfile->BossMotions;
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Motions.Num(); ++Index)
	{
		if (Motions[Index].StartTime <= Elapsed + 0.001 && Motions[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Motions[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE || BestIndex == ActiveBossMotionIndex)
	{
		return;
	}
	ActiveBossMotionIndex = BestIndex;
	const FknightExecutionBossMotion& Motion = Motions[BestIndex];
	bBossMotionHolding = false;
	BossHoldPosition = -1.f;
	ActiveBossMontage.Reset();
	if (!Motion.Montage)
	{
		return;
	}
	const float Length = Motion.Montage->GetPlayLength();
	if (Anim->Montage_Play(Motion.Montage, Motion.PlayRate, EMontagePlayReturnType::MontageLength, FMath::Clamp(Motion.StartPosition, 0.f, Length)) <= 0.f)
	{
		UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: boss motion %d (%s) did not play on %s"),
			BestIndex + 1, *GetNameSafe(Motion.Montage), *Monster->GetName());
		return;
	}
	if (Motion.bDisableRootMotion)
	{
		if (FAnimMontageInstance* const Instance = Anim->GetActiveInstanceForMontage(Motion.Montage))
		{
			Instance->PushDisableRootMotion();
		}
	}
	ActiveBossMontage = Motion.Montage.Get();
	BossHoldPosition = Motion.HoldAtPosition >= 0.f ? FMath::Min(Motion.HoldAtPosition, FMath::Max(0.f, Length - 0.05f)) : -1.f;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss motion %d/%d (%s, rate=%.2f from %.2fs, hold %.2fs, t=%.2fs)"),
		BestIndex + 1, Motions.Num(), *Motion.Montage->GetName(), Motion.PlayRate, Motion.StartPosition, BossHoldPosition, Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceStruggle(double Elapsed)
{
	StrugglePress = 0.f;
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || bStruggleFinished)
	{
		return;
	}
	const FknightExecutionStruggle& Struggle = ActiveExecutionProfile->Struggle;
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	UWorld* const World = GetWorld();
	if (Struggle.EndTime <= Struggle.StartTime || !Player || !Monster || !World)
	{
		return;
	}
	const float Time = static_cast<float>(Elapsed);
	const USkeletalMeshComponent* const BossMesh = Monster->GetMesh();
	const bool bHasContact = BossMesh && !Struggle.ContactBone.IsNone() && BossMesh->DoesSocketExist(Struggle.ContactBone);
	const bool bMoveStand = bHasContact && Struggle.ContactStandOff > 0.f;

	// 맞물릴 자리: 보스 부위(입 등) 앞 ContactStandOff. 나이트가 있던 쪽에서 그 부위로 받쳐 서서(거리만 맞춰) 옮기는 거리를 줄인다.
	// 이 방향은 받쳐 서기 시작(또는 맞물리는 순간)에 한 번 정한다.
	const auto ResolveOutward = [&]()
	{
		FVector Outward = bHasContact ? (Player->GetActorLocation() - BossMesh->GetSocketLocation(Struggle.ContactBone)).GetSafeNormal2D() : FVector::ZeroVector;
		if (Outward.IsNearlyZero() && bHasStrikeSurface)
		{
			Outward = (StrikeStandLocation - StrikeSurfacePoint).GetSafeNormal2D();
		}
		if (Outward.IsNearlyZero())
		{
			Outward = (Player->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
		}
		return Outward.IsNearlyZero() ? -Player->GetActorForwardVector().GetSafeNormal2D() : Outward;
	};
	const auto ResolveStand = [&]()
	{
		return ResolveGroundedStand(*Monster, *Player, BossMesh->GetSocketLocation(Struggle.ContactBone), StruggleOutward,
			Struggle.ContactStandOff, Player->GetActorLocation().Z);
	};

	if (Time < Struggle.StartTime)
	{
		// 공격이 다가오는 동안 그 부위 앞으로 받쳐 선다.
		const float ApproachStart = Struggle.StartTime - Struggle.ApproachSeconds;
		if (!bMoveStand || Time < ApproachStart)
		{
			return;
		}
		if (!bStruggleApproaching)
		{
			bStruggleApproaching = true;
			StruggleApproachFrom = Player->GetActorLocation();
			StruggleOutward = ResolveOutward();
		}
		const float Alpha = Struggle.ApproachSeconds > 0.f ? FMath::SmoothStep(0.f, 1.f, (Time - ApproachStart) / Struggle.ApproachSeconds) : 1.f;
		Player->SetActorLocation(FMath::Lerp(StruggleApproachFrom, ResolveStand(), Alpha), false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}

	if (!bStruggleAnchored)
	{
		// 맞물리는 순간: 힘겨루기 하드컷(Cut2)과 함께 접점 앞 기준 자리로 바로 맞춘다.
		bStruggleAnchored = true;
		const FVector Before = Player->GetActorLocation();
		if (StruggleOutward.IsNearlyZero())
		{
			StruggleOutward = ResolveOutward();
		}
		StruggleAnchor = bMoveStand ? ResolveStand() : Before;
		Player->SetActorLocation(StruggleAnchor, false, nullptr, ETeleportType::TeleportPhysics);
		if (bHasContact)
		{
			const FVector ToContact = (BossMesh->GetSocketLocation(Struggle.ContactBone) - StruggleAnchor).GetSafeNormal2D();
			if (!ToContact.IsNearlyZero())
			{
				Player->SetActorRotation(FRotator(0.f, ToContact.Rotation().Yaw, 0.f));
			}
		}
		NextStruggleSparkTime = World->GetTimeSeconds() + FMath::Max(Struggle.SparkInterval, 0.05f);
		FVector Blade = FVector::ZeroVector;
		const bool bBlade = GetBladeContactPoint(Blade);
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: struggle lock (%s %.0fcm from knight, moved %.0fcm, blade contact %s, t=%.2fs)"),
			*Struggle.ContactBone.ToString(), bHasContact ? FVector::Dist2D(BossMesh->GetSocketLocation(Struggle.ContactBone), StruggleAnchor) : -1.f,
			FVector::Dist2D(Before, StruggleAnchor), bBlade ? *Blade.ToCompactString() : TEXT("-"), Time);
	}

	if (Time >= Struggle.EndTime)
	{
		// 밀쳐 내는 순간. 다음 스텝·보스 몽타주가 같은 틱에 멈춤을 풀고 이어받는다.
		bStruggleFinished = true;
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: struggle break (t=%.2fs)"), Time);
		return;
	}

	// PushPeakProgress까지는 보스 힘에 점점 깊게 밀리며 떨림이 커지고, 그 뒤 역전해 되밀어 내며 EndTime의 밀쳐 내기로 이어진다.
	// 매 프레임 보스 접점(입)의 실시간 위치를 따라가므로 몽타주 변형 중에도 칼날과 턱 사이에 틈이 벌어지지 않는다.
	const float Progress = FMath::Clamp((Time - Struggle.StartTime) / (Struggle.EndTime - Struggle.StartTime), 0.f, 1.f);
	const float PeakProgress = FMath::Clamp(Struggle.PushPeakProgress, 0.05f, 0.95f);
	const float Push = Progress < PeakProgress
		? FMath::InterpEaseOut(0.f, 1.f, Progress / PeakProgress, FMath::Max(Struggle.PushEaseExponent, 1.f))
		: FMath::Lerp(1.f, Struggle.PushEndAmount, FMath::InterpEaseIn(0.f, 1.f, (Progress - PeakProgress) / (1.f - PeakProgress),
			FMath::Max(Struggle.PushReturnEaseExponent, 1.f)));
	const float TrembleScale = FMath::Lerp(Struggle.TrembleScaleStart, Struggle.TrembleScalePeak, FMath::Clamp(Push, 0.f, 1.f));
	const float Tremble = FMath::Sin(2.f * UE_PI * Struggle.TrembleFrequency * (Time - Struggle.StartTime)) * TrembleScale;
	StrugglePress = Push + Struggle.MontageTremble * Tremble;
	FVector BaseStand = StruggleAnchor;
	if (bMoveStand && bHasContact)
	{
		const FVector LiveContact = BossMesh->GetSocketLocation(Struggle.ContactBone);
		BaseStand = FVector(LiveContact.X, LiveContact.Y, StruggleAnchor.Z) + StruggleOutward * Struggle.ContactStandOff;
		const FVector ToLiveContact = (LiveContact - BaseStand).GetSafeNormal2D();
		if (!ToLiveContact.IsNearlyZero())
		{
			Player->SetActorRotation(FRotator(0.f, ToLiveContact.Rotation().Yaw, 0.f));
		}
	}
	const float Offset = Struggle.KnightPushback * Push + Struggle.TrembleDistance * Tremble;
	const FVector TargetStand = BaseStand + StruggleOutward * Offset;
	Player->SetActorLocation(TargetStand, false, nullptr, ETeleportType::TeleportPhysics);

	if (World->GetTimeSeconds() >= NextStruggleSparkTime)
	{
		// 구간 끝으로 갈수록 불꽃 간격을 좁혀 밀쳐 내기 직전 긴장을 끌어올리고, 간격·크기를 조금씩 흔들어 일정한 박자의 섬광처럼 보이지 않게 한다.
		const float BaseInterval = FMath::Lerp(Struggle.SparkInterval, Struggle.SparkInterval * Struggle.SparkIntervalEndScale, Progress);
		const float IntervalJitter = FMath::Clamp(Struggle.SparkIntervalJitter, 0.f, 0.9f);
		const float DynamicInterval = FMath::Max(BaseInterval * FMath::FRandRange(1.f - IntervalJitter, 1.f + IntervalJitter), 0.05f);
		NextStruggleSparkTime = World->GetTimeSeconds() + DynamicInterval;
		const float ScaleJitter = FMath::Clamp(Struggle.SparkScaleJitter, 0.f, 0.9f);
		const float SparkScale = Struggle.SparkEffectScale * FMath::FRandRange(1.f - ScaleJitter, 1.f + ScaleJitter);
		FVector SparkLocation = FVector::ZeroVector;
		if (GetBladeContactPoint(SparkLocation))
		{
			if (Struggle.SparkEffect)
			{
				if (UNiagaraComponent* const Spark = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Struggle.SparkEffect, SparkLocation,
					StruggleOutward.Rotation(), FVector(SparkScale), true, true))
				{
					// 루핑 이펙트가 남지 않게 잠시 뒤 끈다.
					TWeakObjectPtr<UNiagaraComponent> WeakSpark(Spark);
					FTimerHandle CleanupTimer;
					World->GetTimerManager().SetTimer(CleanupTimer, FTimerDelegate::CreateLambda([WeakSpark]()
					{
						if (UNiagaraComponent* const LiveSpark = WeakSpark.Get())
						{
							LiveSpark->Deactivate();
							LiveSpark->SetAutoDestroy(true);
						}
					}), 1.0f, false);
				}
			}
			if (Struggle.SparkSound && Struggle.SparkVolume > 0.f)
			{
				UGameplayStatics::PlaySoundAtLocation(this, Struggle.SparkSound, SparkLocation, Struggle.SparkVolume);
			}
		}
		if (Struggle.SparkShake > 0.f)
		{
			if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
			{
				if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
				{
					CameraManager->PlayHeavyImpactShake(Struggle.SparkShake);
				}
			}
		}
	}
}

void UknightFinalUltimateExecutionComponent::UpdateMontageHolds()
{
	const float Strain = ActiveExecutionProfile ? ActiveExecutionProfile->Struggle.MontageStrain * StrugglePress : 0.f;
	const double Elapsed = GetWorld() ? GetWorld()->GetTimeSeconds() - SequenceStartTime : 0.0;
	const auto Hold = [Strain, Elapsed](USkeletalMeshComponent* Mesh, UAnimMontage* Montage, float HoldPosition, bool& bHolding)
	{
		UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
		FAnimMontageInstance* const Instance = Anim && Montage && HoldPosition >= 0.f ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
		if (!Instance || !Instance->IsActive())
		{
			return;
		}
		if (!bHolding && Instance->GetPosition() < HoldPosition)
		{
			return;
		}
		if (!bHolding)
		{
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: hold %s at %.2fs (t=%.2fs)"), *Montage->GetName(), HoldPosition, Elapsed);
		}
		bHolding = true;
		Instance->SetPlayRate(0.f);
		Instance->SetPosition(FMath::Clamp(HoldPosition + Strain, 0.f, FMath::Max(0.f, Montage->GetPlayLength() - 0.02f)));
	};
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	Hold(Character ? Character->GetMesh() : nullptr, ActiveMotionMontage.Get(), MotionHoldPosition, bMotionHolding);
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	Hold(Monster ? Monster->GetMesh() : nullptr, ActiveBossMontage.Get(), BossHoldPosition, bBossMotionHolding);
}

void UknightFinalUltimateExecutionComponent::ReleaseMontageHolds(bool bStopMontages)
{
	const auto Release = [bStopMontages](USkeletalMeshComponent* Mesh, UAnimMontage* Montage, bool bHolding)
	{
		UAnimInstance* const Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (!Anim || !Montage || !bHolding || !Anim->Montage_IsPlaying(Montage))
		{
			return;
		}
		if (bStopMontages)
		{
			Anim->Montage_Stop(0.25f, Montage);
		}
		else
		{
			Anim->Montage_SetPlayRate(Montage, 1.f);
		}
	};
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	Release(Character ? Character->GetMesh() : nullptr, ActiveMotionMontage.Get(), bMotionHolding);
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	Release(Monster ? Monster->GetMesh() : nullptr, ActiveBossMontage.Get(), bBossMotionHolding);

	ActiveBossMotionIndex = INDEX_NONE;
	ActiveMotionMontage.Reset();
	ActiveBossMontage.Reset();
	MotionHoldPosition = -1.f;
	BossHoldPosition = -1.f;
	bMotionHolding = false;
	bBossMotionHolding = false;
	StrugglePress = 0.f;
	StruggleAnchor = FVector::ZeroVector;
	StruggleOutward = FVector::ZeroVector;
	StruggleApproachFrom = FVector::ZeroVector;
	bStruggleApproaching = false;
	bStruggleAnchored = false;
	bStruggleFinished = false;
	NextStruggleSparkTime = 0.0;
}

bool UknightFinalUltimateExecutionComponent::GetBladeContactPoint(FVector& OutPoint) const
{
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	if (!Character)
	{
		return false;
	}
	// 칼 메시(태그 Weapon)의 날 양 끝 소켓 가운데. 소켓이 없으면 메시 바운드 가운데.
	static const FName WeaponComponentTag(TEXT("Weapon"));
	static const FName BladeStartSocket(TEXT("weapon_start"));
	static const FName BladeEndSocket(TEXT("weapon_end"));
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	const UMeshComponent* Weapon = nullptr;
	for (const UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh != Character->GetMesh() && Mesh->ComponentHasTag(WeaponComponentTag))
		{
			Weapon = Mesh;
			break;
		}
	}
	if (!Weapon)
	{
		return false;
	}
	const bool bHasBladeSockets = Weapon->DoesSocketExist(BladeStartSocket) && Weapon->DoesSocketExist(BladeEndSocket);
	const FVector BladeStart = bHasBladeSockets ? Weapon->GetSocketLocation(BladeStartSocket) : Weapon->Bounds.Origin;
	const FVector BladeEnd = bHasBladeSockets ? Weapon->GetSocketLocation(BladeEndSocket) : Weapon->Bounds.Origin;
	const FVector Blade = (BladeStart + BladeEnd) * 0.5f;
	OutPoint = Blade;
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const USkeletalMeshComponent* const BossMesh = Monster ? Monster->GetMesh() : nullptr;
	if (!BossMesh)
	{
		return true;
	}
	// 힘겨루기 중에는 보스 접점(입)을 검날 구간(25%~90%, 손잡이 제외)에 투영한 날 끝·중간 지점과 접점 사이에서 스파크가 튀게 한다.
	const FName ContactBone = ActiveExecutionProfile ? ActiveExecutionProfile->Struggle.ContactBone : NAME_None;
	if (bStruggleAnchored && !bStruggleFinished && !ContactBone.IsNone() && BossMesh->DoesSocketExist(ContactBone))
	{
		const FVector ContactLoc = BossMesh->GetSocketLocation(ContactBone);
		const FVector BladeDir = BladeEnd - BladeStart;
		const float BladeLenSq = BladeDir.SizeSquared();
		const float ClosestT = BladeLenSq > KINDA_SMALL_NUMBER
			? FMath::Clamp(FVector::DotProduct(ContactLoc - BladeStart, BladeDir) / BladeLenSq, 0.25f, 0.90f)
			: 0.5f;
		const FVector BladeEdgePoint = FMath::Lerp(BladeStart, BladeEnd, ClosestT);
		OutPoint = FMath::Lerp(BladeEdgePoint, ContactLoc, 0.35f);
		return true;
	}
	// 그 밖(밀쳐 낸 뒤 반격 일섬 등)에는 칼날을 따라 찍은 점 중 보스 몸체에 가장 가까운 곳, 날이 실제로 파고드는 몸 표면에서 터지게 한다.
	constexpr int32 BladeSamples = 9;
	float BestDistance = MAX_FLT;
	FVector BestBladePoint = Blade;
	FVector BestBodyPoint = Blade;
	for (int32 Sample = 0; Sample < BladeSamples; ++Sample)
	{
		const FVector BladePoint = FMath::Lerp(BladeStart, BladeEnd, static_cast<float>(Sample) / static_cast<float>(BladeSamples - 1));
		for (const FBodyInstance* const BodyInst : BossMesh->Bodies)
		{
			if (!BodyInst || !BodyInst->IsValidBodyInstance())
			{
				continue;
			}
			FVector BodyPoint = FVector::ZeroVector;
			const float Distance = BodyInst->GetDistanceToBody(BladePoint, BodyPoint);
			if (Distance >= 0.f && Distance < BestDistance)
			{
				BestDistance = Distance;
				BestBladePoint = BladePoint;
				BestBodyPoint = BodyPoint;
			}
		}
	}
	if (BestDistance < MAX_FLT)
	{
		// 날이 몸에 박혀 있으면(거리 0) 그 날 위치, 떨어져 있으면 날 쪽으로 조금 당긴 몸 표면.
		OutPoint = FMath::Lerp(BestBodyPoint, BestBladePoint, 0.25f);
	}
	return true;
}

void UknightFinalUltimateExecutionComponent::AdvanceBossReactions(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->BossReactions.IsEmpty())
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}
	const TArray<FknightExecutionBossReaction>& Reactions = ActiveExecutionProfile->BossReactions;
	if (TriggeredBossReactionFlags.Num() != Reactions.Num())
	{
		TriggeredBossReactionFlags.Init(false, Reactions.Num());
	}
	for (int32 Index = 0; Index < Reactions.Num(); ++Index)
	{
		if (TriggeredBossReactionFlags[Index] || Reactions[Index].TriggerTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredBossReactionFlags[Index] = true;
		if (CVarExecutionBossReaction.GetValueOnGameThread() != 0)
		{
			PlayBossReaction(*Monster, *Player, Reactions[Index], Index);
		}
	}
}

void UknightFinalUltimateExecutionComponent::PlayBossReaction(AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FknightExecutionBossReaction& Reaction, int32 Index)
{
	const FknightFinalExecutionProfile& Profile = *ActiveExecutionProfile;
	// 움찔 방향은 나이트가 있는 쪽(보스 기준 앞·뒤·좌·우)에서 고른다. 애니메이션 시간이라 히트스톱이 끝난 뒤 크게 보인다.
	Monster.PlayScriptedHitFlinch(Player.GetActorLocation(), Reaction.FlinchStrength, Reaction.FlinchSeconds);
	USoundBase* const Voice = !Reaction.bVoice ? nullptr
		: (Reaction.bFinalBlow && Profile.BossFinalVoice) ? Profile.BossFinalVoice.Get() : Profile.BossHitVoice.Get();
	if (Voice)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Voice, bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation());
	}
	const bool bKick = Reaction.PhysicsKick > 0.f && !Profile.BossPhysicsBone.IsNone();
	if (bKick)
	{
		StartBossPhysicsKick(Monster, Player, Reaction, Profile.BossPhysicsBone);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss reaction %d (%s, flinch %.2f/%.2fs, voice %s, kick %.0fcm/s up %+.2f on %s)"),
		Index + 1, *ActiveExecutionProfileName.ToString(), Reaction.FlinchStrength, Reaction.FlinchSeconds, *GetNameSafe(Voice),
		bKick ? Reaction.PhysicsKick : 0.f, Reaction.PhysicsKickUp, bKick ? *Profile.BossPhysicsBone.ToString() : TEXT("-"));
}

void UknightFinalUltimateExecutionComponent::StartBossPhysicsKick(AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FknightExecutionBossReaction& Reaction, FName Bone)
{
	StopBossPhysicsKick();
	USkeletalMeshComponent* const Mesh = Monster.GetMesh();
	if (!Mesh || !Mesh->IsRegistered() || !Mesh->GetBodyInstance(Bone))
	{
		UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: boss physics kick skipped (no body %s on %s)"),
			*Bone.ToString(), *Monster.GetName());
		return;
	}
	KickMesh = Mesh;
	KickBone = Bone;
	KickOldCollision = Mesh->GetCollisionEnabled();
	KickOldPawnResponse = Mesh->GetCollisionResponseToChannel(ECC_Pawn);
	// 바디를 시뮬레이션하려면 메시 충돌에 물리가 있어야 한다. 꺾이는 머리가 나이트 캡슐을 밀지 않게 폰과는 잠깐 겹친다.
	if (!CollisionEnabledHasPhysics(KickOldCollision))
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	// 애니메이션 자세를 따라가는 모터를 걸어, 얻어맞은 목·머리가 축 처지지 않고 탄력 있게 되돌아오게 한다.
	KickPhysicalAnimation = NewObject<UPhysicalAnimationComponent>(&Monster);
	KickPhysicalAnimation->RegisterComponent();
	KickPhysicalAnimation->SetSkeletalMeshComponent(Mesh);
	FPhysicalAnimationData Drive;
	Drive.bIsLocalSimulation = true;
	Drive.OrientationStrength = Reaction.PhysicsSpring;
	Drive.AngularVelocityStrength = Reaction.PhysicsSpring * 0.1f;
	Drive.PositionStrength = 0.f;
	Drive.VelocityStrength = 0.f;
	KickPhysicalAnimation->ApplyPhysicalAnimationSettingsBelow(Bone, Drive, true);

	Mesh->SetAllBodiesBelowSimulatePhysics(Bone, true, true);
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(Bone, Reaction.PhysicsBlend, false, true);
	FVector Direction = Mesh->GetBoneLocation(Bone) - Player.GetActorLocation();
	Direction.Z = 0.f;
	Direction = (Direction.GetSafeNormal() + FVector::UpVector * Reaction.PhysicsKickUp).GetSafeNormal();
	Mesh->AddImpulseToAllBodiesBelow(Direction * Reaction.PhysicsKick, Bone, true, true);

	KickStartTime = GetWorld()->GetTimeSeconds();
	KickSeconds = FMath::Max(Reaction.PhysicsSeconds, 0.05f);
	KickBlend = Reaction.PhysicsBlend;
	bKickActive = true;
}

void UknightFinalUltimateExecutionComponent::UpdateBossPhysicsKick()
{
	if (!bKickActive)
	{
		return;
	}
	USkeletalMeshComponent* const Mesh = KickMesh.Get();
	const UWorld* const World = GetWorld();
	if (!Mesh || !World)
	{
		StopBossPhysicsKick();
		return;
	}
	const float T = static_cast<float>((World->GetTimeSeconds() - KickStartTime) / KickSeconds);
	if (T >= 1.f)
	{
		StopBossPhysicsKick();
		return;
	}
	// 앞 25%는 물리 그대로 휘청이고, 그 뒤로 애니메이션 자세로 부드럽게 돌아온다.
	const float Fade = T < 0.25f ? 1.f : 1.f - FMath::SmoothStep(0.25f, 1.f, T);
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(KickBone, KickBlend * Fade, false, true);
}

void UknightFinalUltimateExecutionComponent::StopBossPhysicsKick()
{
	if (!bKickActive && !KickPhysicalAnimation)
	{
		return;
	}
	bKickActive = false;
	if (KickPhysicalAnimation)
	{
		KickPhysicalAnimation->DestroyComponent();
		KickPhysicalAnimation = nullptr;
	}
	if (USkeletalMeshComponent* const Mesh = KickMesh.Get())
	{
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(KickBone, 0.f, false, true);
		Mesh->SetAllBodiesBelowSimulatePhysics(KickBone, false, true);
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, KickOldPawnResponse);
		if (Mesh->GetCollisionEnabled() != KickOldCollision)
		{
			Mesh->SetCollisionEnabled(KickOldCollision);
		}
	}
	KickMesh.Reset();
	KickBone = NAME_None;
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionMotion(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->MotionSteps.IsEmpty())
	{
		return;
	}
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}
	const TArray<FknightExecutionMotionStep>& Steps = ActiveExecutionProfile->MotionSteps;
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		if (Steps[Index].StartTime <= Elapsed + 0.001 && Steps[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Steps[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE || BestIndex == ActiveMotionStepIndex)
	{
		return;
	}
	ActiveMotionStepIndex = BestIndex;
	const FknightExecutionMotionStep& Step = Steps[BestIndex];
	const bool bInOrAfterStruggle = bStruggleAnchored
		|| (ActiveExecutionProfile->Struggle.EndTime > ActiveExecutionProfile->Struggle.StartTime
			&& Elapsed >= ActiveExecutionProfile->Struggle.StartTime - 0.01);
	if (bHasStrikeSurface && BestIndex > 0 && !bInOrAfterStruggle)
	{
		// 이전 스텝의 루트 모션으로 보스 표면에서 너무 밀리거나 파고들었으면 타격 지점으로 다시 맞춘다.
		const float DriftFromStand = FVector::Dist2D(Player->GetActorLocation(), StrikeStandLocation);
		const float DistToSurface = FVector::Dist2D(Player->GetActorLocation(), StrikeSurfacePoint);
		if (DriftFromStand > 65.f || DistToSurface < 55.f)
		{
			Player->SetActorLocation(StrikeStandLocation, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	if (Step.bFaceBoss)
	{
		// 힘겨루기로 맞물린 뒤의 스텝은 방금 밀쳐 낸 보스 부위(입 등)를 보고 휘두른다.
		// 처형 시작 때 고른 타격면은 그 공격 자세에서는 옆으로 비켜 있어 반격 일섬이 허공을 친다.
		const FName ContactBone = ActiveExecutionProfile->Struggle.ContactBone;
		const USkeletalMeshComponent* const BossMesh = Monster->GetMesh();
		FVector ToContact = FVector::ZeroVector;
		if (bStruggleAnchored && BossMesh && !ContactBone.IsNone() && BossMesh->DoesSocketExist(ContactBone))
		{
			ToContact = (BossMesh->GetSocketLocation(ContactBone) - Player->GetActorLocation()).GetSafeNormal2D();
		}
		if (!ToContact.IsNearlyZero())
		{
			Player->SetActorRotation(FRotator(0.f, ToContact.Rotation().Yaw, 0.f));
		}
		else
		{
			FaceBoss(*Player, *Monster);
		}
	}
	if (bHasStrikeSurface)
	{
		// 힘겨루기를 거친 뒤의 스텝(밀쳐 내고 도약하는 반격 일섬)은 처형 시작 때 정한 타격 자리가 아니라 방금 맞물려 있던 자리(입 앞)로 워프한다.
		// 반격 몽타주의 워프 창이 시작 자리로 끌어당기면, 물어뜯기 자세의 입이 그 자리에서 비켜 있을 때 막타가 턱 앞 허공을 가른다
		// (양손은 리치 때문에 시작 자리가 입에서 더 멀어 자주 빗나갔다).
		UpdateExecutionWarpTarget(*Player, bStruggleAnchored ? Player->GetActorLocation() : StrikeStandLocation, Player->GetActorRotation());
	}
	UAnimMontage* const Montage = SelectStanceMontage(*Player, Step.Montage2H, Step.Montage1H);
	// 한손검 몽타주를 골랐으면 한손 시작 위치를 쓴다(한손·양손 타격 시각 맞춤).
	const bool bOneHandedMontage = Montage && Montage == Step.Montage1H && !IsPlayerTwoHanded(*Player);
	const float StartPosition = bOneHandedMontage && Step.StartPosition1H >= 0.f ? Step.StartPosition1H : Step.StartPosition;
	PlayMontageSafe(*Player, Montage, Step.PlayRate, StartPosition);
	// 이전 스텝의 멈춤은 새 몽타주가 이어받으면서 풀린다.
	ActiveMotionMontage = Montage;
	MotionHoldPosition = Montage && Step.HoldAtPosition >= 0.f
		? FMath::Min(Step.HoldAtPosition, FMath::Max(0.f, Montage->GetPlayLength() - 0.05f)) : -1.f;
	bMotionHolding = false;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d/%d (%s, rate=%.2f from %.2fs, hold %.2fs, t=%.2fs)"),
		BestIndex + 1, Steps.Num(), *GetNameSafe(Montage), Step.PlayRate, StartPosition, MotionHoldPosition, Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionImpacts(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->Impacts.IsEmpty())
	{
		return;
	}
	const TArray<FknightExecutionImpactEvent>& Impacts = ActiveExecutionProfile->Impacts;
	if (TriggeredImpactFlags.Num() != Impacts.Num())
	{
		TriggeredImpactFlags.Init(false, Impacts.Num());
	}
	for (int32 Index = 0; Index < Impacts.Num(); ++Index)
	{
		if (TriggeredImpactFlags[Index] || Impacts[Index].TriggerTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredImpactFlags[Index] = true;
		const FknightExecutionImpactEvent& Event = Impacts[Index];
		const FString Label = FString::Printf(TEXT("%s#%d"), *ActiveExecutionProfileName.ToString(), Index + 1);
		TriggerImpactFeedback(Event.HitStop, Event.SlowMotionDilation, Event.SlowMotionSeconds, Event.ShakeIntensity,
			Event.FlashAlpha, Event.FlashDuration, Event.Effect, Event.EffectScale, Event.SecondaryEffect,
			Event.SecondaryEffectScale, Event.bSpawnEffectOnPlayer, Event.Sound, *Label, Event.bSpawnEffectAtBladeContact);
	}
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionCut(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile)
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera();
	UWorld* const World = GetWorld();
	if (!Monster || !UltimateCamera || !World)
	{
		return;
	}
	const TArray<FknightExecutionCut>& Cuts = ActiveExecutionProfile->Cuts;
	if (Cuts.IsEmpty())
	{
		if (ActiveCutIndex == INDEX_NONE)
		{
			ActiveCutIndex = 0;
			const float Remaining = FMath::Max(0.5f, static_cast<float>(SequenceEndTime - World->GetTimeSeconds()) + 2.f);
			UltimateCamera->PlayExternalShot(Monster, ExecutionShot, Remaining, TEXT("Execution"));
		}
		return;
	}
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Cuts.Num(); ++Index)
	{
		if (Cuts[Index].StartTime <= Elapsed + 0.001 && Cuts[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Cuts[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE)
	{
		BestIndex = 0;
	}
	if (BestIndex == ActiveCutIndex)
	{
		return;
	}
	ActiveCutIndex = BestIndex;
	// 이 컷의 길이를 계산해 DriftIn 진행률이 컷 길이에 맞춰 움직이도록 넘긴다(마지막 컷은 종료까지).
	float NextCutStart = ActiveExecutionProfile->Duration;
	for (const FknightExecutionCut& Candidate : Cuts)
	{
		if (Candidate.StartTime > Cuts[BestIndex].StartTime + 0.001f && Candidate.StartTime < NextCutStart)
		{
			NextCutStart = Candidate.StartTime;
		}
	}
	const float CutDuration = FMath::Max(0.25f, NextCutStart - Cuts[BestIndex].StartTime);
	const FName CutLabel(*FString::Printf(TEXT("Exec_%s_Cut%d"), *ActiveExecutionProfileName.ToString(), BestIndex + 1));
	UltimateCamera->PlayExternalShot(Monster, Cuts[BestIndex].Shot, CutDuration + 1.5f, CutLabel);
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: cut %d/%d (%s, t=%.2fs)"), BestIndex + 1, Cuts.Num(), *CutLabel.ToString(), Elapsed);
}

void UknightFinalUltimateExecutionComponent::HandleSequenceImpact()
{
	if (SequenceMode == EknightUltimateInteraction::None)
	{
		return;
	}
	const bool bCoreStab = SequenceMode == EknightUltimateInteraction::CoreStab;
	if (bCoreStab)
	{
		TriggerImpactFeedback(CoreStabHitStop, CoreStabSlowMotionDilation, CoreStabSlowMotionSeconds, CoreStabShake,
			// 휘두른 공격을 그대로 보여 줄 때는 찌르기 충격 이펙트(양손 찌르기 고리)를 띄우지 않는다.
			CoreStabFlashAlpha, 0.22f, bCoreStabKeepsPlayerAttack ? nullptr : CoreStabImpactEffect.Get(), CoreStabImpactEffectScale, nullptr, 1.f, false,
			CoreStabImpactSound, TEXT("CoreStab"));
	}
	else if (ActiveExecutionProfile)
	{
		TriggerImpactFeedback(ActiveExecutionProfile->HitStop, ActiveExecutionProfile->SlowMotionDilation,
			ActiveExecutionProfile->SlowMotionSeconds, ActiveExecutionProfile->ShakeIntensity,
			ActiveExecutionProfile->FlashAlpha, ActiveExecutionProfile->FlashDuration,
			ActiveExecutionProfile->ImpactEffect, ActiveExecutionProfile->ImpactEffectScale, nullptr, 1.f, false,
			ActiveExecutionProfile->ImpactSound, *ActiveExecutionProfileName.ToString());
	}
}

void UknightFinalUltimateExecutionComponent::TriggerImpactFeedback(float HitStop, float SlowDilation, float SlowSeconds, float Shake,
	float FlashAlpha, float FlashDuration, UNiagaraSystem* Effect, float EffectScale, UNiagaraSystem* SecondaryEffect,
	float SecondaryEffectScale, bool bOnPlayer, USoundBase* Sound, const TCHAR* Label, bool bAtBladeContact)
{
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (HitStop > 0.f)
	{
		for (AActor* const Actor : { static_cast<AActor*>(Player), static_cast<AActor*>(Monster) })
		{
			if (UknightHitStopComponent* const HitStopComp = Actor ? Actor->FindComponentByClass<UknightHitStopComponent>() : nullptr)
			{
				HitStopComp->ApplyHitStop(HitStop);
			}
		}
	}
	if (SlowSeconds > 0.f && SlowDilation < 0.99f)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(this, SlowDilation, SlowSeconds);
	}
	if (Shake > 0.f && Player)
	{
		if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
		{
			if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
			{
				CameraManager->PlayHeavyImpactShake(Shake);
			}
		}
	}
	if (FlashAlpha > 0.f && Player)
	{
		PlayCameraFlash(*Player, FlashAlpha, FlashDuration);
	}
	if (Monster && Player)
	{
		SpawnImpactFX(*Monster, *Player, Effect, EffectScale, SecondaryEffect, SecondaryEffectScale, bOnPlayer, Sound, bAtBladeContact);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: impact (%s, hitstop=%.2fs slow=%.2fx/%.2fs flash=%.2f)"),
		Label, HitStop, SlowDilation, SlowSeconds, FlashAlpha);
}

void UknightFinalUltimateExecutionComponent::FinishSequence()
{
	auto* World = GetWorld();
	auto* Raid = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	auto* Monster = SequenceBoss.Get();
	const FGuid RequestId = SequenceRequestId;
	const int32 Round = SequenceStabRound;
	const auto Kind = SequenceMode;
	if (Kind == EknightUltimateInteraction::None) return;
	APawn* const Player = SequencePlayer.Get();
	const FknightFinalExecutionProfile* const FinishedProfile = Kind == EknightUltimateInteraction::Execution ? ActiveExecutionProfile : nullptr;
	const FName FinishedProfileName = ActiveExecutionProfileName;
	const bool bPlayFinale = FinishedProfile && FinishedProfile->FinaleSeconds > 0.f;

	// 시간표가 정상으로 끝났다. 게임 흐름에 알리기 전에 연출 상태를 정리하되, 컷은 바로 끊지 않는다.
	// 처형은 여운 컷이 지금 컷을 이어받고, 찌르기는 짧게 블렌드해 플레이어 카메라로 돌아간다.
	CancelSequence(nullptr, bPlayFinale ? -1.f : (Kind == EknightUltimateInteraction::CoreStab ? CoreStabReturnBlendTime : 0.f));
	bool bAccepted = false;
	if (Raid && Kind == EknightUltimateInteraction::CoreStab)
	{
		ApplyPlayerProtection(true, false);
		if (CoreStabInvulnerableGrace > 0.f)
			World->GetTimerManager().SetTimer(InvulnerableGraceTimer, this, &ThisClass::ClearInvulnerableLater, CoreStabInvulnerableGrace, false);
		else
			ClearInvulnerableLater();
		bAccepted = Raid->NotifyUltimateCoreStabFinished(Monster, Round, RequestId);
	}
	else if (Raid)
	{
		bAccepted = Raid->NotifyUltimateExecutionFinished(Monster, RequestId);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: timeline finished id=%s round=%d kind=%d accepted=%d"),
		*RequestId.ToString(), Round, static_cast<int32>(Kind), bAccepted);
	if (bPlayFinale)
	{
		PlayExecutionFinale(Monster, Player, *FinishedProfile, FinishedProfileName, bAccepted);
	}
}

void UknightFinalUltimateExecutionComponent::PlayExecutionFinale(AknightMonsterCharacterBase* Monster, APawn* Player,
	const FknightFinalExecutionProfile& Profile, FName ProfileName, bool bAccepted)
{
	UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera();
	if (!UltimateCamera)
	{
		return;
	}
	const float ReturnBlend = Profile.FinaleShot.BlendOut;
	// 처형이 받아들여지지 않았으면(레이드가 이미 끝남 등) 쓰러지는 장면이 없으므로 여운 없이 부드럽게 돌아간다.
	if (!bAccepted || !Monster || !Player)
	{
		UltimateCamera->StopExternalShot(ReturnBlend);
		return;
	}
	// 여운 컷이 끝나 플레이어 카메라로 돌아왔을 때 쓰러진 보스를 바라보도록 조작 회전을 미리 맞춘다.
	if (APlayerController* const PC = Cast<APlayerController>(Player->GetController()))
	{
		FRotator Facing = (Monster->GetActorLocation() - Player->GetActorLocation()).Rotation();
		Facing.Pitch = FMath::Clamp(Facing.Pitch, -15.f, 0.f);
		Facing.Roll = 0.f;
		PC->SetControlRotation(Facing);
	}
	const FName Label(*FString::Printf(TEXT("Exec_%s_Finale"), *ProfileName.ToString()));
	if (!UltimateCamera->PlayExternalShot(Monster, Profile.FinaleShot, Profile.FinaleSeconds, Label))
	{
		UltimateCamera->StopExternalShot(ReturnBlend);
		return;
	}
	if (Profile.FinaleSlowMotionSeconds > 0.f && Profile.FinaleSlowMotionDilation < 0.99f)
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(this, Profile.FinaleSlowMotionDilation, Profile.FinaleSlowMotionSeconds);
	}
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: finale %s (%.1fs, slow=%.2fx/%.2fs, return blend %.2fs)"),
		*Label.ToString(), Profile.FinaleSeconds, Profile.FinaleSlowMotionDilation, Profile.FinaleSlowMotionSeconds, ReturnBlend);
}

void UknightFinalUltimateExecutionComponent::CancelSequence(const TCHAR* Reason, float ShotBlendOut)
{
	if (auto* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ImpactTimer);
		World->GetTimerManager().ClearTimer(SequenceTimer);
		World->GetTimerManager().ClearTimer(InvulnerableGraceTimer);
	}
	if (IsSequenceActive())
	{
		if (Reason) UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: sequence cancelled (%s)"), Reason);
		if (ShotBlendOut >= 0.f)
		{
			if (auto* UltimateCamera = GetUltimateCamera()) UltimateCamera->StopExternalShot(ShotBlendOut);
		}
	}
	// 힘겨루기 도중에 끝나면 멈춘 몽타주를 내려 나이트·보스가 그 자세로 굳지 않게 한다.
	ReleaseMontageHolds(true);
	ClearExecutionWarpTarget(SequencePlayer.Get());
	SequenceMode = EknightUltimateInteraction::None;
	SequenceRequestId.Invalidate();
	SequenceBoss.Reset();
	SequencePlayer.Reset();
	SequenceStabRound = 0;
	ActiveExecutionProfile = nullptr;
	ActiveExecutionProfileName = NAME_None;
	ActiveCutIndex = INDEX_NONE;
	ActiveMotionStepIndex = INDEX_NONE;
	TriggeredImpactFlags.Reset();
	TriggeredBossReactionFlags.Reset();
	// 게임 모드에 처형 끝을 알리기 전에(FinishSequence가 이 함수를 먼저 부른다) 물리를 돌려 놓아 사망 래그돌·사망 모션과 겹치지 않게 한다.
	StopBossPhysicsKick();
	StrikeSurfacePoint = FVector::ZeroVector;
	StrikeStandLocation = FVector::ZeroVector;
	bHasStrikeSurface = false;
	ClearPlayerProtection();
}

void UknightFinalUltimateExecutionComponent::ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput)
{
	UknightAbilitySystemComponent* const ASC = GetOwnerASC();
	if (!ASC)
	{
		return;
	}
	if (bInvulnerable != bInvulnerableApplied)
	{
		bInvulnerableApplied = bInvulnerable;
		if (bInvulnerable)
		{
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		}
	}
	if (bBlockInput != bInputBlockedApplied)
	{
		bInputBlockedApplied = bBlockInput;
		if (bBlockInput)
		{
			ASC->ClearAbilityInput();
			ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
		}
	}
}

void UknightFinalUltimateExecutionComponent::ClearPlayerProtection()
{
	ApplyPlayerProtection(false, false);
}

void UknightFinalUltimateExecutionComponent::ClearInvulnerableLater()
{
	ApplyPlayerProtection(false, bInputBlockedApplied);
}

void UknightFinalUltimateExecutionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateBossPhysicsKick();
	auto* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled())
	{
		HideRangeMarker();
		return;
	}
	UpdateRangeMarker(Player);
	if (IsSequenceActive() && (!SequenceBoss.IsValid() || SequenceBoss->IsDead()))
		CancelSequence(TEXT("boss gone"));
	else if (SequenceMode == EknightUltimateInteraction::Execution)
		AdvanceExecutionTimeline(GetWorld()->GetTimeSeconds() - SequenceStartTime);
}

const FknightFinalExecutionProfile& UknightFinalUltimateExecutionComponent::SelectExecutionProfile(const AknightMonsterCharacterBase& Monster,
	FName& OutProfileName) const
{
	if (const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent())
	{
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			const UGameplayAbility* const Instance = Spec.GetPrimaryInstance();
			if (Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
			{
				OutProfileName = TEXT("Janyeol");
				return JanyeolExecution;
			}
			if (Cast<UknightGameplayAbility_JanhyangResonance>(Instance))
			{
				OutProfileName = TEXT("Janhyang");
				return JanhyangExecution;
			}
			if (Cast<UknightGameplayAbility_HeukgwanCrystalCollapse>(Instance))
			{
				OutProfileName = TEXT("Heukgwan");
				return HeukgwanExecution;
			}
		}
	}
	const FString ClassName = Monster.GetClass()->GetName();
	if (ClassName.Contains(TEXT("Janyeol")))
	{
		OutProfileName = TEXT("Janyeol");
		return JanyeolExecution;
	}
	if (ClassName.Contains(TEXT("Janhyang")))
	{
		OutProfileName = TEXT("Janhyang");
		return JanhyangExecution;
	}
	if (ClassName.Contains(TEXT("Heukgwan")))
	{
		OutProfileName = TEXT("Heukgwan");
		return HeukgwanExecution;
	}
	OutProfileName = TEXT("Default");
	return DefaultExecution;
}

bool UknightFinalUltimateExecutionComponent::IsPlayerTwoHanded(const APawn& Player) const
{
	const UknightAbilitySystemComponent* const ASC = Player.FindComponentByClass<UknightAbilitySystemComponent>();
	return !ASC || ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
}

void UknightFinalUltimateExecutionComponent::EnsureWeaponInHand(APawn& Player) const
{
	const ACharacter* const Character = Cast<ACharacter>(&Player);
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	static const FName WeaponHandSocket(TEXT("weapon_r"));
	static const FName WeaponComponentTag(TEXT("Weapon"));
	if (!CharacterMesh || !CharacterMesh->DoesSocketExist(WeaponHandSocket))
	{
		return;
	}
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh != CharacterMesh && Mesh->ComponentHasTag(WeaponComponentTag))
		{
			if (Mesh->GetAttachSocketName() != WeaponHandSocket)
			{
				UknightPartsComponent::AttachWeaponToSocket(Mesh, CharacterMesh, WeaponHandSocket);
			}
			return;
		}
	}
}

UAnimMontage* UknightFinalUltimateExecutionComponent::SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H,
	UAnimMontage* Montage1H) const
{
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	if (!bTwoHanded && Montage1H)
	{
		return Montage1H;
	}
	return Montage2H ? Montage2H : Montage1H;
}

namespace
{
	/** 한손·양손 칼 리치에 맞춘 부위 표면과 나이트 사이 거리(허공을 치거나 몸속으로 파고들지 않는 밀착 타격 거리). */
	float ExecutionContactStandOff(bool bTwoHanded)
	{
		return bTwoHanded ? 135.f : 110.f;
	}

	/** 처형 자리 뒤쪽에 비어 있어야 할 카메라 공간(cm). 처형 컷 카메라가 나이트에서 3~6m 떨어져 선다. */
	constexpr float ExecutionSpotCameraRoom = 600.f;
}

void UknightFinalUltimateExecutionComponent::AlignPlayerToStrikeSurface(AknightMonsterCharacterBase& Monster, APawn& Player, bool bCoreStab)
{
	const FVector PlayerLoc = Player.GetActorLocation();
	FVector ContactPoint = Monster.GetActorLocation();
	FVector OutwardDir = FVector::ZeroVector;
	bool bFoundReachableBody = false;

	// 처형 자리가 있는 보스는 그 자리(부위 앞)에서 그대로 시작한다. F는 그 자리 안에서만 받으므로 옮기는 거리는 반경 안팎이다.
	FknightExecutionSpot Spot;
	const bool bUseSpot = !bCoreStab && ResolveExecutionSpot(Monster, Player, Spot);
	if (bUseSpot)
	{
		ContactPoint = Spot.Contact;
		OutwardDir = Spot.Outward;
		bFoundReachableBody = true;
	}

	// 보스 스켈레탈 메시의 실제 피직스 바디 중 날개·꼬리·발가락 대신 몸통·가슴·척추·목·머리 핵심 부위 표면을 최우선으로 찾는다.
	FName ChosenBoneName = bUseSpot ? Spot.Bone : NAME_None;
	const USkeletalMeshComponent* const BossMesh = bUseSpot ? nullptr : Monster.GetMesh();
	if (BossMesh)
	{
		auto ClassifyStrikeBone = [](FName BoneName) -> int32
		{
			const FString Lower = BoneName.ToString().ToLower();
			if (Lower.Contains(TEXT("wing")) || Lower.Contains(TEXT("tail"))
				|| Lower.Contains(TEXT("toe")) || Lower.Contains(TEXT("digit"))
				|| Lower.Contains(TEXT("finger")) || Lower.Contains(TEXT("ray"))
				|| Lower.Contains(TEXT("ear")) || Lower.Contains(TEXT("membrane"))
				|| Lower.Contains(TEXT("hook")))
			{
				return 0;
			}
			if (Lower.Contains(TEXT("chest")) || Lower.Contains(TEXT("spine"))
				|| Lower.Contains(TEXT("pelvis")) || Lower.Contains(TEXT("neck"))
				|| Lower.Contains(TEXT("head")) || Lower.Contains(TEXT("torso"))
				|| Lower.Contains(TEXT("body")) || Lower.Contains(TEXT("rib"))
				|| Lower.Contains(TEXT("jaw")))
			{
				return 2;
			}
			return 1;
		};

		const FVector ProbePoint(PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z + 65.f);
		int32 BestReachableTier = -1;
		float BestReachableDist2D = MAX_FLT;
		FVector BestReachablePoint = ContactPoint;
		FName BestReachableBone = NAME_None;

		int32 BestAnyTier = -1;
		float BestAnyDist2D = MAX_FLT;
		FVector BestAnyPoint = ContactPoint;
		FName BestAnyBone = NAME_None;

		for (const FBodyInstance* const BodyInst : BossMesh->Bodies)
		{
			if (!BodyInst || !BodyInst->IsValidBodyInstance())
			{
				continue;
			}
			FVector BodyClosest = FVector::ZeroVector;
			if (BodyInst->GetDistanceToBody(ProbePoint, BodyClosest) < 0.f)
			{
				continue;
			}
			const FName BoneName = BossMesh->GetBoneName(BodyInst->InstanceBoneIndex);
			const int32 Tier = ClassifyStrikeBone(BoneName);
			const float Dist2D = FVector::Dist2D(PlayerLoc, BodyClosest);

			if (Tier > BestAnyTier || (Tier == BestAnyTier && Dist2D < BestAnyDist2D))
			{
				BestAnyTier = Tier;
				BestAnyDist2D = Dist2D;
				BestAnyPoint = BodyClosest;
				BestAnyBone = BoneName;
			}

			// 공중에 솟은 부위 대신 검이 실제로 닿는 높이 범위 내 핵심 몸통·머리 바디를 최우선으로 고른다.
			if (BodyClosest.Z <= PlayerLoc.Z + 260.f && BodyClosest.Z >= PlayerLoc.Z - 160.f)
			{
				if (Tier > BestReachableTier || (Tier == BestReachableTier && Dist2D < BestReachableDist2D))
				{
					BestReachableTier = Tier;
					BestReachableDist2D = Dist2D;
					BestReachablePoint = BodyClosest;
					BestReachableBone = BoneName;
					bFoundReachableBody = true;
				}
			}
		}

		// 핵심 몸통(Tier 2)이 도달 높이에 없으면, 말단(날개·꼬리)보다 높이가 약간 높은 핵심 몸통을 우선 사용한다.
		if (bFoundReachableBody && (BestReachableTier >= 1 || BestAnyTier <= BestReachableTier))
		{
			ContactPoint = BestReachablePoint;
			ChosenBoneName = BestReachableBone;
		}
		else if (BestAnyDist2D < MAX_FLT)
		{
			ContactPoint = BestAnyPoint;
			ChosenBoneName = BestAnyBone;
			bFoundReachableBody = true;
		}
	}

	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = (PlayerLoc - ContactPoint).GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = (PlayerLoc - Monster.GetActorLocation()).GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = -Player.GetActorForwardVector().GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = FVector::BackwardVector;
	}

	// 한손·양손 칼 리치에 맞춰 허공을 치거나 몸속으로 파고들지 않는 밀착 타격 거리를 잡는다.
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	const float ContactStandOff = ExecutionContactStandOff(bTwoHanded);
	const float InitialStandOff = bCoreStab ? (ContactStandOff + 90.f) : ContactStandOff;

	const FVector InitialStand = ResolveGroundedStand(Monster, Player, ContactPoint, OutwardDir, InitialStandOff, PlayerLoc.Z);
	const FVector WarpStand = bCoreStab ? ResolveGroundedStand(Monster, Player, ContactPoint, OutwardDir, ContactStandOff, PlayerLoc.Z)
		: InitialStand;
	const FRotator FacingRot(0.f, (-OutwardDir).Rotation().Yaw, 0.f);

	Player.SetActorLocationAndRotation(InitialStand, FacingRot, false, nullptr, ETeleportType::TeleportPhysics);
	StrikeSurfacePoint = ContactPoint;
	StrikeStandLocation = WarpStand;
	bHasStrikeSurface = true;
	UpdateExecutionWarpTarget(Player, StrikeStandLocation, FacingRot);

	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: aligned %s (%s) %.0fcm -> %.0fcm from %s surface (bone=%s%s, moved %.0fcm)"),
		*Player.GetName(), bTwoHanded ? TEXT("2H") : TEXT("1H"), FVector::Dist2D(PlayerLoc, ContactPoint),
		FVector::Dist2D(InitialStand, ContactPoint), *Monster.GetName(), *ChosenBoneName.ToString(),
		bUseSpot ? TEXT(", execution spot") : TEXT(""), FVector::Dist2D(PlayerLoc, InitialStand));
}

FVector UknightFinalUltimateExecutionComponent::ResolveGroundedStand(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	const FVector& Contact, const FVector& OutwardDir, float StandOff, float ReferenceZ, bool* bOutGrounded) const
{
	if (bOutGrounded)
	{
		*bOutGrounded = false;
	}
	FVector StandXY = FVector(Contact.X, Contact.Y, ReferenceZ) + OutwardDir * StandOff;
	UWorld* const World = GetWorld();
	if (!World)
	{
		return StandXY;
	}
	FCollisionQueryParams WallParams(SCENE_QUERY_STAT(KnightExecutionStandWall), false, &Monster);
	WallParams.AddIgnoredActor(&Player);
	const FVector StartTrace(Contact.X, Contact.Y, ReferenceZ + 60.f);
	const FVector EndTrace(StandXY.X, StandXY.Y, ReferenceZ + 60.f);
	FHitResult WallHit;
	if (World->SweepSingleByObjectType(WallHit, StartTrace, EndTrace, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(36.f), WallParams)
		&& !WallHit.bStartPenetrating)
	{
		StandXY.X = WallHit.Location.X;
		StandXY.Y = WallHit.Location.Y;
	}

	FHitResult GroundHit;
	if (World->LineTraceSingleByObjectType(GroundHit, StandXY + FVector(0.f, 0.f, 220.f),
		StandXY - FVector(0.f, 0.f, 500.f), FCollisionObjectQueryParams(ECC_WorldStatic), WallParams))
	{
		float HalfHeight = Player.GetSimpleCollisionHalfHeight();
		if (const ACharacter* const Char = Cast<ACharacter>(&Player))
		{
			if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
			{
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			}
		}
		StandXY.Z = GroundHit.ImpactPoint.Z + HalfHeight + 2.f;
		if (bOutGrounded)
		{
			*bOutGrounded = true;
		}
	}
	return StandXY;
}

bool UknightFinalUltimateExecutionComponent::GetExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	FVector& OutLocation, float& OutRadius) const
{
	FknightExecutionSpot Spot;
	if (!ResolveExecutionSpot(Monster, Player, Spot))
	{
		return false;
	}
	OutLocation = Spot.Marker;
	OutRadius = Spot.Radius;
	return true;
}

bool UknightFinalUltimateExecutionComponent::ResolveExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	FknightExecutionSpot& OutSpot) const
{
	// 처형 대기 자세가 잡힌 뒤(게임 모드가 처형을 연 때)와 처형 중에만 자리를 붙잡아 둔다.
	// 쓰러지는 도중처럼 자세가 바뀌는 동안 계산한 자리는 남기지 않는다.
	const EknightFinalUltimatePhase Phase = Monster.GetFinalUltimatePhase();
	const AknightRaidGameMode* const Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	const bool bHoldPose = Phase == EknightFinalUltimatePhase::Executing
		|| (Phase == EknightFinalUltimatePhase::ExecutionReady && Raid && Raid->IsUltimateExecutionOffered());
	const bool bTwoHanded = IsPlayerTwoHanded(Player);
	if (bHoldPose && CachedExecutionSpotBoss.Get() == &Monster && bCachedExecutionSpotTwoHanded == bTwoHanded)
	{
		OutSpot = CachedExecutionSpot;
		return OutSpot.Radius > 0.f;
	}

	FknightExecutionSpot Spot;
	float SpotAngle = 0.f;
	float SpotCameraRoom = 0.f;
	FName ProfileName = NAME_None;
	const FknightFinalExecutionProfile& Profile = SelectExecutionProfile(Monster, ProfileName);
	const USkeletalMeshComponent* const Mesh = Monster.GetMesh();
	if (!Profile.ExecutionSpotBone.IsNone() && Mesh && Mesh->GetBoneIndex(Profile.ExecutionSpotBone) != INDEX_NONE)
	{
		// 기준 방향: 보스 중심에서 부위 쪽 바깥. 서 있는 잔열은 정면, 쓰러진 보스는 머리가 놓인 쪽이 된다.
		const FVector BossCenter = Monster.GetActorLocation();
		const FVector BoneLoc = Mesh->GetBoneLocation(Profile.ExecutionSpotBone);
		FVector BaseOutward = (BoneLoc - BossCenter).GetSafeNormal2D();
		if (BaseOutward.IsNearlyZero())
		{
			BaseOutward = Monster.GetActorForwardVector().GetSafeNormal2D();
		}

		// 부위 표면은 그 본(바디가 없으면 가장 가까운 부모 본)의 피직스 바디에서 잰다.
		FName BodyBone = Profile.ExecutionSpotBone;
		const FBodyInstance* Body = nullptr;
		while (!BodyBone.IsNone() && (Body = Mesh->GetBodyInstance(BodyBone)) == nullptr)
		{
			BodyBone = Mesh->GetParentBone(BodyBone);
		}

		float HalfHeight = Player.GetSimpleCollisionHalfHeight();
		float PlayerRadius = Player.GetSimpleCollisionRadius();
		if (const ACharacter* const Char = Cast<ACharacter>(&Player))
		{
			if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
			{
				HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
				PlayerRadius = Capsule->GetScaledCapsuleRadius();
			}
		}
		const float ReferenceZ = BossCenter.Z - Monster.GetSimpleCollisionHalfHeight() + HalfHeight;
		const float StandOff = ExecutionContactStandOff(bTwoHanded);
		const float BossRadius = Monster.GetCapsuleComponent() ? Monster.GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;

		// 보스 캡슐이나 다른 부위와 겹쳐 걸어 들어갈 수 없는 자리인지.
		const auto IsBlocked = [&](const FVector& At)
		{
			if (FVector::Dist2D(At, BossCenter) < BossRadius + PlayerRadius)
			{
				return true;
			}
			for (const FBodyInstance* const Other : Mesh->Bodies)
			{
				if (!Other || !Other->IsValidBodyInstance())
				{
					continue;
				}
				for (const float Offset : { 30.f - HalfHeight, 0.f, HalfHeight - 30.f })
				{
					FVector Unused = FVector::ZeroVector;
					const float Distance = Other->GetDistanceToBody(At + FVector(0.f, 0.f, Offset), Unused);
					if (Distance >= 0.f && Distance < PlayerRadius)
					{
						return true;
					}
				}
			}
			return false;
		};

		// 처형 컷 카메라는 나이트 뒤 바깥쪽(±40°)에 수 m 떨어져 선다. 그 공간이 벽·절벽에 막히면 컷이 바위·하늘만 담는다.
		UWorld* const World = GetWorld();
		FCollisionQueryParams CameraParams(SCENE_QUERY_STAT(KnightExecutionSpotCamera), false, &Monster);
		CameraParams.AddIgnoredActor(&Player);
		const auto CameraRoom = [&](const FVector& Stand, const FVector& Outward)
		{
			float Room = ExecutionSpotCameraRoom;
			if (!World)
			{
				return Room;
			}
			const FVector Start = Stand + FVector(0.f, 0.f, 60.f);
			for (const float Yaw : { 0.f, -40.f, 40.f })
			{
				FHitResult Hit;
				if (World->SweepSingleByObjectType(Hit, Start, Start + Outward.RotateAngleAxis(Yaw, FVector::UpVector) * ExecutionSpotCameraRoom,
					FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(40.f), CameraParams))
				{
					Room = FMath::Min(Room, Hit.bStartPenetrating ? 0.f : Hit.Distance);
				}
			}
			return Room;
		};

		// 기준 방향부터 좌우로 30°씩 돌려 보며 설 바닥이 있고 몸에 막히지 않는 자리 중, 기준에 가깝고 카메라 자리가 트인 쪽을 고른다.
		float BestPenalty = MAX_FLT;
		for (const float Angle : { 0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f })
		{
			const FVector Outward = BaseOutward.RotateAngleAxis(Angle, FVector::UpVector);
			FVector Contact = BoneLoc;
			FVector Closest = FVector::ZeroVector;
			if (Body && Body->IsValidBodyInstance() && Body->GetDistanceToBody(BoneLoc + Outward * 600.f, Closest) >= 0.f)
			{
				Contact = Closest;
			}
			bool bGrounded = false;
			const FVector Stand = ResolveGroundedStand(Monster, Player, Contact, Outward, StandOff, ReferenceZ, &bGrounded);
			if (!bGrounded)
			{
				continue;
			}
			// 바닥 표시·F 판정 자리는 몸에 막히면 조금씩 바깥으로 민다(실제 처형 위치는 Stand 그대로).
			FVector Marker = Stand;
			int32 Pushes = 0;
			bool bFree = !IsBlocked(Marker);
			for (int32 Push = 1; Push <= 8 && !bFree; ++Push)
			{
				bool bPushedGrounded = false;
				const FVector Pushed = ResolveGroundedStand(Monster, Player, Contact, Outward, StandOff + 25.f * Push, ReferenceZ, &bPushedGrounded);
				if (!bPushedGrounded)
				{
					break;
				}
				Marker = Pushed;
				Pushes = Push;
				bFree = !IsBlocked(Marker);
			}
			if (!bFree)
			{
				continue;
			}
			const float Room = CameraRoom(Stand, Outward);
			const float Penalty = FMath::Abs(Angle) + Pushes * 8.f
				+ (Room < ExecutionSpotCameraRoom ? 200.f + (ExecutionSpotCameraRoom - Room) : 0.f);
			if (Penalty < BestPenalty)
			{
				BestPenalty = Penalty;
				Spot.Contact = Contact;
				Spot.Outward = Outward;
				Spot.Marker = Marker;
				Spot.Bone = BodyBone.IsNone() ? Profile.ExecutionSpotBone : BodyBone;
				Spot.Radius = Profile.ExecutionSpotRadius;
				SpotAngle = Angle;
				SpotCameraRoom = Room;
			}
		}
	}

	if (bHoldPose)
	{
		CachedExecutionSpot = Spot;
		CachedExecutionSpotBoss = &Monster;
		bCachedExecutionSpotTwoHanded = bTwoHanded;
		if (Spot.Radius > 0.f)
		{
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution spot for %s [%s] bone=%s, side %+.0fdeg, camera room %.0fcm, %.0fcm from boss center, marker %.0fcm from surface, radius %.0fcm"),
				*Monster.GetName(), *ProfileName.ToString(), *Spot.Bone.ToString(), SpotAngle, SpotCameraRoom,
				FVector::Dist2D(Spot.Marker, Monster.GetActorLocation()), FVector::Dist2D(Spot.Marker, Spot.Contact), Spot.Radius);
		}
		else if (!Profile.ExecutionSpotBone.IsNone())
		{
			UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: no execution spot for %s [%s] (bone %s missing or no floor), F is accepted anywhere around the boss"),
				*Monster.GetName(), *ProfileName.ToString(), *Profile.ExecutionSpotBone.ToString());
		}
	}
	OutSpot = Spot;
	return Spot.Radius > 0.f;
}

void UknightFinalUltimateExecutionComponent::UpdateExecutionWarpTarget(APawn& Player, const FVector& TargetLocation,
	const FRotator& TargetRotation) const
{
	if (UMotionWarpingComponent* const MotionWarping = Player.FindComponentByClass<UMotionWarpingComponent>())
	{
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("AttackTarget"), TargetLocation, TargetRotation);
	}
}

void UknightFinalUltimateExecutionComponent::ClearExecutionWarpTarget(APawn* Player) const
{
	if (UMotionWarpingComponent* const MotionWarping = Player ? Player->FindComponentByClass<UMotionWarpingComponent>() : nullptr)
	{
		MotionWarping->RemoveWarpTarget(TEXT("AttackTarget"));
	}
}

void UknightFinalUltimateExecutionComponent::SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player,
	UNiagaraSystem* Effect, float Scale, UNiagaraSystem* SecondaryEffect, float SecondaryScale, bool bOnPlayer, USoundBase* Sound,
	bool bAtBladeContact) const
{
	UWorld* const World = GetWorld();
	if (!World || (!Effect && !SecondaryEffect && !Sound))
	{
		return;
	}
	float PlayerHalfHeight = Player.GetSimpleCollisionHalfHeight();
	if (const ACharacter* const Char = Cast<ACharacter>(&Player))
	{
		if (const UCapsuleComponent* const Capsule = Char->GetCapsuleComponent())
		{
			PlayerHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		}
	}
	const float PlayerFeetZ = Player.GetActorLocation().Z - PlayerHalfHeight;
	const FVector PlayerCenter(Player.GetActorLocation().X, Player.GetActorLocation().Y, PlayerFeetZ + 105.f);
	const FVector BossAnchor = bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation();
	FVector ToBoss2D = BossAnchor - Player.GetActorLocation();
	ToBoss2D.Z = 0.f;
	const float Dist2D = ToBoss2D.Size();
	const FVector ForwardDir = Dist2D > 1.f ? (ToBoss2D / Dist2D) : Player.GetActorForwardVector().GetSafeNormal2D();
	// 실제 검이 닿는 보스 몸 표면 바로 앞쪽에 이펙트를 띄워 허공 폭발·몸속 매몰을 모두 막는다.
	FVector StrikeLoc = PlayerCenter + ForwardDir * FMath::Clamp(Dist2D * 0.35f, 100.f, 200.f);
	if (bHasStrikeSurface)
	{
		StrikeLoc = FVector(
			StrikeSurfacePoint.X - ForwardDir.X * 22.f,
			StrikeSurfacePoint.Y - ForwardDir.Y * 22.f,
			FMath::Clamp(StrikeSurfacePoint.Z, PlayerFeetZ + 80.f, PlayerFeetZ + 185.f));
	}
	// 나이트 자체 기합·차지 이펙트는 투구·얼굴 앞을 가리지 않게 등·허리 뒤쪽에서 번지도록 배치한다.
	const FVector PlayerChargeLoc(
		Player.GetActorLocation().X - ForwardDir.X * 32.f,
		Player.GetActorLocation().Y - ForwardDir.Y * 32.f,
		PlayerFeetZ + 68.f);
	// 가드로 막거나 밀쳐 내는 순간은 칼과 보스 공격 부위가 맞물린 날 위에서 띄운다.
	FVector BladeContactLoc = FVector::ZeroVector;
	const bool bUseBladeContact = !bOnPlayer && bAtBladeContact && GetBladeContactPoint(BladeContactLoc);
	const FVector ImpactLoc = bOnPlayer ? PlayerChargeLoc : (bUseBladeContact ? BladeContactLoc : StrikeLoc);
	const FRotator ImpactRot = ForwardDir.Rotation();

	// 루핑 나이아가라가 컷씬 종료 후 공중에 남지 않도록 일정 시간 뒤 자동 비활성화한다.
	auto ScheduleAutoDeactivate = [World](UNiagaraComponent* Comp, float MaxSeconds)
	{
		if (!Comp)
		{
			return;
		}
		TWeakObjectPtr<UNiagaraComponent> WeakComp(Comp);
		FTimerHandle CleanupTimer;
		World->GetTimerManager().SetTimer(CleanupTimer, FTimerDelegate::CreateLambda([WeakComp]()
		{
			if (UNiagaraComponent* const LiveComp = WeakComp.Get())
			{
				LiveComp->Deactivate();
				LiveComp->SetAutoDestroy(true);
			}
		}), MaxSeconds, false);
	};

	if (Effect)
	{
		// 근접 히어로 카메라에서 스파크·충격파가 나이트를 하얗게 덮지 않도록 이펙트 스케일을 적절히 다듬는다.
		const float EffectiveScale = bOnPlayer ? FMath::Min(Scale * 0.34f, 0.34f) : FMath::Min(Scale * 0.62f, 1.15f);
		UNiagaraComponent* const Primary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, ImpactLoc, ImpactRot, FVector(EffectiveScale), true, true);
		ScheduleAutoDeactivate(Primary, bOnPlayer ? 0.55f : 2.5f);
	}
	if (SecondaryEffect)
	{
		const float EffectiveSecondaryScale = FMath::Min(SecondaryScale * 0.80f, 1.60f);
		const FVector GroundLoc = FVector(ImpactLoc.X, ImpactLoc.Y, PlayerFeetZ + 6.f);
		UNiagaraComponent* const Secondary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SecondaryEffect, GroundLoc, ImpactRot, FVector(EffectiveSecondaryScale), true, true);
		ScheduleAutoDeactivate(Secondary, 2.5f);
	}
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, ImpactLoc);
	}
}

void UknightFinalUltimateExecutionComponent::PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const
{
	if (Alpha <= 0.f || Duration <= 0.f)
	{
		return;
	}
	if (APlayerController* const PC = Cast<APlayerController>(Player.GetController()))
	{
		if (APlayerCameraManager* const CameraManager = PC->PlayerCameraManager)
		{
			// 어두운 레이드 맵에서 처형 타격 섬광이 화면 전체를 하얗게 덮지 않도록 최대 알파를 절제한다.
			CameraManager->StartCameraFade(FMath::Min(Alpha, 0.09f), 0.f, FMath::Min(Duration, 0.14f), FLinearColor::White, false, false);
		}
	}
}

void UknightFinalUltimateExecutionComponent::FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const
{
	const FVector TargetLoc = bHasStrikeSurface ? StrikeSurfacePoint : Monster.GetActorLocation();
	FVector ToBoss = TargetLoc - Player.GetActorLocation();
	ToBoss.Z = 0.f;
	if (!ToBoss.IsNearlyZero())
	{
		Player.SetActorRotation(FRotator(0.f, ToBoss.Rotation().Yaw, 0.f));
	}
}

void UknightFinalUltimateExecutionComponent::PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate, float StartPosition) const
{
	if (!Montage)
	{
		return;
	}
	if (ACharacter* const Character = Cast<ACharacter>(&Player))
	{
		if (Character->PlayAnimMontage(Montage, PlayRate) > 0.f && StartPosition > 0.f)
		{
			if (UAnimInstance* const Anim = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
			{
				Anim->Montage_SetPosition(Montage, FMath::Min(StartPosition, Montage->GetPlayLength()));
			}
		}
	}
}

UknightAbilitySystemComponent* UknightFinalUltimateExecutionComponent::GetOwnerASC() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightAbilitySystemComponent>() : nullptr;
}

UknightFinalUltimateCameraComponent* UknightFinalUltimateExecutionComponent::GetUltimateCamera() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UknightFinalUltimateCameraComponent>() : nullptr;
}
