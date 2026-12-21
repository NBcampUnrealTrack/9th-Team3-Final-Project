#include "Combat/knightFinalUltimateExecutionComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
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
#include "Monster/knightMonsterHoverComponent.h"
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
		float HoldAtPosition = -1.f, float StopBlendOut = -1.f)
	{
		FknightExecutionMotionStep Step;
		Step.StartTime = StartTime;
		Step.PlayRate = PlayRate;
		Step.StartPosition = StartPosition;
		Step.StartPosition1H = StartPosition1H;
		Step.HoldAtPosition = HoldAtPosition;
		Step.StopBlendOut = StopBlendOut;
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

	FknightExecutionBossMove MakeBossMove(float StartTime, float Duration, float TargetBackDistance, float EaseInExponent = 0.f,
		EknightExecutionAirborneMode AirborneMode = EknightExecutionAirborneMode::Keep, float AirborneBlendSeconds = 0.f,
		bool bStartDiveFold = false, bool bStartDiveEffects = false, bool bFinishDiveEffectsOnEnd = false, bool bFaceKnight = true,
		float MeshPitchStart = 0.f, float MeshPitchEnd = 0.f, float MeshRollStart = 0.f, float MeshRollEnd = 0.f,
		float MeshWobbleDegrees = 0.f, float MeshWobbleFrequency = 20.f, float LateralArcOffset = 0.f, float LaunchScreenShockwave = 0.f)
	{
		FknightExecutionBossMove Move;
		Move.StartTime = StartTime;
		Move.Duration = Duration;
		Move.TargetBackDistance = TargetBackDistance;
		Move.EaseInExponent = EaseInExponent;
		Move.LateralArcOffset = LateralArcOffset;
		Move.AirborneMode = AirborneMode;
		Move.AirborneBlendSeconds = AirborneBlendSeconds;
		Move.MeshPitchStart = MeshPitchStart;
		Move.MeshPitchEnd = MeshPitchEnd;
		Move.MeshRollStart = MeshRollStart;
		Move.MeshRollEnd = MeshRollEnd;
		Move.MeshWobbleDegrees = MeshWobbleDegrees;
		Move.MeshWobbleFrequency = MeshWobbleFrequency;
		Move.bStartDiveFold = bStartDiveFold;
		Move.bStartDiveEffects = bStartDiveEffects;
		Move.bFinishDiveEffectsOnEnd = bFinishDiveEffectsOnEnd;
		Move.LaunchScreenShockwave = LaunchScreenShockwave;
		Move.bFaceKnight = bFaceKnight;
		return Move;
	}

	FknightDiveTrail MakeDiveTrail(FName BaseSocket, FName TipSocket, float BaseRatio, float Lifetime, float FadeIn)
	{
		FknightDiveTrail Trail;
		Trail.BaseSocket = BaseSocket;
		Trail.TipSocket = TipSocket;
		Trail.BaseRatio = BaseRatio;
		Trail.Lifetime = Lifetime;
		Trail.FadeIn = FadeIn;
		return Trail;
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

	// 잔향 처형(5컷 + 여운): 수면 강베기 2타(Cut1) → 나이트 쪽으로 돌아서 상승 이륙·후퇴 후 공중에서 날개를 접고 송곳 몸통박치기로 내리꽂는 와이드(Cut2)
	//   → 쇄도하는 몸통박치기를 대기 자세에서 직전 퍼펙트 패링으로 받아 길게 버티는 힘겨루기 측면 미디엄(Cut3)
	//   → 밀쳐 낸 뒤 도약·정점 체공·"/" 사선 막타와 고개 반동 로우앵글 미디엄(Cut4) → 수면으로 무너지는 잔향 와이드(Cut5) → 여운(Finale).
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 잔향 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Janhyang_CutN").
	JanhyangExecution.ExecutionSpotBone = TEXT("head");
	JanhyangExecution.Duration = 9.48f;
	JanhyangExecution.ImpactDelay = 7.94f;
	JanhyangExecution.MontagePlayRate = 1.08f;
	JanhyangExecution.HitStop = 0.16f;
	JanhyangExecution.SlowMotionDilation = 0.32f;
	JanhyangExecution.SlowMotionSeconds = 0.50f;
	JanhyangExecution.ShakeIntensity = 1.45f;
	JanhyangExecution.FlashAlpha = 0.03f;
	JanhyangExecution.FlashDuration = 0.07f;
	// 나이트: 강베기 2타(0.00·0.86)를 끝까지 휘두른 뒤 1.90 몽타주를 부드럽게 내려 자연스러운 기본 대기(Idle) 자세로 이륙·돌진을 지켜본다.
	//   → 몸통박치기가 닿기 0.18초 전(5.23) 대기 자세에서 빠르게 대검을 올려(1.25배속) 충돌 순간(5.41) 정확히 퍼펙트 패링으로 받아 내고 버틴다.
	//   → 7.06 밀쳐 낸 뒤 도약·정점 체공·"/" 사선 막타(AM_Knight_1H_ParryCounter_C).
	JanhyangExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.90f, 1.00f, 0.f, -1.f, -1.f, 0.25f),
		MakeMotionStep(5.23f, 1.25f, 0.f, -1.f, 0.22f),
		MakeMotionStep(7.06f, 0.88f, 0.00f, 0.00f)
	};
	// 보스: 2타 팔로스루가 끝난 Cut2 하드컷(1.90)에 맞춰 나이트 쪽으로 돌아서(bFaceKnight) AM_Janhyang_GetUp을 끝까지 재생하며 수직으로 솟아오른다(선회 튐 없음).
	//   GetUp 끝 포즈와 이음매가 일치하는 3.76에 AM_Janhyang_Dive(0.00부터 1.0배속, 멈춤 없음)를 바로 이어 공중에서 날개를 접고(0.00~1.10) 송곳 다이브로 쇄도한다.
	//   힘겨루기(5.41~7.06) 동안에는 AM_Janhyang_Dive의 자동 루프 구간(Loop)이 그대로 이어져 머리를 숙이지 않은 수평 몸통박치기 자세로 계속 밀고 들어온다.
	//   힘겨루기가 끝나는 순간(6.94)에만 AM_Janhyang_DiveFall(0.80초부터 1.08배속, 1.60초에서 멈춤)로 전환해 나이트에게 밀려나며 날개가 벌어지고 머리를 숙이게 한다.
	//   막타 직후(7.96) 정면 피격 반동(AM_Janhyang_Parried)으로 목이 몸통 안으로 접히지 않고 뒤·위로 젖혀진 뒤,
	//   Cut5 와이드 전환(8.26)에 맞춰 쓰러짐(AM_Janhyang_Down)으로 수면에 무너진다.
	JanhyangExecution.BossMotions = {
		MakeBossMotion(1.90f, 1.25f),
		MakeBossMotion(3.76f, 1.00f, 0.00f, -1.f),
		MakeBossMotion(6.94f, 1.08f, 0.80f, 1.60f),
		MakeBossMotion(7.96f, 1.00f, 0.02f),
		MakeBossMotion(8.26f, 1.15f)
	};
	JanhyangExecution.BossMotions[0].bFaceKnight = true;
	// 보스 이동·공중 고도·돌진 이펙트: 바닥을 박찬 직후(2.15~3.75) 공중으로 솟으며 12.5m 뒤로 후퇴하고,
	//   3.76~4.86 상공에서 날개를 접으며 공기 흡입 예고(DiveCharge)를 켠 뒤,
	//   4.86~5.41 소닉붐·압축 파면·바람 줄기·날개 궤적과 함께 공중에서 지면까지 고속 몸통박치기로 직선 쇄도한다(충돌 순간 돌진 이펙트 정리).
	JanhyangExecution.BossMoves = {
		MakeBossMove(2.15f, 1.60f, 1250.f, 0.f, EknightExecutionAirborneMode::Rise, 1.40f, false, false, false, true),
		MakeBossMove(3.76f, 1.10f, 1250.f, 0.f, EknightExecutionAirborneMode::Keep, 0.f, true, false, false, true),
		MakeBossMove(4.86f, 0.55f, 20.f, 1.45f, EknightExecutionAirborneMode::Descend, 0.55f, false, true, true, true)
	};
	JanhyangExecution.DiveEffects.FoldSocket = TEXT("spine_02");
	JanhyangExecution.DiveEffects.LaunchSocket = TEXT("spine_02");
	JanhyangExecution.DiveEffects.BowSocket = TEXT("head");
	JanhyangExecution.DiveEffects.BowForward = 300.f;
	JanhyangExecution.DiveEffects.SkimHeight = 600.f;
	JanhyangExecution.DiveEffects.ImpactMaxHeight = 800.f;
	JanhyangExecution.DiveEffects.ImpactScreenShockwave = 1.2f;
	JanhyangExecution.DiveEffects.Trails = {
		MakeDiveTrail(TEXT("wing_ray1_03_L"), TEXT("wing_ray1_04_L"), 0.30f, 0.45f, 0.08f),
		MakeDiveTrail(TEXT("wing_ray1_03_R"), TEXT("wing_ray1_04_R"), 0.30f, 0.45f, 0.08f),
		MakeDiveTrail(TEXT("tail_07"), TEXT("tail_08"), 0.30f, 0.45f, 0.08f)
	};
	// 힘겨루기: 송곳 몸통박치기를 퍼펙트 패링으로 받아 낸 순간(5.41)부터 1.65초 동안 수평 몸통박치기 루프 자세를 유지한 채
	//   잔향 본체가 앞으로 강하게 밀고 들어오며(44cm) 진동(6.5cm)과 함께 기수를 힘껏 버티고 날개·몸통을 좌우로 흔든다(Pitch +4.5°, Roll 5.0°).
	//   턱과의 간격(96cm)과 맞물림 축 방향 실시간 턱 추적으로 칼날이 밀착된 상태를 유지하고, 끝(7.06)에는 되밀려 머리를 숙이며 도약 막타로 이어진다.
	JanhyangExecution.Struggle.StartTime = 5.41f;
	JanhyangExecution.Struggle.EndTime = 7.06f;
	JanhyangExecution.Struggle.ContactBone = TEXT("jaw");
	JanhyangExecution.Struggle.ContactStandOff = 96.f;
	JanhyangExecution.Struggle.ApproachSeconds = 0.f;
	JanhyangExecution.Struggle.KnightPushback = 24.f;
	JanhyangExecution.Struggle.PushPeakProgress = 0.65f;
	JanhyangExecution.Struggle.PushEaseExponent = 1.6f;
	JanhyangExecution.Struggle.PushEndAmount = 0.0f;
	JanhyangExecution.Struggle.PushReturnEaseExponent = 2.0f;
	JanhyangExecution.Struggle.TrembleDistance = 4.5f;
	JanhyangExecution.Struggle.TrembleFrequency = 11.f;
	JanhyangExecution.Struggle.TrembleScaleStart = 0.75f;
	JanhyangExecution.Struggle.TrembleScalePeak = 1.3f;
	JanhyangExecution.Struggle.MontageStrain = 0.010f;
	JanhyangExecution.Struggle.SparkEffectScale = 0.52f;
	JanhyangExecution.Struggle.SparkVolume = 0.16f;
	JanhyangExecution.Struggle.SparkInterval = 0.32f;
	JanhyangExecution.Struggle.SparkIntervalEndScale = 0.60f;
	JanhyangExecution.Struggle.SparkIntervalJitter = 0.35f;
	JanhyangExecution.Struggle.SparkScaleJitter = 0.35f;
	JanhyangExecution.Struggle.SparkShake = 0.08f;
	JanhyangExecution.Struggle.BossPushDistance = 44.f;
	JanhyangExecution.Struggle.BossTrembleDistance = 6.5f;
	JanhyangExecution.Struggle.BossPitchStrain = 4.5f;
	JanhyangExecution.Struggle.BossRollThrash = 5.0f;
	JanhyangExecution.Struggle.BossThrashFrequency = 3.2f;
	// 타격: 강베기 2타(0.46·1.36) → 2.00 이륙(물보라·포효) → 4.86 송곳 다이브 출발 파열음·흔들림
	//   → 5.23 직전 패링 가드 올리기 → 5.41 몸통박치기 퍼펙트 패링(패링 섬광·히트스톱·짧은 슬로모션·강철 패링 울림과 힘겨루기 음향 베드)
	//   → 7.06 밀쳐 내기 → 7.51 도약 정점 체공 슬로모션(0.42배·0.55초)
	//   → 7.94 "/" 사선 막타가 턱에 박히는 순간 음파 폭발과 히트스톱·슬로모션. 어두운 밤 배경에서 화면이 뿌옇게 바래지 않게 섬광 세기를 낮춘다.
	JanhyangExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.07f, 0.65f, 0.16f, 0.52f, 0.03f, 0.07f, 1.45f, 0.75f, false, true),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.72f, 0.04f, 0.07f, 1.60f, 0.90f, false, true),
		MakeImpactEvent(2.00f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.12f, 1.00f, 0.50f, false, false),
		MakeImpactEvent(4.86f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.00f, 1.00f, false, false),
		MakeImpactEvent(5.23f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(5.41f, 0.12f, 0.38f, 0.24f, 0.85f, 0.03f, 0.07f, 1.80f, 1.00f, false, true),
		MakeImpactEvent(7.06f, 0.06f, 1.f, 0.f, 0.95f, 0.04f, 0.07f, 1.85f, 1.00f, false, true),
		MakeImpactEvent(7.51f, 0.f, 0.42f, 0.55f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(7.94f, 0.16f, 0.32f, 0.50f, 1.45f, 0.03f, 0.07f, 1.25f, 0.55f, false, true)
	};
	// 컷: 0.00 강베기 2타(Cut1) → 1.90 이륙·후퇴·날개 접기·송곳 다이브 출발 로우앵글 와이드(Cut2)
	//   → 5.18 쇄도하는 몸통박치기 직전 퍼펙트 패링·힘겨루기 측면 미디엄(Cut3)
	//   → 7.06 밀쳐 내기·도약 체공·"/" 사선 막타·고개 반동 로우앵글 미디엄(Cut4) → 8.26 수면으로 무너지는 잔향 와이드(Cut5).
	JanhyangExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-32.f, 1.55f, -0.05f, -0.1f, 46.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.18f)),
		MakeCut(1.90f, MakeDefaultShot(-26.f, 1.35f, 0.1f, -0.08f, 58.f, 0.2f, 0.f, 0.3f, true, 0.60f, 0.04f)),
		MakeCut(5.18f, MakeDefaultShot(-80.f, 1.55f, 0.08f, -0.10f, 56.f, 0.35f, 0.f, 0.3f, true, 0.55f, 0.08f)),
		MakeCut(7.06f, MakeDefaultShot(-68.f, 1.75f, 0.12f, -0.04f, 56.f, 0.35f, 0.f, 0.3f, true, 0.45f, 0.06f)),
		MakeCut(8.26f, MakeDefaultShot(-48.f, 2.2f, 0.4f, -0.05f, 56.f, 0.35f, 0.f, 0.4f, true, 0.26f, -0.06f))
	};
	// 보스 반응: 두 강베기에 움찔·비명, 밀쳐지는 순간 아주 짧게 움찔한다.
	//   막타(7.94)는 마주 선 방향에서 목 뼈에 강한 물리 충격을 주면 히트스톱 중 머리가 가슴 쪽으로 접혀 들어가므로 물리 킥을 끄고,
	//   정면 피격 몽타주(AM_Janhyang_Parried)와 움찔·사망 비명으로 자연스러운 상향 반동을 만든다.
	JanhyangExecution.BossPhysicsBone = TEXT("neck_01");
	JanhyangExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.45f, 0.55f),
		MakeBossReaction(1.36f, 0.60f, 0.65f),
		MakeBossReaction(7.06f, 0.10f, 0.25f),
		MakeBossReaction(7.94f, 0.65f, 0.70f, true)
	};
	// 여운: 몸부림치는 잔향은 컷 쪽(Yaw 음수)으로 날개·꼬리를 휘두르며 다가와 그쪽 카메라를 가린다.
	//   여운만 반대쪽(Yaw 양수) 높은 자리에서 내려다봐 멀어져 가는 몸부림을 나이트와 함께 담는다(구도는 "Exec_Janhyang_Finale").
	JanhyangExecution.FinaleSeconds = 2.4f;
	JanhyangExecution.FinaleShot = MakeDefaultShot(24.f, 2.0f, 0.1f, 0.2f, 56.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanhyangExecution.FinaleSlowMotionDilation = 0.6f;
	JanhyangExecution.FinaleSlowMotionSeconds = 0.5f;

	// 흑관 처형(6컷 + 여운): 외갑 강베기 2타(Cut1) → 몸을 일으켜 고개를 높이 치켜드는 흑관을 대기 자세로 올려다보는 로우앵글 와이드(Cut2)
	//   → 입에서 쏜 화염구를 닿기 직전 퍼펙트 패링으로 받아 버티는 측면 미디엄(Cut3) → 화염구를 얼굴로 쳐 보내 폭발·무너짐 와이드(Cut4)
	//   → 3.2m 양손 수직 도약·정점 체공·쓰러진 머리 분쇄 로우앵글 미디엄(Cut5) → 분쇄 직후 전신 와이드(Cut6) → 여운(Finale).
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 흑관 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Heukgwan_CutN").
	HeukgwanExecution.ExecutionSpotBone = TEXT("head");
	HeukgwanExecution.Duration = 8.35f;
	HeukgwanExecution.ImpactDelay = 6.59f;
	HeukgwanExecution.MontagePlayRate = 0.88f;
	HeukgwanExecution.HitStop = 0.18f;
	HeukgwanExecution.SlowMotionDilation = 0.32f;
	HeukgwanExecution.SlowMotionSeconds = 0.58f;
	HeukgwanExecution.ShakeIntensity = 1.50f;
	HeukgwanExecution.FlashAlpha = 0.0f;
	HeukgwanExecution.FlashDuration = 0.08f;
	// 나이트: 강베기 2타(0.00·0.86)를 끝까지 휘두른 뒤 1.85 몽타주를 부드럽게 내려 자연스러운 기본 대기(Idle) 자세로 기상·발사를 지켜본다.
	//   → 화염구가 닿기 0.18초 전(3.63) 대기 자세에서 빠르게 대검을 올려(1.25배속) 도착 순간(3.81) 정확히 퍼펙트 패링으로 받아 내고 버틴다.
	//   → 4.55 칼에 막힌 화염구를 강베기(Heavy_2, 휘두르기 직전 0.30초부터)로 쳐 올려 흑관 얼굴로 되돌려 보낸다.
	//   → 5.70 무너진 머리 앞에서 양손 수직 도약 분쇄(AM_Knight_Execution_VerticalCrush, 0.88배속, 정점 체공 후 6.59 머리 앞 수직 강타).
	HeukgwanExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.85f, 1.00f, 0.f, -1.f, -1.f, 0.25f),
		MakeMotionStep(3.63f, 1.25f, 0.f, -1.f, 0.22f),
		MakeMotionStep(4.55f, 1.00f, 0.30f, 0.30f),
		MakeMotionStep(5.70f, 0.88f, 0.f, 0.f)
	};
	// 무너진 흑관 머리는 처음 쓰러져 있던 자리보다 나이트 쪽으로 약 0.6m 더 다가와 놓인다. 타격 자리에서 그대로 뛰면 도약 정점에서
	// 머리 위에 올라선 것처럼 보여, 도약 스텝은 Cut5 하드컷과 함께 0.6m 물러선 자리에서 시작한다.
	HeukgwanExecution.MotionSteps[5].StandBackDistance = 60.f;
	// 보스: 2타 팔로스루 뒤 Cut2 하드컷(1.85)에 맞춰 몸을 일으키고(AM_Heukgwan_GetUp), 2.53 고개를 높이 치켜들었다가 입에서 화염구를 내쏘는 자세
	//   (AM_Heukgwan_BreathShot, 1.40배속)의 발사 순간(0.90, 약 0.83초 뒤인 3.36)에 멈춘다. 이 몽타주 자체의 화염구(0.96)와 바닥 불길(1.05)은
	//   나이트를 비켜 바닥으로 떨어지므로 그 전에 멈추고, 칼로 날아오는 화염구는 Projectiles로 띄운다(입 충전 불빛·발사음은 몽타주 그대로 난다).
	//   되돌아간 화염구가 얼굴에서 터지면(4.98) 고개를 휘청이며 무너져(AM_Heukgwan_Down, 0.10초부터) 머리가 나이트 앞 바닥으로 내려온다.
	HeukgwanExecution.BossMotions = {
		MakeBossMotion(1.85f, 1.15f),
		MakeBossMotion(2.53f, 1.40f, 0.f, 0.90f),
		MakeBossMotion(5.00f, 1.20f, 0.10f)
	};
	// 힘겨루기: 화염구를 퍼펙트 패링으로 받아 낸 순간(3.81)부터 칼에 막힌 화염구에 밀렸다가(구간 60%) 끝(4.55)에 버텨 내고 강베기로 쳐 낸다.
	//   맞물린 보스 부위가 없어 자리는 옮기지 않고 밀리기만 하며, 불꽃은 칼날 가운데(화염구가 막힌 자리)에서 촘촘히 튄다.
	//   멈춘 BreathShot도 흔들림만큼 앞뒤로 움직이므로 몽타주 화염구(0.96) 전에 머물도록 흔들림을 작게 둔다.
	HeukgwanExecution.Struggle.StartTime = 3.81f;
	HeukgwanExecution.Struggle.EndTime = 4.55f;
	HeukgwanExecution.Struggle.ContactBone = NAME_None;
	HeukgwanExecution.Struggle.ContactStandOff = 0.f;
	HeukgwanExecution.Struggle.ApproachSeconds = 0.f;
	HeukgwanExecution.Struggle.KnightPushback = 32.f;
	HeukgwanExecution.Struggle.PushPeakProgress = 0.60f;
	HeukgwanExecution.Struggle.PushEaseExponent = 1.4f;
	HeukgwanExecution.Struggle.PushEndAmount = 0.20f;
	HeukgwanExecution.Struggle.PushReturnEaseExponent = 2.0f;
	HeukgwanExecution.Struggle.TrembleDistance = 4.0f;
	HeukgwanExecution.Struggle.TrembleFrequency = 12.f;
	HeukgwanExecution.Struggle.TrembleScaleStart = 0.90f;
	HeukgwanExecution.Struggle.TrembleScalePeak = 1.4f;
	HeukgwanExecution.Struggle.MontageStrain = 0.012f;
	HeukgwanExecution.Struggle.SparkEffectScale = 0.45f;
	HeukgwanExecution.Struggle.SparkVolume = 0.16f;
	HeukgwanExecution.Struggle.SparkInterval = 0.13f;
	HeukgwanExecution.Struggle.SparkIntervalEndScale = 0.70f;
	HeukgwanExecution.Struggle.SparkIntervalJitter = 0.35f;
	HeukgwanExecution.Struggle.SparkScaleJitter = 0.35f;
	HeukgwanExecution.Struggle.SparkShake = 0.10f;
	// 투사체: 3.36 흑관 입에서 쏜 화염구가 0.45초 동안 살짝 휘며 날아와 3.81 나이트 칼에 부딪히고(퍼펙트 패링 섬광), 0.87초 동안 칼에 막혀 버틴다.
	//   4.68 강베기에 튕겨(칼날 섬광) 흑관 머리로 0.30초 만에 되날아가 4.98 얼굴에서 크게 터진다(화염구 착탄 폭발).
	// 보스 배율 화염구(ShotBall)는 입자 크기가 월드 단위로 고정돼 배율을 줄여도 나이트를 통째로 덮어, 날아가는 화염구는 몽타주 입 불빛과 같은
	//   작은 입 충전 불빛(BreathCharge)을 쓴다(이펙트는 BP_Knight에서 정한다). 되돌아가는 화염구는 배율을 약간 키워 궤적이 또렷하게 보이게 한다.
	HeukgwanExecution.Projectiles.SetNum(2);
	HeukgwanExecution.Projectiles[0].StartTime = 3.36f;
	HeukgwanExecution.Projectiles[0].FlightSeconds = 0.45f;
	HeukgwanExecution.Projectiles[0].HoldSeconds = 0.87f;
	HeukgwanExecution.Projectiles[0].BossSocket = TEXT("mouth");
	HeukgwanExecution.Projectiles[0].bFromBlade = false;
	HeukgwanExecution.Projectiles[0].ArcHeight = 40.f;
	HeukgwanExecution.Projectiles[0].EffectScale = 1.0f;
	HeukgwanExecution.Projectiles[0].LaunchEffectScale = 1.0f;
	HeukgwanExecution.Projectiles[0].ArrivalEffectScale = 1.35f;
	HeukgwanExecution.Projectiles[1].StartTime = 4.68f;
	HeukgwanExecution.Projectiles[1].FlightSeconds = 0.30f;
	HeukgwanExecution.Projectiles[1].HoldSeconds = 0.f;
	HeukgwanExecution.Projectiles[1].BossSocket = TEXT("head");
	HeukgwanExecution.Projectiles[1].bFromBlade = true;
	HeukgwanExecution.Projectiles[1].ArcHeight = 40.f;
	HeukgwanExecution.Projectiles[1].EffectScale = 1.35f;
	HeukgwanExecution.Projectiles[1].LaunchEffectScale = 0.70f;
	HeukgwanExecution.Projectiles[1].ArrivalEffectScale = 1.15f;
	// 타격: 강베기 2타(0.46·1.36) → 2.03 일어서는 흑관의 울부짖음(지면 충격파)
	//   → 3.36 화염구 발사(흔들림) → 3.63 직전 패링 가드 올리기 → 3.81 화염구 퍼펙트 패링(히트스톱·짧은 슬로모션·금속 파열음·발치 먼지)
	//   → 4.68 강베기로 화염구를 쳐 내는 순간 → 4.98 되돌아간 화염구가 얼굴에서 터지는 순간(폭발은 투사체 도착 이펙트)
	//   → 5.73 수직 도약(나이트 발치 먼지) → 6.21 공중 정점 짧은 체공(0.55배·0.30초) → 6.59 머리 수직 분쇄·대검 파열 스파크·비늘 파편.
	// 분쇄는 보라 브레스·루핑 차지 대신 단발 대검 처형 스파크(ExecutionSpark)와 흑관 비늘 파편(HitScale)을 써서
	// 마지막 일격 뒤에 입 앞 브레스 불길이 남지 않게 하고, 어두운 동굴 배경에서 화면이 뿌옇게 바래지 않게 섬광 세기를 낮춘다.
	HeukgwanExecution.Impacts = {
		MakeImpactEvent(0.46f, 0.08f, 0.62f, 0.16f, 0.65f, 0.02f, 0.06f, 1.55f, 0.55f, false, true),
		MakeImpactEvent(1.36f, 0.09f, 0.55f, 0.22f, 0.75f, 0.02f, 0.06f, 1.60f, 0.65f, false, true),
		MakeImpactEvent(2.03f, 0.f, 1.f, 0.f, 0.70f, 0.f, 0.14f, 1.00f, 0.50f, false, false),
		MakeImpactEvent(3.36f, 0.f, 1.f, 0.f, 0.40f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(3.63f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(3.81f, 0.12f, 0.40f, 0.22f, 0.90f, 0.02f, 0.06f, 1.f, 0.50f, true, false),
		MakeImpactEvent(4.68f, 0.06f, 1.f, 0.f, 0.70f, 0.02f, 0.06f, 1.f, 0.50f, true, false),
		MakeImpactEvent(4.98f, 0.10f, 0.50f, 0.25f, 1.10f, 0.02f, 0.06f, 1.f, 1.f, false, false),
		MakeImpactEvent(5.73f, 0.05f, 1.f, 0.f, 0.50f, 0.f, 0.12f, 0.42f, 0.30f, true, false),
		MakeImpactEvent(6.21f, 0.f, 0.55f, 0.30f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(6.59f, 0.18f, 0.32f, 0.58f, 1.50f, 0.00f, 0.08f, 2.85f, 3.00f, false, true)
	};
	// 컷: 0.00 강베기 2타(Cut1) → 1.85 일어서며 고개를 치켜드는 흑관 로우앵글 와이드(Cut2) → 3.36 화염구 발사·직전 퍼펙트 패링 측면(Cut3)
	//   → 4.68 화염구를 쳐 내 얼굴 폭발·무너짐 와이드(Cut4) → 5.70 3.2m 수직 도약·머리 분쇄(Cut5) → 7.07 분쇄 직후 와이드(Cut6).
	HeukgwanExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-42.f, 2.15f, -0.22f, -0.42f, 56.f, 0.25f, 0.22f, 0.3f, true, 0.50f, 0.05f)),
		MakeCut(1.85f, MakeDefaultShot(-10.f, 1.80f, -0.10f, -0.30f, 58.f, 0.25f, 0.f, 0.3f, true, 0.55f, 0.04f)),
		MakeCut(3.36f, MakeDefaultShot(-62.f, 1.55f, -0.30f, -0.45f, 54.f, 0.25f, 0.f, 0.3f, true, 0.60f, 0.06f)),
		MakeCut(4.68f, MakeDefaultShot(-52.f, 2.30f, 0.05f, -0.35f, 58.f, 0.30f, 0.f, 0.3f, true, 0.35f, -0.04f)),
		MakeCut(5.70f, MakeDefaultShot(-64.f, 1.80f, -0.18f, -0.35f, 56.f, 0.25f, 0.f, 0.3f, true, 0.45f, 0.06f)),
		MakeCut(7.07f, MakeDefaultShot(-45.f, 2.55f, 0.1f, -0.35f, 58.f, 0.35f, 0.f, 0.4f, true, 0.24f, -0.06f))
	};
	// 보스 반응: 외갑 강베기에 움찔·신음, 4.98 얼굴에서 터진 화염구에 목·머리를 뒤·위로 젖히며 비명, 6.59 정수리 수직 분쇄에 머리가 바닥 아래로 파묻히지 않는 선에서 바닥으로 강하게 처박는다.
	HeukgwanExecution.BossPhysicsBone = TEXT("neck_02");
	HeukgwanExecution.BossReactions = {
		MakeBossReaction(0.46f, 0.55f, 0.65f),
		MakeBossReaction(1.36f, 0.60f, 0.65f),
		MakeBossReaction(4.98f, 0.70f, 0.80f, false, 700.f, 0.60f, 0.70f, 0.80f),
		MakeBossReaction(6.59f, 0.90f, 0.95f, true, 900.f, -0.60f, 0.72f, 0.75f)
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
	StopExecutionProjectiles();
	TriggeredProjectileFlags.Init(false, Profile.Projectiles.Num());
	StopBossMoves(false);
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
	BossStartLocation = Monster.GetActorLocation();
	BossBackDirection = (BossStartLocation - Player.GetActorLocation()).GetSafeNormal2D();
	if (BossBackDirection.IsNearlyZero())
	{
		BossBackDirection = Player.GetActorForwardVector().GetSafeNormal2D();
	}
	RuntimeDiveEffects = Profile.DiveEffects;
	ApplyPlayerProtection(true, true);
	if (Profile.MotionSteps.IsEmpty())
	{
		PlayMontageSafe(Player, SelectStanceMontage(Player, Profile.Montage2H, Profile.Montage1H), Profile.MontagePlayRate);
	}
	AdvanceExecutionTimeline(0.0, 0.f);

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
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: execution start on %s [profile %s, %d steps, %d boss motions, %d impacts, %d projectiles, %d cuts, struggle %.2f~%.2fs, %.2fs]"),
		*Monster.GetName(), *ProfileName.ToString(), Profile.MotionSteps.Num(), Profile.BossMotions.Num(), Profile.Impacts.Num(), Profile.Projectiles.Num(),
		Profile.Cuts.Num(), Profile.Struggle.StartTime, Profile.Struggle.EndTime, Profile.Duration);
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionTimeline(double Elapsed, float DeltaTime)
{
	// 몽타주를 먼저 바꾼 뒤 보스 이동·고도·돌진 이펙트를 갱신하고, 그 위치에 맞춰 힘겨루기 자리·흔들림과 멈춘 몽타주를 붙잡는다.
	// 투사체는 도착 순간의 타격(Impacts)보다 먼저 옮겨, 같은 시각의 히트스톱·흔들림이 도착한 자리와 맞게 한다.
	AdvanceExecutionMotion(Elapsed);
	AdvanceBossMotions(Elapsed);
	AdvanceBossMoves(Elapsed, DeltaTime);
	AdvanceStruggle(Elapsed);
	UpdateMontageHolds();
	AdvanceExecutionProjectiles(Elapsed);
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
	// 쓰러진 자세에서 머리가 몸통 뒤에 놓인 보스는 나이트가 등 뒤에 있으므로, 서서 하는 몽타주 전에 몸을 나이트 쪽으로 돌려세운다.
	// 하드컷과 같은 시각에 돌려 도는 순간이 화면에 보이지 않게 한다(컷은 이 함수 뒤에 바뀌어 새 컷의 구도는 돌아선 몸을 기준으로 잡힌다).
	if (Motion.bFaceKnight)
	{
		if (const APawn* const Player = SequencePlayer.Get())
		{
			FVector ToKnight = Player->GetActorLocation() - Monster->GetActorLocation();
			ToKnight.Z = 0.f;
			if (!ToKnight.IsNearlyZero())
			{
				const float OldYaw = Monster->GetActorRotation().Yaw;
				Monster->SetActorRotation(FRotator(0.f, ToKnight.Rotation().Yaw, 0.f), ETeleportType::TeleportPhysics);
				UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss motion %d faced the knight (yaw %.0f -> %.0f)"),
					BestIndex + 1, OldYaw, Monster->GetActorRotation().Yaw);
			}
		}
	}
	const float Length = Motion.Montage->GetPlayLength();
	if (Anim->Montage_Play(Motion.Montage, Motion.PlayRate, EMontagePlayReturnType::MontageLength, FMath::Clamp(Motion.StartPosition, 0.f, Length)) <= 0.f)
	{
		UE_LOG(LogknightCombat, Warning, TEXT("final ultimate execution: boss motion %d (%s) did not play on %s"),
			BestIndex + 1, *GetNameSafe(Motion.Montage), *Monster->GetName());
		return;
	}
	if (FAnimMontageInstance* const Instance = Anim->GetActiveInstanceForMontage(Motion.Montage))
	{
		if (Motion.bDisableRootMotion)
		{
			Instance->PushDisableRootMotion();
		}
		if (Motion.HoldAtPosition >= 0.f)
		{
			// 멈춤 위치에 닿기 전에 빠른 배속으로 자동 블렌드 아웃이 먼저 발동해 자세가 풀리지 않게 끈다.
			Instance->bEnableAutoBlendOut = false;
		}
	}
	ActiveBossMontage = Motion.Montage.Get();
	BossHoldPosition = Motion.HoldAtPosition >= 0.f ? FMath::Min(Motion.HoldAtPosition, FMath::Max(0.f, Length - 0.05f)) : -1.f;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss motion %d/%d (%s, rate=%.2f from %.2fs, hold %.2fs, t=%.2fs)"),
		BestIndex + 1, Motions.Num(), *Motion.Montage->GetName(), Motion.PlayRate, Motion.StartPosition, BossHoldPosition, Elapsed);
}

void UknightFinalUltimateExecutionComponent::AdvanceBossMoves(double Elapsed, float DeltaTime)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->BossMoves.IsEmpty())
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const APawn* const Player = SequencePlayer.Get();
	UWorld* const World = GetWorld();
	if (!Monster || !Player || !World)
	{
		return;
	}
	const TArray<FknightExecutionBossMove>& Moves = ActiveExecutionProfile->BossMoves;
	int32 BestIndex = INDEX_NONE;
	float BestStartTime = -1.f;
	for (int32 Index = 0; Index < Moves.Num(); ++Index)
	{
		if (Moves[Index].StartTime <= Elapsed + 0.001 && Moves[Index].StartTime >= BestStartTime)
		{
			BestIndex = Index;
			BestStartTime = Moves[Index].StartTime;
		}
	}
	if (BestIndex == INDEX_NONE)
	{
		return;
	}
	const FknightExecutionBossMove& Move = Moves[BestIndex];
	if (BestIndex != ActiveBossMoveIndex)
	{
		if (ActiveBossMoveIndex != INDEX_NONE && !bBossMoveFinished && Moves.IsValidIndex(ActiveBossMoveIndex)
			&& Moves[ActiveBossMoveIndex].bFinishDiveEffectsOnEnd && bDiveEffectsActive)
		{
			RuntimeDiveEffects.FinishDive(*Monster, false);
			bDiveEffectsActive = false;
		}
		ActiveBossMoveIndex = BestIndex;
		bBossMoveFinished = false;
		MoveStartBackDistance = CurrentBossBackDistance;
		MoveStartTime = Move.StartTime;
		MoveDuration = Move.Duration;

		// 뒤로 물러나는 자리가 아레나 벽·절벽에 닿지 않도록 수평 스윕으로 안전한 최대 거리를 구한다.
		float SafeTargetBack = Move.TargetBackDistance;
		if (!BossBackDirection.IsNearlyZero() && FMath::Abs(SafeTargetBack) > 1.f)
		{
			const FVector StartProbe = BossStartLocation + FVector(0.f, 0.f, 300.f);
			const FVector EndProbe = StartProbe + BossBackDirection * SafeTargetBack;
			FCollisionQueryParams WallParams(SCENE_QUERY_STAT(KnightExecutionBossMoveWall), false, Monster);
			WallParams.AddIgnoredActor(Player);
			FHitResult WallHit;
			if (World->SweepSingleByObjectType(WallHit, StartProbe, EndProbe, FQuat::Identity,
				FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(200.f), WallParams)
				&& !WallHit.bStartPenetrating)
			{
				const float Sign = SafeTargetBack >= 0.f ? 1.f : -1.f;
				SafeTargetBack = Sign * FMath::Max(0.f, WallHit.Distance - 240.f);
			}
		}
		MoveEndBackDistance = SafeTargetBack;

		if (Move.AirborneMode != EknightExecutionAirborneMode::Keep)
		{
			if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
			{
				const float Blend = Move.AirborneBlendSeconds > 0.f ? Move.AirborneBlendSeconds : FMath::Max(Move.Duration, 0.1f);
				Hover->SetAirborne(Move.AirborneMode == EknightExecutionAirborneMode::Rise, Blend);
				bBossAirborneModified = true;
			}
		}
		if (Move.bStartDiveFold)
		{
			RuntimeDiveEffects.StartFold(*Monster);
			bDiveEffectsActive = true;
		}
		const bool bUsesAttitude = !FMath::IsNearlyZero(Move.MeshPitchStart) || !FMath::IsNearlyZero(Move.MeshPitchEnd)
			|| !FMath::IsNearlyZero(Move.MeshRollStart) || !FMath::IsNearlyZero(Move.MeshRollEnd) || Move.MeshWobbleDegrees > 0.f;
		if (bUsesAttitude && !bBossMeshTiltModified)
		{
			if (const USkeletalMeshComponent* const BossMesh = Monster->GetMesh())
			{
				BossBaseMeshRelativeQuat = BossMesh->GetRelativeRotation().Quaternion();
				bBossMeshTiltModified = true;
				CurrentBossMeshPitch = 0.f;
				CurrentBossMeshRoll = 0.f;
			}
		}
		if (Move.bStartDiveEffects || Move.LaunchScreenShockwave > 0.f)
		{
			const USkeletalMeshComponent* const BossMesh = Monster->GetMesh();
			const FVector HeadLoc = BossMesh && BossMesh->DoesSocketExist(TEXT("head"))
				? BossMesh->GetSocketLocation(TEXT("head"))
				: Monster->GetActorLocation();
			if (Move.bStartDiveEffects)
			{
				const FVector TargetLoc = Player->GetActorLocation() + FVector(0.f, 0.f, 150.f);
				FVector DiveDir = (TargetLoc - HeadLoc).GetSafeNormal();
				if (DiveDir.IsNearlyZero())
				{
					DiveDir = -BossBackDirection;
				}
				RuntimeDiveEffects.StartDive(*Monster, DiveDir);
				bDiveEffectsActive = true;
			}
			if (Move.LaunchScreenShockwave > 0.f)
			{
				UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(World, HeadLoc, Move.LaunchScreenShockwave);
			}
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss move %d/%d (back %.0f -> %.0fcm over %.2fs, air=%d, pitch=%.0f->%.0f, t=%.2fs)"),
			BestIndex + 1, Moves.Num(), MoveStartBackDistance, MoveEndBackDistance, MoveDuration, static_cast<int32>(Move.AirborneMode),
			Move.MeshPitchStart, Move.MeshPitchEnd, Elapsed);
	}

	const float Alpha = MoveDuration > 0.f ? FMath::Clamp((static_cast<float>(Elapsed) - MoveStartTime) / MoveDuration, 0.f, 1.f) : 1.f;
	float T = Alpha;
	if (Move.EaseInExponent <= 0.01f)
	{
		T = FMath::SmoothStep(0.f, 1.f, Alpha);
	}
	else if (!FMath::IsNearlyEqual(Move.EaseInExponent, 1.f, 0.01f))
	{
		T = FMath::Pow(Alpha, Move.EaseInExponent);
	}
	CurrentBossBackDistance = FMath::Lerp(MoveStartBackDistance, MoveEndBackDistance, T);
	if (!BossBackDirection.IsNearlyZero())
	{
		FVector NewLoc = BossStartLocation + BossBackDirection * CurrentBossBackDistance;
		if (!FMath::IsNearlyZero(Move.LateralArcOffset))
		{
			const FVector ForwardToKnight = -BossBackDirection;
			const FVector RightDir = FVector::CrossProduct(FVector::UpVector, ForwardToKnight).GetSafeNormal2D();
			NewLoc += RightDir * (Move.LateralArcOffset * FMath::Sin(UE_PI * T));
		}
		NewLoc.Z = Monster->GetActorLocation().Z;
		Monster->SetActorLocation(NewLoc, false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (Move.bFaceKnight)
	{
		FVector ToKnight = Player->GetActorLocation() - Monster->GetActorLocation();
		ToKnight.Z = 0.f;
		if (!ToKnight.IsNearlyZero())
		{
			Monster->SetActorRotation(FRotator(0.f, ToKnight.Rotation().Yaw, 0.f), ETeleportType::TeleportPhysics);
		}
	}
	// 비행·급강하 구간에서는 메시의 기수 각도(Pitch)·뱅크(Roll)·공력 진동을 액터 로컬 축으로 합성해 수평 미끄러짐 없이 역동적으로 내리꽂는다.
	if (bBossMeshTiltModified)
	{
		if (USkeletalMeshComponent* const BossMesh = Monster->GetMesh())
		{
			const float TargetPitch = FMath::Lerp(Move.MeshPitchStart, Move.MeshPitchEnd, Alpha);
			const float TargetRoll = FMath::Lerp(Move.MeshRollStart, Move.MeshRollEnd, Alpha);
			if (Alpha >= 1.f || DeltaTime <= 0.f)
			{
				CurrentBossMeshPitch = TargetPitch;
				CurrentBossMeshRoll = TargetRoll;
			}
			else
			{
				const float BlendSpeed = FMath::Max(Move.MeshAttitudeBlendSpeed, 1.f);
				CurrentBossMeshPitch = FMath::FInterpTo(CurrentBossMeshPitch, TargetPitch, DeltaTime, BlendSpeed);
				CurrentBossMeshRoll = FMath::FInterpTo(CurrentBossMeshRoll, TargetRoll, DeltaTime, BlendSpeed);
			}
			const float WobbleEnv = FMath::Sin(Alpha * UE_PI);
			const float MoveElapsed = FMath::Max(static_cast<float>(Elapsed) - MoveStartTime, 0.f);
			const float WobblePitch = Move.MeshWobbleDegrees * 0.45f * WobbleEnv * FMath::Sin(2.f * UE_PI * Move.MeshWobbleFrequency * MoveElapsed);
			const float WobbleRoll = Move.MeshWobbleDegrees * WobbleEnv * FMath::Cos(2.f * UE_PI * Move.MeshWobbleFrequency * 1.17f * MoveElapsed);
			const FQuat TiltQuat = FRotator(CurrentBossMeshPitch + WobblePitch, 0.f, CurrentBossMeshRoll + WobbleRoll).Quaternion();
			BossMesh->SetRelativeRotation((TiltQuat * BossBaseMeshRelativeQuat).Rotator());
		}
	}
	if (bDiveEffectsActive && DeltaTime > 0.f)
	{
		RuntimeDiveEffects.Tick(*Monster, DeltaTime);
	}
	if (Alpha >= 1.f && !bBossMoveFinished)
	{
		bBossMoveFinished = true;
		if (Move.bFinishDiveEffectsOnEnd && bDiveEffectsActive)
		{
			RuntimeDiveEffects.FinishDive(*Monster, false);
			bDiveEffectsActive = false;
		}
	}
}

void UknightFinalUltimateExecutionComponent::StopBossMoves(bool bRestoreAirborne)
{
	if (bDiveEffectsActive)
	{
		RuntimeDiveEffects.Stop(true);
		bDiveEffectsActive = false;
	}
	if (AknightMonsterCharacterBase* const Monster = SequenceBoss.Get())
	{
		if (bBossMeshTiltModified)
		{
			if (USkeletalMeshComponent* const BossMesh = Monster->GetMesh())
			{
				BossMesh->SetRelativeRotation(BossBaseMeshRelativeQuat.Rotator());
			}
		}
		if (bRestoreAirborne && bBossAirborneModified)
		{
			if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
			{
				Hover->SetAirborne(false, 0.25f);
			}
		}
	}
	ActiveBossMoveIndex = INDEX_NONE;
	BossStartLocation = FVector::ZeroVector;
	BossBackDirection = FVector::ZeroVector;
	CurrentBossBackDistance = 0.f;
	MoveStartBackDistance = 0.f;
	MoveEndBackDistance = 0.f;
	MoveStartTime = 0.f;
	MoveDuration = 0.f;
	bBossMoveFinished = false;
	bBossAirborneModified = false;
	BossBaseMeshRelativeQuat = FQuat::Identity;
	bBossMeshTiltModified = false;
	CurrentBossMeshPitch = 0.f;
	CurrentBossMeshRoll = 0.f;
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
		StruggleBossAnchor = Monster->GetActorLocation();
		StruggleContactAnchor = bHasContact ? BossMesh->GetSocketLocation(Struggle.ContactBone) : StruggleAnchor;
		if ((!FMath::IsNearlyZero(Struggle.BossPitchStrain) || Struggle.BossRollThrash > 0.f) && BossMesh)
		{
			StruggleBossBaseMeshQuat = BossMesh->GetRelativeRotation().Quaternion();
			bStruggleBossTiltModified = true;
		}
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
		if (bStruggleBossTiltModified)
		{
			if (USkeletalMeshComponent* const MutableBossMesh = Monster->GetMesh())
			{
				MutableBossMesh->SetRelativeRotation(StruggleBossBaseMeshQuat.Rotator());
			}
			bStruggleBossTiltModified = false;
		}
		bStruggleFinished = true;
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: struggle break (t=%.2fs)"), Time);
		return;
	}

	// PushPeakProgress까지는 보스 힘에 점점 깊게 밀리며 떨림이 커지고, 그 뒤 역전해 되밀어 내며 EndTime의 밀쳐 내기로 이어진다.
	// 매 프레임 보스 본체의 밀어붙임·몸부림을 먼저 적용한 뒤 보스 접점(입)의 실시간 위치를 따라가 칼날과 턱 사이에 틈이 벌어지지 않게 한다.
	const float Progress = FMath::Clamp((Time - Struggle.StartTime) / (Struggle.EndTime - Struggle.StartTime), 0.f, 1.f);
	const float PeakProgress = FMath::Clamp(Struggle.PushPeakProgress, 0.05f, 0.95f);
	const float Push = Progress < PeakProgress
		? FMath::InterpEaseOut(0.f, 1.f, Progress / PeakProgress, FMath::Max(Struggle.PushEaseExponent, 1.f))
		: FMath::Lerp(1.f, Struggle.PushEndAmount, FMath::InterpEaseIn(0.f, 1.f, (Progress - PeakProgress) / (1.f - PeakProgress),
			FMath::Max(Struggle.PushReturnEaseExponent, 1.f)));
	const float TrembleScale = FMath::Lerp(Struggle.TrembleScaleStart, Struggle.TrembleScalePeak, FMath::Clamp(Push, 0.f, 1.f));
	const float Tremble = FMath::Sin(2.f * UE_PI * Struggle.TrembleFrequency * (Time - Struggle.StartTime)) * TrembleScale;
	StrugglePress = Push + Struggle.MontageTremble * Tremble;

	if (Struggle.BossPushDistance > 0.f || Struggle.BossTrembleDistance > 0.f)
	{
		const float BossOffset = Struggle.BossPushDistance * Push + Struggle.BossTrembleDistance * Tremble;
		FVector BossTarget = StruggleBossAnchor + StruggleOutward * BossOffset;
		BossTarget.Z = Monster->GetActorLocation().Z;
		Monster->SetActorLocation(BossTarget, false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (bStruggleBossTiltModified)
	{
		if (USkeletalMeshComponent* const MutableBossMesh = Monster->GetMesh())
		{
			const float StruggleElapsed = FMath::Max(Time - Struggle.StartTime, 0.f);
			const float ThrashEnv = FMath::Sin(Progress * UE_PI);
			const float PitchDeg = Struggle.BossPitchStrain * Push
				+ Struggle.BossPitchStrain * 0.25f * ThrashEnv * FMath::Sin(2.f * UE_PI * Struggle.BossThrashFrequency * 1.35f * StruggleElapsed);
			const float RollDeg = Struggle.BossRollThrash * ThrashEnv * FMath::Sin(2.f * UE_PI * Struggle.BossThrashFrequency * StruggleElapsed);
			const FQuat TiltQuat = FRotator(PitchDeg, 0.f, RollDeg).Quaternion();
			MutableBossMesh->SetRelativeRotation((TiltQuat * StruggleBossBaseMeshQuat).Rotator());
		}
	}

	FVector BaseStand = StruggleAnchor;
	if (bMoveStand && bHasContact)
	{
		const FVector LiveContact = BossMesh->GetSocketLocation(Struggle.ContactBone);
		// 보스가 몸부림치며 고개를 좌우로 비틀 때 나이트가 옆으로 끌려가지 않도록 맞물림 축(StruggleOutward) 방향의 전후 변화만 따라간다.
		const FVector Delta2D(LiveContact.X - StruggleContactAnchor.X, LiveContact.Y - StruggleContactAnchor.Y, 0.f);
		const float ForwardDelta = FVector::DotProduct(Delta2D, StruggleOutward);
		BaseStand = StruggleAnchor + StruggleOutward * ForwardDelta;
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
	if (bStruggleBossTiltModified)
	{
		if (USkeletalMeshComponent* const BossMesh = Monster ? Monster->GetMesh() : nullptr)
		{
			BossMesh->SetRelativeRotation(StruggleBossBaseMeshQuat.Rotator());
		}
	}
	bStruggleAnchored = false;
	bStruggleFinished = false;
	NextStruggleSparkTime = 0.0;
	StruggleBossAnchor = FVector::ZeroVector;
	StruggleContactAnchor = FVector::ZeroVector;
	StruggleBossBaseMeshQuat = FQuat::Identity;
	bStruggleBossTiltModified = false;
}

bool UknightFinalUltimateExecutionComponent::GetBladeSegment(FVector& OutStart, FVector& OutEnd) const
{
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	if (!Character)
	{
		return false;
	}
	// 칼 메시(태그 Weapon)의 날 양 끝 소켓. 소켓이 없으면 메시 바운드 가운데.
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
	OutStart = bHasBladeSockets ? Weapon->GetSocketLocation(BladeStartSocket) : Weapon->Bounds.Origin;
	OutEnd = bHasBladeSockets ? Weapon->GetSocketLocation(BladeEndSocket) : Weapon->Bounds.Origin;
	return true;
}

bool UknightFinalUltimateExecutionComponent::GetBladeMidpoint(FVector& OutPoint) const
{
	FVector BladeStart = FVector::ZeroVector;
	FVector BladeEnd = FVector::ZeroVector;
	if (!GetBladeSegment(BladeStart, BladeEnd))
	{
		return false;
	}
	OutPoint = (BladeStart + BladeEnd) * 0.5f;
	return true;
}

bool UknightFinalUltimateExecutionComponent::GetBladeContactPoint(FVector& OutPoint) const
{
	FVector BladeStart = FVector::ZeroVector;
	FVector BladeEnd = FVector::ZeroVector;
	if (!GetBladeSegment(BladeStart, BladeEnd))
	{
		return false;
	}
	const FVector Blade = (BladeStart + BladeEnd) * 0.5f;
	OutPoint = Blade;
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const USkeletalMeshComponent* const BossMesh = Monster ? Monster->GetMesh() : nullptr;
	if (!BossMesh)
	{
		return true;
	}
	// 맞물린 보스 부위가 없는 힘겨루기(칼에 막혀 버티는 화염구)는 칼날 가운데에서 튄다.
	// 아래처럼 가장 가까운 보스 몸 표면 쪽으로 당기면 칼에서 떨어진 허공에서 튄다.
	const FName ContactBone = ActiveExecutionProfile ? ActiveExecutionProfile->Struggle.ContactBone : NAME_None;
	if (bStruggleAnchored && !bStruggleFinished && (ContactBone.IsNone() || !BossMesh->DoesSocketExist(ContactBone)))
	{
		return true;
	}
	// 힘겨루기 중에는 보스 접점(입)을 검날 구간(25%~90%, 손잡이 제외)에 투영한 날 끝·중간 지점과 접점 사이에서 스파크가 튀게 한다.
	if (bStruggleAnchored && !bStruggleFinished)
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

FVector UknightFinalUltimateExecutionComponent::GetProjectileBossPoint(const AknightMonsterCharacterBase& Monster, FName Socket) const
{
	const USkeletalMeshComponent* const BossMesh = Monster.GetMesh();
	if (BossMesh && !Socket.IsNone() && BossMesh->DoesSocketExist(Socket))
	{
		return BossMesh->GetSocketLocation(Socket);
	}
	const FName SpotBone = ActiveExecutionProfile ? ActiveExecutionProfile->ExecutionSpotBone : NAME_None;
	if (BossMesh && !SpotBone.IsNone() && BossMesh->DoesSocketExist(SpotBone))
	{
		return BossMesh->GetSocketLocation(SpotBone);
	}
	return Monster.GetActorLocation();
}

void UknightFinalUltimateExecutionComponent::AdvanceExecutionProjectiles(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->Projectiles.IsEmpty())
	{
		return;
	}
	UWorld* const World = GetWorld();
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!World || !Monster)
	{
		return;
	}
	const TArray<FknightExecutionProjectile>& Projectiles = ActiveExecutionProfile->Projectiles;
	if (TriggeredProjectileFlags.Num() != Projectiles.Num())
	{
		TriggeredProjectileFlags.Init(false, Projectiles.Num());
	}
	// 도착점: 보스가 던진 것은 나이트 칼날 가운데, 칼에 튕겨 낸 것은 보스 부위. 칼을 못 찾으면 지난 도착점(처음에는 출발점)에 멈춘다.
	const auto ResolveEnd = [this, Monster](const FknightExecutionProjectile& Projectile, const FVector& Fallback)
	{
		if (Projectile.bFromBlade)
		{
			return GetProjectileBossPoint(*Monster, Projectile.BossSocket);
		}
		FVector Blade = FVector::ZeroVector;
		return GetBladeMidpoint(Blade) ? Blade : Fallback;
	};

	for (int32 Index = 0; Index < Projectiles.Num(); ++Index)
	{
		if (TriggeredProjectileFlags[Index] || Projectiles[Index].StartTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredProjectileFlags[Index] = true;
		const FknightExecutionProjectile& Projectile = Projectiles[Index];
		FVector Blade = FVector::ZeroVector;
		const bool bHasBlade = GetBladeMidpoint(Blade);
		const FVector BossPoint = GetProjectileBossPoint(*Monster, Projectile.BossSocket);
		const FVector Start = Projectile.bFromBlade && bHasBlade ? Blade : BossPoint;
		const FVector End = ResolveEnd(Projectile, Start);
		const FRotator Facing = (End - Start).IsNearlyZero() ? FRotator::ZeroRotator : (End - Start).Rotation();
		if (Projectile.LaunchEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Projectile.LaunchEffect, Start, Facing, FVector(Projectile.LaunchEffectScale), true, true);
		}
		if (Projectile.LaunchSound)
		{
			UGameplayStatics::PlaySoundAtLocation(World, Projectile.LaunchSound, Start);
		}
		FknightActiveExecutionProjectile& Active = ActiveProjectiles.AddDefaulted_GetRef();
		Active.Index = Index;
		Active.Start = Start;
		Active.LastEnd = End;
		if (Projectile.Effect)
		{
			// 풀을 쓰지 않는다: 끌 때 남은 꼬리 입자가 마저 사라지고 스스로 없어진다.
			Active.Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Projectile.Effect, Start, Facing,
				FVector(Projectile.EffectScale), false, true, ENCPoolMethod::None);
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: projectile %d/%d launched (%s -> %s, %.0fcm, flight %.2fs, hold %.2fs, t=%.2fs)"),
			Index + 1, Projectiles.Num(), Projectile.bFromBlade ? TEXT("blade") : *Projectile.BossSocket.ToString(),
			Projectile.bFromBlade ? *Projectile.BossSocket.ToString() : TEXT("blade"), FVector::Dist(Start, End), Projectile.FlightSeconds,
			Projectile.HoldSeconds, static_cast<float>(Elapsed));
	}

	for (int32 ActiveIndex = ActiveProjectiles.Num() - 1; ActiveIndex >= 0; --ActiveIndex)
	{
		FknightActiveExecutionProjectile& Active = ActiveProjectiles[ActiveIndex];
		if (!Projectiles.IsValidIndex(Active.Index))
		{
			ActiveProjectiles.RemoveAt(ActiveIndex);
			continue;
		}
		const FknightExecutionProjectile& Projectile = Projectiles[Active.Index];
		const FVector End = ResolveEnd(Projectile, Active.LastEnd);
		Active.LastEnd = End;
		const float Flight = FMath::Max(Projectile.FlightSeconds, 0.05f);
		const float Age = static_cast<float>(Elapsed) - Projectile.StartTime;
		const float Alpha = FMath::Clamp(Age / Flight, 0.f, 1.f);
		// 포물선: 중간 지점에서 ArcHeight만큼 위. 이펙트는 지금 나는 방향(포물선 접선)을 +X로 맞춘다.
		const FVector Location = FMath::Lerp(Active.Start, End, Alpha) + FVector(0.f, 0.f, Projectile.ArcHeight * 4.f * Alpha * (1.f - Alpha));
		const FVector Velocity = (End - Active.Start) + FVector(0.f, 0.f, Projectile.ArcHeight * 4.f * (1.f - 2.f * Alpha));
		UNiagaraComponent* const FX = Active.Component.Get();
		if (FX)
		{
			FX->SetWorldLocationAndRotation(Location, Velocity.IsNearlyZero() ? FX->GetComponentRotation() : Velocity.Rotation());
		}
		if (!Active.bArrived && Alpha >= 1.f)
		{
			Active.bArrived = true;
			const FRotator Facing = Velocity.IsNearlyZero() ? FRotator::ZeroRotator : Velocity.Rotation();
			if (Projectile.ArrivalEffect)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Projectile.ArrivalEffect, End, Facing, FVector(Projectile.ArrivalEffectScale), true, true);
			}
			if (Projectile.ArrivalSound)
			{
				UGameplayStatics::PlaySoundAtLocation(World, Projectile.ArrivalSound, End);
			}
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: projectile %d arrived at %s (t=%.2fs)"),
				Active.Index + 1, *End.ToCompactString(), static_cast<float>(Elapsed));
		}
		if (Age >= Flight + FMath::Max(Projectile.HoldSeconds, 0.f))
		{
			if (FX)
			{
				FX->SetAutoDestroy(true);
				FX->Deactivate();
			}
			ActiveProjectiles.RemoveAt(ActiveIndex);
		}
	}
}

void UknightFinalUltimateExecutionComponent::StopExecutionProjectiles()
{
	for (const FknightActiveExecutionProjectile& Active : ActiveProjectiles)
	{
		if (UNiagaraComponent* const FX = Active.Component.Get())
		{
			FX->SetAutoDestroy(true);
			FX->Deactivate();
		}
	}
	ActiveProjectiles.Reset();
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
	// 맞물린 보스 부위가 없는 힘겨루기(칼에 막힌 화염구)는 나이트를 보스 부위 앞으로 옮기지 않으므로, 그 뒤 스텝도 처형 시작 때 정한 타격 자리를 기준으로 한다.
	const bool bAnchoredAtContact = bStruggleAnchored && !ActiveExecutionProfile->Struggle.ContactBone.IsNone();
	if (bHasStrikeSurface && BestIndex > 0 && (!bInOrAfterStruggle || !bAnchoredAtContact))
	{
		// 이전 스텝의 루트 모션으로 보스 표면에서 너무 밀리거나 파고들었으면 타격 지점으로 다시 맞춘다.
		// 힘겨루기 뒤에는 쳐 내기(강베기)·밀림이 쌓여 흑관 머리 쪽으로 1m 넘게 다가가, 무너진 머리에 수직 도약하면 머리 위에 올라섰다.
		// 그 뒤 스텝은 하드컷과 같은 시각에 시작하므로 작은 차이(25cm)도 되돌린다.
		const float DriftFromStand = FVector::Dist2D(Player->GetActorLocation(), StrikeStandLocation);
		const float DistToSurface = FVector::Dist2D(Player->GetActorLocation(), StrikeSurfacePoint);
		const float DriftLimit = bInOrAfterStruggle ? 25.f : 65.f;
		if (DriftFromStand > DriftLimit || DistToSurface < 55.f)
		{
			Player->SetActorLocation(StrikeStandLocation, false, nullptr, ETeleportType::TeleportPhysics);
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d returned to the strike stand (drift %.0fcm, t=%.2fs)"),
				BestIndex + 1, DriftFromStand, static_cast<float>(Elapsed));
		}
	}
	// 이 스텝의 자리: 타격 자리, 또는 그 자리에서 보스 반대쪽으로 StandBackDistance만큼 물러선 자리(무너지며 다가온 머리 앞에서 도약할 때).
	FVector StepStand = StrikeStandLocation;
	if (bHasStrikeSurface && BestIndex > 0 && !bAnchoredAtContact && Step.StandBackDistance > 0.f)
	{
		const FVector Back = (StrikeStandLocation - StrikeSurfacePoint).GetSafeNormal2D();
		if (!Back.IsNearlyZero())
		{
			StepStand = StrikeStandLocation + Back * Step.StandBackDistance;
			Player->SetActorLocation(StepStand, false, nullptr, ETeleportType::TeleportPhysics);
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d stands back %.0fcm from the strike stand (t=%.2fs)"),
				BestIndex + 1, Step.StandBackDistance, static_cast<float>(Elapsed));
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
		// 보스 부위(입·턱)와 맞물린 힘겨루기를 거친 뒤의 스텝(밀쳐 내고 도약하는 반격 일섬)은 처형 시작 때 정한 타격 자리가 아니라
		// 방금 맞물려 있던 자리(입 앞)로 워프한다. 반격 몽타주의 워프 창이 시작 자리로 끌어당기면, 물어뜯기 자세의 입이 그 자리에서
		// 비켜 있을 때 막타가 턱 앞 허공을 가른다(양손은 리치 때문에 시작 자리가 입에서 더 멀어 자주 빗나갔다).
		// 맞물린 부위가 없는 힘겨루기(칼에 막힌 화염구) 뒤에는 처형 시작 때 정한 타격 자리(StandBackDistance만큼 물러선 자리)로 워프한다.
		UpdateExecutionWarpTarget(*Player, bAnchoredAtContact ? Player->GetActorLocation() : StepStand, Player->GetActorRotation());
	}
	UAnimMontage* const Montage = SelectStanceMontage(*Player, Step.Montage2H, Step.Montage1H);
	// 몽타주가 비어 있고 StopBlendOut이 0 이상이면 현재 재생 중인 몽타주를 내려 자연스러운 대기(Idle) 자세로 돌려놓는다.
	if (!Montage && Step.StopBlendOut >= 0.f)
	{
		StopCurrentMotionMontage(*Player, Step.StopBlendOut);
		ActiveMotionMontage.Reset();
		MotionHoldPosition = -1.f;
		bMotionHolding = false;
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d/%d (return to idle, blend %.2fs, t=%.2fs)"),
			BestIndex + 1, Steps.Num(), Step.StopBlendOut, Elapsed);
		return;
	}
	// 한손검 몽타주를 골랐으면 한손 시작 위치를 쓴다(한손·양손 타격 시각 맞춤).
	const bool bOneHandedMontage = Montage && Montage == Step.Montage1H && !IsPlayerTwoHanded(*Player);
	const float StartPosition = bOneHandedMontage && Step.StartPosition1H >= 0.f ? Step.StartPosition1H : Step.StartPosition;
	PlayMontageSafe(*Player, Montage, Step.PlayRate, StartPosition);
	// 이전 스텝의 멈춤은 새 몽타주가 이어받으면서 풀린다.
	ActiveMotionMontage = Montage;
	MotionHoldPosition = Montage && Step.HoldAtPosition >= 0.f
		? FMath::Min(Step.HoldAtPosition, FMath::Max(0.f, Montage->GetPlayLength() - 0.05f)) : -1.f;
	bMotionHolding = false;
	if (Montage && MotionHoldPosition >= 0.f)
	{
		// 빠른 배속(퍼펙트 패링 올리기 등)에서는 BlendOut 창이 HoldAtPosition보다 먼저 열려 몽타주가 자동 종료되므로 자동 블렌드 아웃을 끈다.
		if (const ACharacter* const Character = Cast<ACharacter>(Player))
		{
			if (UAnimInstance* const Anim = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
			{
				if (FAnimMontageInstance* const Instance = Anim->GetActiveInstanceForMontage(Montage))
				{
					Instance->bEnableAutoBlendOut = false;
				}
			}
		}
	}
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
	StopBossMoves(true);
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
	StopExecutionProjectiles();
	TriggeredProjectileFlags.Reset();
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
		AdvanceExecutionTimeline(GetWorld()->GetTimeSeconds() - SequenceStartTime, DeltaTime);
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
	// 보스 반격 몽타주(음파 포효·브레스 압력 등)가 재생 중일 때는 시작 시점의 바닥 표면이 아니라 실시간 입·머리 소켓 위치를 따라간다.
	FVector StrikeLoc = PlayerCenter + ForwardDir * FMath::Clamp(Dist2D * 0.35f, 100.f, 200.f);
	const USkeletalMeshComponent* const BossMesh = Monster.GetMesh();
	const bool bHasLiveBossMotion = ActiveExecutionProfile && !ActiveExecutionProfile->BossMotions.IsEmpty() && ActiveBossMotionIndex != INDEX_NONE;
	const FName MouthSocket(TEXT("mouth"));
	const FName SpotBone = ActiveExecutionProfile ? ActiveExecutionProfile->ExecutionSpotBone : NAME_None;
	if (!bOnPlayer && !bAtBladeContact && bHasLiveBossMotion && BossMesh)
	{
		if (BossMesh->DoesSocketExist(MouthSocket))
		{
			StrikeLoc = BossMesh->GetSocketLocation(MouthSocket);
		}
		else if (!SpotBone.IsNone() && BossMesh->DoesSocketExist(SpotBone))
		{
			StrikeLoc = BossMesh->GetSocketLocation(SpotBone);
		}
	}
	else if (bHasStrikeSurface)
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

void UknightFinalUltimateExecutionComponent::StopCurrentMotionMontage(APawn& Player, float BlendOut) const
{
	const ACharacter* const Character = Cast<ACharacter>(&Player);
	if (UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
	{
		if (UAnimMontage* const Active = Anim->GetCurrentActiveMontage())
		{
			Anim->Montage_Stop(BlendOut, Active);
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
