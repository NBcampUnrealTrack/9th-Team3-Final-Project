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
#include "Components/AudioComponent.h"
#include "AbilitySystemGlobals.h"
#include "Combat/knightGroggyFeedbackComponent.h"
#include "Combat/knightHitStopComponent.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/LineBatchComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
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
#include "Monster/knightMonsterPushOutComponent.h"
#include "MotionWarpingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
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

	/** 처음 두 강베기의 타격감을 보스마다 다르게 맞추는 값(AddOpeningHeavyHits). 조명을 빼고는 모두 기본값에 곱하는 배율이다. */
	struct FOpeningHitTuning
	{
		/** 보스가 밀리고 옆으로 돌아가는 정도, 머리가 들리는 정도. 쓰러져 누운 보스는 작게 밀고, 머리가 몸 가운데와 가까우면 더 크게 들어야 눈에 띈다. */
		float Shove = 1.f;
		float Lift = 1.f;
		/** 멈춤이 풀릴 때 발밑에서 이는 먼지(수면에서는 물보라)의 크기. */
		float Dust = 1.f;
		/** 두 번째 타의 섬광 조명 세기(lm)와 색. 첫 타는 이보다 약하게 켠다. */
		float Light = 0.f;
		FLinearColor LightColor = FLinearColor(1.f, 0.64f, 0.34f);
	};

	/**
	 * 세 보스 처형이 함께 쓰는, 처음 두 강베기의 타격감. 거대한 기체끼리 부딪히는 무게를 멈춤과 보스의 반동으로 보여 준다.
	 *   칼날이 실제로 닿는 순간(0.41·1.42) 멈춤. 칼이 닿은 자리에 불꽃과 조명이 튀고 보스 몸이 떨리며 카메라가 파고든다
	 *   → 멈춤이 풀리면(0.51·1.58) 느린 속도에서 점점 빨라지며 보스가 들려 밀려나고 발밑에서 먼지가 인다.
	 * 이펙트는 칼이 닿는 불꽃과 먼지만 쓴다. 파편·비늘을 뿌리면 두 거구와 칼날이 가려 지저분해 보인다.
	 * 멈춤이 풀리는 순간은 Impacts 목록 끝에 붙인다(앞 항목 번호로 정하는 값이 어긋나지 않게). 그러므로 프로필의 Impacts를 모두 채운 뒤에 부른다.
	 */
	void AddOpeningHeavyHits(FknightFinalExecutionProfile& Profile, const FOpeningHitTuning& Tuning)
	{
		FknightExecutionImpactEvent& First = Profile.Impacts[0];
		First.bSlowMotionRamp = true;
		First.SoundVolume = 1.3f;
		First.BossShoveDistance = 34.f * Tuning.Shove;
		First.BossShoveLift = 2.2f * Tuning.Lift;
		First.BossShoveTwist = 2.5f * Tuning.Shove;
		First.BossShovePushSeconds = 0.05f;
		First.BossShoveReturnSeconds = 0.20f;
		First.BossShakeDistance = 5.f;
		First.CameraPunchDistance = 45.f;
		First.CameraPunchFov = 4.f;
		First.CameraPunchRoll = 1.2f;
		First.CameraPunchReturnSeconds = 0.35f;
		First.FlashLightIntensity = Tuning.Light * 0.6f;
		First.FlashLightColor = Tuning.LightColor;
		First.FlashLightSeconds = 0.24f;

		// 두 번째 타가 더 무거워야 하는데 효과음 자체는 첫 타보다 작게 만들어져 있어, 크기를 더 올린다.
		FknightExecutionImpactEvent& Second = Profile.Impacts[1];
		Second.bSlowMotionRamp = true;
		Second.SoundVolume = 1.8f;
		Second.BossShoveDistance = 80.f * Tuning.Shove;
		Second.BossShoveLift = 5.f * Tuning.Lift;
		Second.BossShoveTwist = -3.5f * Tuning.Shove;
		Second.BossShovePushSeconds = 0.06f;
		Second.BossShoveReturnSeconds = 0.34f;
		Second.BossShakeDistance = 9.f;
		Second.CameraPunchDistance = 90.f;
		Second.CameraPunchFov = 8.f;
		Second.CameraPunchRoll = -2.4f;
		Second.CameraPunchReturnSeconds = 0.55f;
		Second.FlashLightIntensity = Tuning.Light;
		Second.FlashLightColor = Tuning.LightColor;
		Second.FlashLightSeconds = 0.60f;

		// 멈춤이 풀리는 순간: 한 번 더 흔들리며 먼지가 인다.
		Profile.Impacts.Add(MakeImpactEvent(0.51f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.f, 0.45f * Tuning.Dust, false, true));
		Profile.Impacts.Add(MakeImpactEvent(1.58f, 0.f, 1.f, 0.f, 0.95f, 0.f, 0.10f, 1.f, 0.65f * Tuning.Dust, false, true));
	}

	FknightExecutionBossGlow MakeBossGlow(float StartTime, float EndTime, FName Socket, const FVector& Offset, float EffectScaleStart, float EffectScaleEnd,
		const FLinearColor& LightColor, float LightIntensityStart, float LightIntensityEnd, float LightRadius, float FlickerAmount, float FlickerFrequency,
		float FadeOutSeconds)
	{
		FknightExecutionBossGlow Glow;
		Glow.StartTime = StartTime;
		Glow.EndTime = EndTime;
		Glow.BossSocket = Socket;
		Glow.Offset = Offset;
		Glow.EffectScaleStart = EffectScaleStart;
		Glow.EffectScaleEnd = EffectScaleEnd;
		Glow.LightColor = LightColor;
		Glow.LightIntensityStart = LightIntensityStart;
		Glow.LightIntensityEnd = LightIntensityEnd;
		Glow.LightRadius = LightRadius;
		Glow.FlickerAmount = FlickerAmount;
		Glow.FlickerFrequency = FlickerFrequency;
		Glow.FadeOutSeconds = FadeOutSeconds;
		return Glow;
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

	// 잔열 3회차 처형 5컷+여운: 강베기 2타·머리 쪽에서 왼팔 치켜들기(Cut1) → 머리 위로 내려오는 왼팔을 닿는 순간 가드로 받는 퍼펙트 패링과 힘겨루기·밀쳐 내기(Cut2)
	//   → 두 팔을 치켜들며 일어선 잔열(만세) 앞에서 흑백 슬로 속에 낮게 웅크려 기를 모으다 튀어 나가기(Cut3) → 배 밑으로 미끄러지며 치켜든 대검으로 배를 가르는 측면 로우앵글(Cut4)
	//   → 뒷다리 사이로 빠져나와 등을 돌린 채 멈춘 나이트와 뒤에 굳은 잔열, 칼을 털어 내는 순간 배가 연달아 터지며 무너지는 컷(Cut5) → 원경 측면 크레인 업 여운(Finale).
	// 처형 내내 나이트의 발은 땅에서 떨어지지 않는다.
	// 처형 자리: 세 보스 모두 머리 앞. 서서 헐떡이는 잔열은 정면, 쓰러진 잔향·흑관은 머리가 놓인 쪽 바깥이 된다.
	// 몽타주·이펙트·소리는 BP_Knight → FinalUltimateExecution → JanyeolExecution에서 정한다.
	JanyeolExecution.ExecutionSpotBone = TEXT("head");
	JanyeolExecution.Duration = 7.37f;
	// 아래 단일 타격 값은 Impacts가 비어 있을 때만 쓰는 예비 값이다(마지막 폭발 시각에 맞춘다).
	JanyeolExecution.ImpactDelay = 6.52f;
	JanyeolExecution.MontagePlayRate = 0.82f;
	JanyeolExecution.HitStop = 0.22f;
	JanyeolExecution.SlowMotionDilation = 0.20f;
	JanyeolExecution.SlowMotionSeconds = 0.75f;
	JanyeolExecution.ShakeIntensity = 1.40f;
	JanyeolExecution.FlashAlpha = 0.36f;
	JanyeolExecution.FlashDuration = 0.24f;
	// 나이트: 강베기 2타 → 팔로스루를 거두고 서 있다가 왼팔이 닿기 직전(2.11) 사선 가드(AM_Knight_Execution_ParryRaise)를 1.6배로 올려
	//   닿는 순간(2.25) 그 자세(0.22)로 받아 내고(퍼펙트 패링) 힘겨루기를 버틴 뒤 → 거둔 가드를 앞으로 밀어 내는 구간(AM_Knight_GuardPush_Heavy 0.24부터)으로
	//   왼팔을 쳐 내는 패링 → 슬라이딩 가르기 몽타주(AM_Knight_Execution_SlideCut) 하나로 처형 끝까지 이어 간다.
	// 슬라이딩 가르기 몽타주(몽타주 초 = 처형 시각 - 3.77, 칼이 박힌 히트스톱 뒤로는 0.10 늦다):
	//   0~0.45 칼을 뒤로 뺀 채 바닥에 붙듯 웅크려 기를 모음 → 0.45~0.70 부스터로 튀어 나가 무릎으로 미끄러지며 칼을 머리 위로 세움
	//   → 0.74 칼끝이 배에 박힘 → 0.97까지 두 손으로 칼을 버티며 배를 끝까지 가름(칼이 끌리는 만큼 상체가 젖혀진다)
	//   → 1.25 칼을 옆으로 크게 휘둘러 빼며 일어섬 → 1.55 미끄러져 멈춰 등을 돌린 채 정지 → 2.38 칼을 옆으로 들었다가 2.44 아래로 털고 그대로 선다.
	// 기를 모으기 시작할 때 잔열 뒷다리 사이(잔열 중심에서 뒤로 3.5m, 오른쪽 0.45m)를 지나 7.3m 더 간 자리를 워프 목표로 정한다(bWarpThroughBoss).
	//   일어선 잔열은 배 밑 높이가 2.1~2.5m, 뒷다리 사이가 약 1.5m라 무릎으로 미끄러지면 몸은 빠져나가고 치켜든 칼끝(약 2.8m)은 배를 가른다.
	//   다른 자세(BossMotions[1])로 바꾸면 배 높이와 다리 위치가 달라지므로 몽타주와 통과 지점도 함께 맞춘다.
	JanyeolExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(2.11f, 1.60f, 0.f, -1.f, 0.22f),
		MakeMotionStep(3.55f, 1.60f, 0.24f, 0.24f),
		MakeMotionStep(3.77f, 1.00f, 0.f, -1.f, 2.95f)
	};
	// 패링부터는 정한 방향을 그대로 따른다(힘겨루기 앞발·보스 쪽으로 다시 돌지 않는다).
	JanyeolExecution.MotionSteps[3].bFaceBoss = false;
	JanyeolExecution.MotionSteps[3].bReturnToStrikeStand = false;
	JanyeolExecution.MotionSteps[4].bFaceBoss = false;
	JanyeolExecution.MotionSteps[4].bWarpThroughBoss = true;
	JanyeolExecution.MotionSteps[4].WarpThroughPoint = FVector2D(-350.f, 45.f);
	JanyeolExecution.MotionSteps[4].WarpThroughDistance = 730.f;
	JanyeolExecution.MotionSteps[4].bIgnoreBossCollision = true;
	// 보스: 두 번째 강베기 뒤 실제 공격인 왼팔 휘두르기(치켜들기 0.25부터)로 내리쳐, 왼팔이 나이트 머리 위로 내려온 자세(0.81)에 멈춰 짓누른다.
	//   원본(AM_Janyeol_SwipeL)의 0.81은 휘두르는 도중이라 발톱이 손목에서 옆으로 튀어나와 멈춰 두면 팔이 꺾여 보인다.
	//   그래서 BP에는 처형 전용 사본(AM_Janyeol_Execution_SwipeL_Press)을 쓴다. 0.72~0.81 동안 앞발(front_paw_L)만 손목에서 약 37° 돌려
	//   발톱이 앞·아래(칼을 짓누르는 쪽)를 향하게 했고, 나머지 뼈·시간·노티파이는 원본과 같다.
	//   두 번째 강베기에 밀려나는 모습(1.58~)이 보이도록 1.66에 시작해, 맞은 반동으로 팔을 치켜드는 것처럼 잇는다. 그 자세에 2.25 전에 닿아야 힘겨루기와 맞물린다.
	//   밀쳐 내는 순간(3.55) 뒤로 크게 젖히며 두 팔을 치켜드는 피격 몽타주(HitBack)의 정점(0.20)에 멈춰 배를 드러낸 채(만세) 갈리고, 폭발이 터질 때까지 그대로 굳어 있다가,
	//   마지막 폭발(6.52)에 그 몽타주를 이어 0.7배로 재생해 앞으로 무너져 내린다. 루트 모션은 끄고 제자리에서 재생한다.
	JanyeolExecution.BossMotions = {
		MakeBossMotion(1.66f, 1.50f, 0.25f, 0.81f),
		MakeBossMotion(3.55f, 1.00f, 0.f, 0.20f),
		MakeBossMotion(6.52f, 0.70f, 0.25f)
	};
	// 왼팔 힘겨루기(2.25~3.55): 칼날을 짓누르는 앞발(front_paw_L)에 밀려(구간 65%) 버티다 끝에 되밀어 내며, 보스 몸도 조금 기울어 누르고 버둥댄다.
	//   나이트는 그 자리에서 버틴다(ContactStandOff 0). 몽타주를 밀고 당기는 흔들림(MontageStrain)은 이 구간에서 앞발이 옆으로 70cm 넘게 미끄러지며
	//   손목이 비틀려 팔이 꺾여 보이므로 쓰지 않는다. 칼날과 발톱이 긁히는 불꽃(NS_Knight_ParrySpark)·발톱 긁힘 소리(SC_Janyeol_Rake_Scrape)를 듬성듬성 얹는다.
	JanyeolExecution.Struggle.StartTime = 2.25f;
	JanyeolExecution.Struggle.EndTime = 3.55f;
	JanyeolExecution.Struggle.ContactBone = TEXT("front_paw_L");
	JanyeolExecution.Struggle.ContactStandOff = 0.f;
	JanyeolExecution.Struggle.ApproachSeconds = 0.f;
	JanyeolExecution.Struggle.KnightPushback = 22.f;
	JanyeolExecution.Struggle.PushPeakProgress = 0.65f;
	JanyeolExecution.Struggle.PushEaseExponent = 1.6f;
	JanyeolExecution.Struggle.PushEndAmount = -0.25f;
	JanyeolExecution.Struggle.PushReturnEaseExponent = 2.0f;
	JanyeolExecution.Struggle.TrembleDistance = 4.5f;
	JanyeolExecution.Struggle.TrembleFrequency = 11.f;
	JanyeolExecution.Struggle.TrembleScaleStart = 0.75f;
	JanyeolExecution.Struggle.TrembleScalePeak = 1.3f;
	JanyeolExecution.Struggle.MontageStrain = 0.f;
	JanyeolExecution.Struggle.MontageTremble = 0.35f;
	JanyeolExecution.Struggle.SparkEffectScale = 0.50f;
	JanyeolExecution.Struggle.SparkVolume = 0.30f;
	JanyeolExecution.Struggle.SparkInterval = 0.30f;
	JanyeolExecution.Struggle.SparkIntervalEndScale = 0.60f;
	JanyeolExecution.Struggle.SparkIntervalJitter = 0.35f;
	JanyeolExecution.Struggle.SparkScaleJitter = 0.35f;
	JanyeolExecution.Struggle.SparkShake = 0.10f;
	JanyeolExecution.Struggle.BossPushDistance = 0.f;
	JanyeolExecution.Struggle.BossTrembleDistance = 0.f;
	JanyeolExecution.Struggle.BossPitchStrain = 1.5f;
	JanyeolExecution.Struggle.BossRollThrash = 1.0f;
	JanyeolExecution.Struggle.BossThrashFrequency = 2.4f;
	// 타격: 강베기 2타(0.41·1.42, 칼날이 닿는 몸 표면에서. 멈춤·보스 밀림·조명은 AddOpeningHeavyHits) → 2.11 가드 올리기 효과음 → 2.25 왼팔이 칼에 닿는 순간 퍼펙트 패링(큰 섬광·0.12초 멈춤·
	//   0.35배 0.3초 슬로·퍼펙트 패링 충돌음) → 2.27 칼·발톱이 갈리는 힘겨루기 음향 → 3.55 왼팔을 쳐 내는 패링(섬광·패링음)
	//   → 4.21 튀어 나가는 순간 부스터 소리와 발밑 먼지 → 4.51 칼끝이 배에 박히는 순간(그로기 타격처럼 번개 큐·0.10초 멈춤 → 풀림 큐와 0.14배에서 1.3초 동안
	//   점점 빨라지는 슬로, 흑백에서 색이 터짐) → 4.62~4.83 배를 가르며 칼날에서 잇달아 튀는 불꽃과 비늘 조각 → 5.02 미끄러지며 일으키는 흙먼지
	//   → 5.50 정적 속 잔열의 심장 박동 → 6.27 칼을 털어 내는 소리 → 6.31·6.36·6.41 갈라진 자리를 따라 가슴·배·골반에서 불기둥이 차례로 솟고
	//   → 6.52 불기둥이 활짝 핀 순간의 마지막 폭발(0.08초 멈춤 → 0.15배에서 1.0초 동안 점점 빨라지는 슬로, 색이 터짐)에 잔열이 무너진다.
	//   폭발은 나이트가 아니라 잔열 뼈 자리에서 낸다(EffectBossBone). 불기둥(보조 이펙트)은 그 뼈 아래 바닥에서 솟는다.
	JanyeolExecution.Impacts = {
		MakeImpactEvent(0.41f, 0.10f, 0.30f, 0.30f, 1.20f, 0.f, 0.10f, 1.85f, 0.30f, false, true),
		MakeImpactEvent(1.42f, 0.16f, 0.15f, 0.55f, 1.80f, 0.f, 0.10f, 1.85f, 0.40f, false, true),
		MakeImpactEvent(2.11f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(2.25f, 0.12f, 0.35f, 0.30f, 0.60f, 0.20f, 0.14f, 1.60f, 0.95f, false, true),
		MakeImpactEvent(2.27f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(3.55f, 0.06f, 1.f, 0.f, 0.95f, 0.16f, 0.16f, 1.85f, 1.15f, false, true),
		MakeImpactEvent(4.21f, 0.f, 1.f, 0.f, 0.55f, 0.f, 0.10f, 1.f, 1.40f, true, false),
		MakeImpactEvent(4.51f, 0.10f, 0.14f, 1.30f, 0.55f, 0.f, 0.10f, 1.25f, 1.00f, false, true),
		MakeImpactEvent(4.62f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.80f, 1.f, false, true),
		MakeImpactEvent(4.67f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.50f, 1.f, false, true),
		MakeImpactEvent(4.72f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.80f, 1.f, false, true),
		MakeImpactEvent(4.77f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.50f, 1.f, false, true),
		MakeImpactEvent(4.83f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.50f, 1.f, false, true),
		MakeImpactEvent(5.02f, 0.f, 1.f, 0.f, 0.35f, 0.f, 0.10f, 1.f, 1.20f, true, false),
		MakeImpactEvent(5.50f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(6.27f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(6.31f, 0.f, 1.f, 0.f, 0.30f, 0.10f, 0.10f, 2.00f, 1.30f, false, false),
		MakeImpactEvent(6.36f, 0.f, 1.f, 0.f, 0.30f, 0.f, 0.10f, 5.00f, 1.50f, false, false),
		MakeImpactEvent(6.41f, 0.f, 1.f, 0.f, 0.40f, 0.f, 0.10f, 2.50f, 1.70f, false, false),
		MakeImpactEvent(6.52f, 0.08f, 0.15f, 1.00f, 0.80f, 0.28f, 0.20f, 3.50f, 1.20f, false, false)
	};
	FOpeningHitTuning JanyeolHits;
	JanyeolHits.Light = 6500.f;
	AddOpeningHeavyHits(JanyeolExecution, JanyeolHits);
	JanyeolExecution.Impacts[7].bSlowMotionRamp = true;
	JanyeolExecution.Impacts[7].ImpactCueTag = knightGameplayTags::GameplayCue_Hit_Groggy;
	JanyeolExecution.Impacts[7].ReleaseCueTag = knightGameplayTags::GameplayCue_Hit_Groggy_Release;
	JanyeolExecution.Impacts[7].ColorBurstSaturation = 1.35f;
	JanyeolExecution.Impacts[7].ColorBurstContrast = 1.15f;
	JanyeolExecution.Impacts[7].ColorBurstSeconds = 0.45f;
	JanyeolExecution.Impacts[14].EffectBossBone = TEXT("chest");
	JanyeolExecution.Impacts[16].EffectBossBone = TEXT("chest");
	JanyeolExecution.Impacts[17].EffectBossBone = TEXT("spine_02");
	JanyeolExecution.Impacts[18].EffectBossBone = TEXT("pelvis");
	JanyeolExecution.Impacts[19].EffectBossBone = TEXT("spine_01");
	JanyeolExecution.Impacts[19].bSlowMotionRamp = true;
	JanyeolExecution.Impacts[19].ColorBurstSaturation = 1.35f;
	JanyeolExecution.Impacts[19].ColorBurstContrast = 1.15f;
	JanyeolExecution.Impacts[19].ColorBurstSeconds = 0.60f;
	// 그로기식 연출: 잔열이 두 팔을 치켜들기 시작하는 순간(3.63)부터 기를 다 모아 튀어 나가는 순간(4.20)까지 게임 속도를 0.4배로 늦추고,
	//   그로기 예측 슬로처럼 색을 거의 빼(채도 0.12, 대비 1.1, 비네트 0.55) 흑백으로 가라앉히며 화면 가장자리 당김·먹먹한 배경 음악을 건다.
	//   튀어 나가는 순간 채찍처럼 정상 속도·색으로 풀어 돌진이 순식간에 지나가고, 칼이 배에 박히는 순간 다시 느려지며 색을 터뜨린다.
	//   처형 컷 카메라라 줌은 걸지 않는다(ApproachZoomDegrees 0).
	JanyeolExecution.ApproachSlowStartTime = 3.63f;
	JanyeolExecution.ApproachSlowSpeed = 0.40f;
	JanyeolExecution.ApproachSlowEnterSeconds = 0.15f;
	JanyeolExecution.ApproachWhipTime = 4.20f;
	JanyeolExecution.ApproachWhipSeconds = 0.05f;
	JanyeolExecution.ApproachZoomDegrees = 0.f;
	JanyeolExecution.ApproachZoomEnterSeconds = 1.f;
	JanyeolExecution.ApproachZoomReturnSeconds = 0.18f;
	JanyeolExecution.bApproachRadialPull = true;
	JanyeolExecution.bApproachMuffleAudio = true;
	JanyeolExecution.ApproachSaturation = 0.12f;
	JanyeolExecution.ApproachContrast = 1.10f;
	JanyeolExecution.ApproachVignetteIntensity = 0.55f;
	// 정적: 미끄러져 멈출 무렵(5.36)부터 칼을 털어 첫 폭발이 터지는 순간(6.31)까지 같은 흑백·먹먹한 소리로 숨을 죽였다가 한 번에 푼다.
	JanyeolExecution.HushStartTime = 5.36f;
	JanyeolExecution.HushEndTime = 6.31f;
	JanyeolExecution.HushEnterSeconds = 0.30f;
	// 기 모으기: 이펙트와 소리는 BP_Knight에서 정한다. 나이트 둘레·칼날에 바람이 나선으로 감기고(NS_AuraFX_Wind·NS_Sword_Wind),
	//   풀차지 순간 칼날에서 섬광(NS_Knight_ParrySpark·NS_Hit_Distortion_Once)이 터지며 칼날에 불길(NS_Sword_Fire)이 더 감긴다.
	//   소리는 나이트 강공격 차지와 같다(SFX_Knight_Charge_Start·Loop·Full, SC_Knight_Charge_Release).
	//   3.79 시작(웅크리며) → 4.13 풀차지 → 4.20 해방(튀어 나가기) → 4.86 배를 다 가르고 칼을 뺄 때 칼날 기운이 사라진다.
	JanyeolExecution.ChargeStartTime = 3.79f;
	JanyeolExecution.ChargeFullTime = 4.13f;
	JanyeolExecution.ChargeReleaseTime = 4.20f;
	JanyeolExecution.ChargeEndTime = 4.86f;
	JanyeolExecution.bChargeSwordEffectOnBlade = true;
	JanyeolExecution.bChargeFullSwordEffectOnBlade = true;
	JanyeolExecution.ChargeSwordLengthScale = 1.f;
	JanyeolExecution.ChargeAuraScale = 2.f;
	JanyeolExecution.ChargeFullEffectScale = 1.45f;
	JanyeolExecution.ChargeFullShake = 0.45f;
	JanyeolExecution.ChargeLoopFadeSeconds = 0.15f;
	// 컷: 0.00 강베기 2타·왼팔 치켜들기(Cut1 연속 컷) → 2.25 왼팔 퍼펙트 패링·힘겨루기 측면 미디엄(Cut2 하드컷)
	//   → 3.65 만세·흑백 슬로 기 모으기·튀어 나가기 뒤쪽 사선 로우앵글(Cut3) → 4.47 배 밑 슬라이딩 가르기 측면 추적(Cut4)
	//   → 4.80 앞을 지나는 뒷다리 뒤로 끊어, 빠져나와 멈춘 나이트 앞쪽 로우앵글에서 폭발까지(Cut5). 컷별 거리·높이·좌우 각도 크기는 카메라 컷 스타일이 정하고, 여기서는 좌우 방향(부호)을 정한다.
	JanyeolExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(42.f, 1.65f, 0.08f, -0.14f, 58.f, 0.35f, 0.30f, 0.3f, true, 0.65f, 0.05f)),
		MakeCut(2.25f, MakeDefaultShot(-55.f, 1.70f, 0.15f, -0.04f, 54.f, 0.35f, 0.f, 0.4f, true, 0.45f, -0.04f)),
		MakeCut(3.65f, MakeDefaultShot(-45.f, 1.20f, 0.02f, -0.10f, 58.f, 0.35f, 0.f, 0.3f, true, 0.90f, 0.10f)),
		MakeCut(4.47f, MakeDefaultShot(-68.f, 0.90f, 0.02f, 0.25f, 58.f, 0.10f, 0.f, 0.3f, true, 0.50f, 0.05f)),
		MakeCut(4.80f, MakeDefaultShot(-20.f, 1.70f, 0.15f, -0.04f, 64.f, 0.12f, 0.f, 0.4f, true, 0.45f, 0.10f))
	};
	// 보스 반응: 두 강베기에 움찔·신음, 패링에 신음(몸은 HitBack 몽타주가 일으킨다), 칼이 배에 박히는 순간 신음과 약한 움찔(칼에서 몸이 빠져 보이지 않게),
	// 정적 동안 심장 박동에 맞춰 굳은 몸이 두 번 경련하고(목소리 없음), 마지막 폭발에 무너지는 몸에 움찔을 얹고 목·머리를 물리로 위로 쳐 젖힌다(마지막 일격).
	JanyeolExecution.BossPhysicsBone = TEXT("neck_02");
	JanyeolExecution.BossReactions = {
		MakeBossReaction(0.41f, 0.25f, 0.55f),
		MakeBossReaction(1.42f, 0.32f, 0.65f),
		MakeBossReaction(3.55f, 0.05f, 0.25f),
		MakeBossReaction(4.51f, 0.12f, 0.80f),
		MakeBossReaction(5.50f, 0.16f, 0.45f),
		MakeBossReaction(5.96f, 0.12f, 0.45f),
		MakeBossReaction(6.52f, 0.35f, 0.90f, true, 950.f, 0.35f, 0.80f, 0.75f)
	};
	JanyeolExecution.BossReactions[4].bVoice = false;
	JanyeolExecution.BossReactions[5].bVoice = false;
	// 여운: 등을 돌린 나이트 앞쪽 사선에서 크레인 업으로 올라가며, 앞에 선 나이트와 그 뒤로 쓰러지는 잔열 전신을 함께 담는다(좌우 방향은 Cut5와 같은 쪽).
	JanyeolExecution.FinaleSeconds = 2.4f;
	JanyeolExecution.FinaleShot = MakeDefaultShot(-42.f, 2.0f, 0.1f, 0.25f, 62.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanyeolExecution.FinaleSlowMotionDilation = 0.6f;
	JanyeolExecution.FinaleSlowMotionSeconds = 0.5f;

	// 잔향 처형(10컷 + 여운): 강베기 2타(Cut1) → 이륙·후퇴 로우앵글 와이드(Cut2) → 상공에서 날개를 접고 내리꽂는 잔향을 나이트 등 뒤 망원으로 따라가는 컷(Cut3)
	//   → 몸통박치기를 퍼펙트 패링으로 받아 내는 순간을 어깨 너머에서 크게(Cut4) → 물살을 가르며 4m 밀려나다 버텨 내는 힘겨루기를 옆에서 따라가는 컷(Cut5)
	//   → 쳐올려져 날개를 활짝 편 잔향 앞에서 흑백 슬로 속에 칼끝을 심장에 겨누고 기를 모으다 튀어 나가기(Cut6)
	//   → 몸 밑으로 파고들어 아래에서 위로 심장을 꿰뚫어 올리고, 잔향이 고개를 하늘로 젖히는 컷(Cut7) → 칼에 매달린 잔향과 심장이 뛸 때마다 번지는 파문, 정적(Cut8)
	//   → 넣은 방향 그대로 칼을 뽑아 물러난 나이트 앞에서 잔향이 마지막 힘으로 날개를 치켜들고 덮쳐 오는 컷(Cut9)
	//   → 칼을 수면에 내리꽂자 파문이 잔향에게 달려가고, 심장이 울려 메아리가 연달아 터지는 컷(Cut10) → 무릎 꿇은 나이트 너머로 잔향이 수면에 무너지는 여운(Finale).
	//   처형 내내 나이트의 발은 땅에서 떨어지지 않는다. 잔향은 꿰뚫린 뒤에도 선 자세를 지켜, 선 자세에서 시작하는 사망 몽타주로 그대로 이어진다.
	// 이륙부터 충돌까지(2.15~4.51)는 나이트가 서서 지켜보기만 하는 구간이라 약 2.4초로 줄였다(GetUp 1.60배속, 공중 날개 접기 0.60초).
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 잔향 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Janhyang_CutN").
	// 몽타주·이펙트·소리는 BP_Knight → FinalUltimateExecution → JanhyangExecution에서 정한다.
	JanhyangExecution.ExecutionSpotBone = TEXT("head");
	JanhyangExecution.Duration = 10.92f;
	// 아래 단일 타격 값은 Impacts가 비어 있을 때만 쓰는 예비 값이다(꿰뚫는 시각에 맞춘다).
	JanhyangExecution.ImpactDelay = 7.09f;
	JanhyangExecution.MontagePlayRate = 1.08f;
	JanhyangExecution.HitStop = 0.16f;
	JanhyangExecution.SlowMotionDilation = 0.32f;
	JanhyangExecution.SlowMotionSeconds = 0.50f;
	JanhyangExecution.ShakeIntensity = 1.45f;
	JanhyangExecution.FlashAlpha = 0.03f;
	JanhyangExecution.FlashDuration = 0.07f;
	// 나이트: 강베기 2타(0.00·0.86)를 끝까지 휘두른 뒤 1.90 몽타주를 부드럽게 내려 자연스러운 기본 대기(Idle) 자세로 이륙·돌진을 지켜본다.
	//   → 몸통박치기가 닿기 0.18초 전(4.33) 대기 자세에서 빠르게 대검을 올려(1.25배속) 충돌 순간(4.51) 정확히 퍼펙트 패링으로 받아 내고 버틴다.
	//   → 6.16 거둔 가드를 위로 밀어 내는 구간(AM_Knight_GuardPush_Heavy 0.24부터)으로 잔향을 쳐올린 뒤
	//   → 6.38 심장 꿰뚫기 몽타주(AM_Knight_Execution_HeartPierce) 하나로 처형 끝과 여운까지 이어 간다.
	// 심장 꿰뚫기 몽타주(몽타주 초 = 처형 시각 - 6.38, 히트스톱만큼씩 늦어져 꿰뚫은 뒤 0.10, 내리꽂은 뒤 0.16, 첫 메아리 뒤 0.20, 마지막 음파 뒤 0.28 늦다):
	//   0~0.45 칼끝을 심장에 겨눈 채 낮게 가라앉아 기를 모음 → 0.45~0.71 수면을 박차고 튀어 나가 잔향 몸 밑에서 위로 찔러 넣음
	//   → 1.12까지 1.1m 밀고 나가며 심장을 들어 올림(칼 각도 36도→51도) → 1.36·1.74 심장 박동에 칼이 밀림 → 2.08~2.20 찌른 직선 그대로 칼을 뽑음
	//   → 2.68까지 2.75m 미끄러져 물러나며 칼을 돌려 머리 위로 치켜듦 → 3.22 무릎을 꿇으며 두 손으로 수면에 내리꽂음 → 5.95까지 꽂은 채 버티다 일어나 칼을 돌려 세움.
	// 돌진 끝(모션 워핑 창 0.71)은 잔향 중심에서 뒤로 0.41m 자리다(WarpThroughPoint). 그 뒤로 밀고 나가고 물러나는 거리는 잔향 전용 동작과 똑같이 맞춰 두었으므로,
	//   두 몽타주(나이트·잔향의 HeartPierce)와 이 자리, 두 시작 시각(6.38·6.16)의 차이는 함께 바꿔야 칼이 가슴에서 어긋나지 않는다.
	// 나이트 몸은 무거운 기계처럼 상체가 늦게 따라오게 되어 있어(Mass Lag), 빠르게 내리꽂으면 칼이 0.4초쯤 비스듬히 남는다. 칼이 심장과 수면에 정확히 꽂히도록
	//   이 동작의 0.45~4.2초에는 애니 커브(MassLagOff)로 그 지연을 끈다.
	// 마지막 스텝은 멈춤 위치를 두지 않아 처형이 끝난 뒤(여운)에도 무릎 꿇은 자세와 일어나는 동작이 끊기지 않고 이어진다.
	JanhyangExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.90f, 1.00f, 0.f, -1.f, -1.f, 0.25f),
		MakeMotionStep(4.33f, 1.25f, 0.f, -1.f, 0.22f),
		MakeMotionStep(6.16f, 1.60f, 0.24f, 0.24f),
		MakeMotionStep(6.38f, 1.00f)
	};
	// 쳐올리는 순간부터는 힘겨루기에서 선 자리와 방향을 그대로 이어 간다.
	JanhyangExecution.MotionSteps[4].bFaceBoss = false;
	JanhyangExecution.MotionSteps[4].bReturnToStrikeStand = false;
	JanhyangExecution.MotionSteps[5].bFaceBoss = false;
	JanhyangExecution.MotionSteps[5].bWarpThroughBoss = true;
	JanhyangExecution.MotionSteps[5].WarpThroughPoint = FVector2D(-41.f, 0.f);
	JanhyangExecution.MotionSteps[5].WarpThroughDistance = 0.f;
	JanhyangExecution.MotionSteps[5].bIgnoreBossCollision = true;
	// 보스: 2타 팔로스루가 끝난 Cut2 하드컷(1.90)에 맞춰 나이트 쪽으로 돌아서(bFaceKnight) AM_Janhyang_GetUp을 1.60배속으로 재생하며 수직으로 솟아오른다.
	//   GetUp이 끝나기 직전(3.36) AM_Janhyang_Dive의 날개 접기(Fold, 0.00~1.10)를 1.83배속으로 0.60초 만에 마치고,
	//   송곳 다이브 출발(3.96)에는 같은 몽타주의 Loop 구간(1.10부터)을 1.0배속으로 다시 걸어 다이브·힘겨루기 자세는 원래 속도로 움직인다.
	//   힘겨루기(4.51~6.16) 동안에는 전용 몽타주(AM_Janhyang_Execution_Clash)로 얼굴을 칼 높이까지 낮추고, 목을 뻗어 정면으로 두 번 크게 밀어붙인다.
	//     고개나 몸을 좌우로 흔들면 머리를 젓는 것처럼 보여, 전용 동작에는 앞뒤로 누르는 힘과 잔떨림만 담았다.
	//   힘겨루기가 끝나는 순간(6.16)부터는 처형 전용 몽타주(AM_Janhyang_Execution_HeartPierce) 하나로 끝까지 이어 간다(몽타주 초 = 처형 시각 - 6.16):
	//   0~0.32 쳐올려져 뒤로 나가떨어지며 날개를 활짝 폄 → 0.93 아래에서 심장을 꿰뚫려 고개를 하늘로 젖힘 → 1.34까지 칼에 들려 올라감
	//   → 매달린 채 날개가 처지며 고개가 내려와 나이트를 내려다봄(1.58·1.96 심장 박동에 움찔, 머리는 가슴에 묻히지 않게 목을 숙이지 않는다)
	//   → 2.42 칼이 뽑히며 비틀거림 → 3.34 마지막 힘으로 날개를 치켜들고 덮쳐 옴 → 파문이 닿아 굳은 채 떨림 → 3.74부터 메아리마다 상체가 튕겨 나감
	//   → 4.16 마지막 음파에 고개를 젖히며 날아감 → 4.48 사망 몽타주(AM_Janhyang_Death)의 첫 자세와 같은 자리·자세로 끝난다.
	//   호버 컴포넌트는 발 뼈가 바닥 위 53cm보다 낮아지면 몸을 들어 올린다. 심장이 칼 높이에 오는 동안은 다리를 굽혀 발을 그 위에 두었다.
	JanhyangExecution.BossMotions = {
		MakeBossMotion(1.90f, 1.60f),
		MakeBossMotion(3.36f, 1.83f, 0.00f, -1.f),
		MakeBossMotion(3.96f, 1.00f, 1.10f, -1.f),
		MakeBossMotion(4.51f, 1.00f),
		MakeBossMotion(6.16f, 1.00f)
	};
	JanhyangExecution.BossMotions[0].bFaceKnight = true;
	// 보스 이동·공중 고도·돌진 이펙트: 바닥을 박찬 직후(2.15~3.35) 공중으로 솟으며 12.5m 뒤로 후퇴하고,
	//   3.36~3.96 상공에서 날개를 접으며 공기 흡입 예고(DiveCharge)를 켠 뒤,
	//   3.96~4.51 소닉붐·압축 파면·바람 줄기·날개 궤적과 함께 공중에서 지면까지 고속 몸통박치기로 직선 쇄도한다(충돌 순간 돌진 이펙트 정리).
	//   4.51부터 0.95초 동안 나이트를 4m 밀고 나가다 점점 힘이 줄어 멈춘다(처음 자리에서 뒤 1m → 앞 3m). 나이트는 턱을 따라 함께 밀려난다(Struggle.ContactBone).
	//   4.51부터는 나이트를 향해 돌지 않는다. 꿰뚫고 밀고 나가는 동안 나이트가 잔향 중심을 지나가므로 계속 돌면 몸이 뒤집힌다.
	//   칼을 내리꽂은 뒤 10.12~10.50(4m)·10.62~10.86(2.5m)에는 메아리와 마지막 음파에 밀려나는 만큼 실제 위치를 옮긴다. 전용 동작 안의 몸 위치는 같은 거리·같은 곡선으로
	//   되돌아오게 만들어 두었으므로(합치면 매끄럽게 밀려난다) 이 시각과 거리도 전용 동작과 함께 바꾼다.
	JanhyangExecution.BossMoves = {
		MakeBossMove(2.15f, 1.20f, 1250.f, 0.f, EknightExecutionAirborneMode::Rise, 1.05f, false, false, false, true),
		MakeBossMove(3.36f, 0.60f, 1250.f, 0.f, EknightExecutionAirborneMode::Keep, 0.f, true, false, false, true),
		MakeBossMove(3.96f, 0.55f, 100.f, 1.45f, EknightExecutionAirborneMode::Descend, 0.55f, false, true, true, true),
		MakeBossMove(4.51f, 0.95f, -300.f, 0.60f, EknightExecutionAirborneMode::Keep, 0.f, false, false, false, false),
		MakeBossMove(10.12f, 0.38f, 100.f, 0.f, EknightExecutionAirborneMode::Keep, 0.f, false, false, false, false),
		MakeBossMove(10.62f, 0.24f, 350.f, 0.f, EknightExecutionAirborneMode::Keep, 0.f, false, false, false, false)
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
	// 힘겨루기: 송곳 몸통박치기를 퍼펙트 패링으로 받아 낸 순간(4.51)부터 1.65초. 밀고 나가는 거리는 BossMoves(4.51)가, 밀어붙이는 자세는 전용 몽타주가 맡으므로
	//   여기서는 본체를 따로 밀거나 기울이지 않는다(BossPushDistance·BossPitchStrain·BossRollThrash 0. 몸을 좌우로 기울이면 고개를 젓는 것처럼 보인다).
	//   나이트는 턱과의 간격(156cm: 칼날까지 0.7m + 턱뼈에서 주둥이 끝까지 0.85m)을 지키며 턱을 따라 밀려나고, 끝(6.16)에는 잔향을 위로 쳐올린다.
	//   불꽃이 튈 때마다 화면을 흔들어(SparkShake) 맞대고 버티는 무게가 느껴지게 하고, 얼굴을 맞댄 모습이 가려지지 않게 큰 섬광이 없는 불꽃(NS_Knight_RepairWeldSpark)을 쓴다.
	JanhyangExecution.Struggle.StartTime = 4.51f;
	JanhyangExecution.Struggle.EndTime = 6.16f;
	JanhyangExecution.Struggle.ContactBone = TEXT("jaw");
	JanhyangExecution.Struggle.ContactStandOff = 156.f;
	JanhyangExecution.Struggle.ApproachSeconds = 0.f;
	JanhyangExecution.Struggle.KnightPushback = 6.f;
	JanhyangExecution.Struggle.PushPeakProgress = 0.65f;
	JanhyangExecution.Struggle.PushEaseExponent = 1.6f;
	JanhyangExecution.Struggle.PushEndAmount = 0.0f;
	JanhyangExecution.Struggle.PushReturnEaseExponent = 2.0f;
	JanhyangExecution.Struggle.TrembleDistance = 2.f;
	JanhyangExecution.Struggle.TrembleFrequency = 11.f;
	JanhyangExecution.Struggle.TrembleScaleStart = 0.75f;
	JanhyangExecution.Struggle.TrembleScalePeak = 1.3f;
	JanhyangExecution.Struggle.MontageStrain = 0.010f;
	JanhyangExecution.Struggle.SparkEffectScale = 0.60f;
	JanhyangExecution.Struggle.SparkVolume = 0.16f;
	JanhyangExecution.Struggle.SparkInterval = 0.26f;
	JanhyangExecution.Struggle.SparkIntervalEndScale = 0.60f;
	JanhyangExecution.Struggle.SparkIntervalJitter = 0.35f;
	JanhyangExecution.Struggle.SparkScaleJitter = 0.35f;
	JanhyangExecution.Struggle.SparkShake = 0.22f;
	JanhyangExecution.Struggle.BossPushDistance = 0.f;
	JanhyangExecution.Struggle.BossTrembleDistance = 0.f;
	JanhyangExecution.Struggle.BossPitchStrain = 0.f;
	JanhyangExecution.Struggle.BossRollThrash = 0.f;
	JanhyangExecution.Struggle.BossThrashFrequency = 3.2f;
	// 타격: 강베기 2타(0.41·1.42) → 2.00 이륙(물보라·포효) → 3.96 송곳 다이브 출발 파열음·흔들림
	//   → 4.33 직전 패링 가드 올리기 → 4.51 몸통박치기 퍼펙트 패링(패링 섬광·히트스톱·짧은 슬로모션·강철 패링 울림과 힘겨루기 음향 베드,
	//     어깨 너머 근접 컷에서는 패링 섬광이 렌즈 가까이 커 보여 배율을 1.10으로 줄였다)
	//   → 4.62·4.76·4.92·5.10·5.30 밀려나는 발밑에서 튀는 물살 → 6.16 쳐올리기 → 6.62 나가떨어진 잔향이 수면을 딛는 물보라 → 6.83 튀어 나가는 순간 부스터 소리와 발밑 물보라
	//   → 7.09 심장을 꿰뚫는 순간(0.10초 멈춤 → 0.14배에서 1.1초 동안 점점 빨라지는 슬로, 흑백에서 색이 터짐, 심핵이 깨지는 소리) → 7.11 튀는 비늘 조각
	//   → 7.13 등 쪽으로 뚫고 나온 음파 고리 → 7.62 소리가 사라지고 이명만 남음 → 7.84·8.22 심장 박동(북소리)마다 수면에 번지는 파문
	//   → 8.58 칼이 뽑히는 소리와 비늘 조각 → 9.10 잔향의 마지막 포효와 날갯짓에 튀는 물보라 → 9.46 칼을 치켜든 순간 짧은 슬로(0.30배 0.35초)
	//   → 9.70 칼을 수면에 내리꽂음(0.06초 멈춤, 칼끝에서 물보라와 파문) → 9.80 뒤따르는 큰 파문 → 9.92 파문이 잔향에게 닿음(이명)
	//   → 10.06 심장이 울려 터지는 첫 메아리(0.04초 멈춤) → 10.23·10.33·10.41 점점 커지며 잦아지는 메아리 → 10.52 마지막 음파와 물기둥(0.08초 멈춤 → 0.15배에서
	//   1.0초 동안 점점 빨라지는 슬로, 색이 터짐) → 10.54 멀리 퍼져 나가는 파문 → 10.65 더 크게 솟는 두 번째 물기둥.
	//   메아리는 나이트가 아니라 잔향 뼈 자리에서(EffectBossBone), 내리꽂는 파문은 칼끝에서 낸다(bSpawnEffectAtBladeTip). 파문은 세로로 서는 음파 고리(NS_Janhyang_SonicBurst)를
	//   수면(바닥에서 0.52m 위)에 눕혀 쓴다(보조 이펙트의 SecondaryEffectHeight·SecondaryEffectRotation).
	//   그로기 타격 큐와 처형 막타의 주황 불꽃은 푸른 음파와 섞여 쓰지 않고, 꿰뚫는 순간에도 음파 섬광(NS_Janhyang_SonicParry)을 쓴다.
	//   어두운 밤 배경에서 화면이 뿌옇게 바래지 않게 섬광 세기를 낮춘다.
	JanhyangExecution.Impacts = {
		MakeImpactEvent(0.41f, 0.10f, 0.30f, 0.30f, 1.20f, 0.f, 0.10f, 1.20f, 0.75f, false, true),
		MakeImpactEvent(1.42f, 0.16f, 0.15f, 0.55f, 1.80f, 0.f, 0.10f, 1.15f, 0.90f, false, true),
		MakeImpactEvent(2.00f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.12f, 1.00f, 0.50f, false, false),
		MakeImpactEvent(3.96f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.00f, 1.00f, false, false),
		MakeImpactEvent(4.33f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(4.51f, 0.12f, 0.38f, 0.24f, 0.85f, 0.03f, 0.07f, 1.10f, 1.00f, false, true),
		MakeImpactEvent(4.62f, 0.f, 1.f, 0.f, 0.18f, 0.f, 0.10f, 1.f, 1.40f, true, false),
		MakeImpactEvent(4.76f, 0.f, 1.f, 0.f, 0.14f, 0.f, 0.10f, 1.f, 1.30f, true, false),
		MakeImpactEvent(4.92f, 0.f, 1.f, 0.f, 0.12f, 0.f, 0.10f, 1.f, 1.10f, true, false),
		MakeImpactEvent(5.10f, 0.f, 1.f, 0.f, 0.10f, 0.f, 0.10f, 1.f, 0.90f, true, false),
		MakeImpactEvent(5.30f, 0.f, 1.f, 0.f, 0.08f, 0.f, 0.10f, 1.f, 0.70f, true, false),
		MakeImpactEvent(6.16f, 0.06f, 1.f, 0.f, 0.95f, 0.04f, 0.07f, 1.85f, 1.00f, false, true),
		MakeImpactEvent(6.62f, 0.f, 1.f, 0.f, 0.30f, 0.f, 0.10f, 1.f, 1.60f, false, false),
		MakeImpactEvent(6.83f, 0.f, 1.f, 0.f, 0.55f, 0.f, 0.10f, 1.f, 1.20f, true, false),
		MakeImpactEvent(7.09f, 0.10f, 0.14f, 1.10f, 0.80f, 0.03f, 0.08f, 0.45f, 1.40f, false, true),
		MakeImpactEvent(7.11f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.60f, 1.f, false, true),
		MakeImpactEvent(7.13f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.00f, 0.90f, false, false),
		MakeImpactEvent(7.62f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(7.84f, 0.f, 1.f, 0.f, 0.10f, 0.f, 0.10f, 1.f, 1.10f, false, false),
		MakeImpactEvent(8.22f, 0.f, 1.f, 0.f, 0.10f, 0.f, 0.10f, 1.f, 1.40f, false, false),
		MakeImpactEvent(8.58f, 0.f, 1.f, 0.f, 0.50f, 0.f, 0.10f, 1.60f, 1.40f, false, false),
		MakeImpactEvent(9.10f, 0.f, 1.f, 0.f, 0.35f, 0.f, 0.10f, 1.f, 1.80f, false, false),
		MakeImpactEvent(9.46f, 0.f, 0.30f, 0.35f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(9.70f, 0.06f, 1.f, 0.f, 1.00f, 0.03f, 0.08f, 0.90f, 1.30f, true, false),
		MakeImpactEvent(9.73f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.10f, true, false),
		MakeImpactEvent(9.80f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.90f, true, false),
		MakeImpactEvent(9.92f, 0.f, 1.f, 0.f, 0.15f, 0.f, 0.10f, 0.50f, 1.00f, false, false),
		MakeImpactEvent(10.06f, 0.04f, 1.f, 0.f, 0.55f, 0.03f, 0.08f, 0.80f, 1.20f, false, false),
		MakeImpactEvent(10.23f, 0.f, 1.f, 0.f, 0.35f, 0.f, 0.10f, 0.95f, 1.40f, false, false),
		MakeImpactEvent(10.33f, 0.f, 1.f, 0.f, 0.40f, 0.f, 0.10f, 1.15f, 1.60f, false, false),
		MakeImpactEvent(10.41f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.35f, 1.80f, false, false),
		MakeImpactEvent(10.52f, 0.08f, 0.15f, 1.00f, 1.00f, 0.05f, 0.12f, 1.30f, 1.40f, false, false),
		MakeImpactEvent(10.54f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.80f, 2.60f, false, false),
		MakeImpactEvent(10.65f, 0.f, 1.f, 0.f, 0.35f, 0.f, 0.10f, 1.f, 2.00f, false, false)
	};
	// 0~5 앞부분, 6~10 밀려나는 물살, 11 쳐올리기, 12 착지, 13 돌진, 14~16 관통, 17 이명, 18·19 박동, 20 뽑기, 21 포효, 22 치켜들기, 23~25 내리꽂기, 26 파문 도착, 27~30 메아리, 31~33 마지막.
	// 34·35는 처음 두 강베기의 멈춤이 풀리는 순간의 흔들림과 물보라(AddOpeningHeavyHits).
	FOpeningHitTuning JanhyangHits;
	JanhyangHits.Shove = 0.7f;
	JanhyangHits.Lift = 1.7f;
	JanhyangHits.Dust = 1.6f;
	JanhyangHits.Light = 220.f;
	AddOpeningHeavyHits(JanhyangExecution, JanhyangHits);
	JanhyangExecution.Impacts[12].EffectBossBone = TEXT("pelvis");
	JanhyangExecution.Impacts[21].EffectBossBone = TEXT("pelvis");
	JanhyangExecution.Impacts[14].bSlowMotionRamp = true;
	JanhyangExecution.Impacts[14].ColorBurstSaturation = 1.35f;
	JanhyangExecution.Impacts[14].ColorBurstContrast = 1.15f;
	JanhyangExecution.Impacts[14].ColorBurstSeconds = 0.45f;
	for (const int32 Index : { 16, 17, 18, 19, 20, 26, 27, 28, 29, 30, 31, 32, 33 })
	{
		JanhyangExecution.Impacts[Index].EffectBossBone = TEXT("spine_02");
	}
	for (const int32 Index : { 23, 24, 25 })
	{
		JanhyangExecution.Impacts[Index].bSpawnEffectAtBladeTip = true;
	}
	// 수면에 눕히는 파문: 등 쪽 음파(16), 심장 박동 두 번(18·19), 내리꽂은 칼끝(24·25), 파문 도착(26), 메아리(27~30), 마지막 음파 뒤(32).
	for (const int32 Index : { 16, 18, 19, 24, 25, 26, 27, 28, 29, 30, 32 })
	{
		JanhyangExecution.Impacts[Index].SecondaryEffectHeight = 52.f;
		JanhyangExecution.Impacts[Index].SecondaryEffectRotation = FRotator(90.f, 0.f, 0.f);
	}
	JanhyangExecution.Impacts[31].bSlowMotionRamp = true;
	JanhyangExecution.Impacts[31].ColorBurstSaturation = 1.30f;
	JanhyangExecution.Impacts[31].ColorBurstContrast = 1.15f;
	JanhyangExecution.Impacts[31].ColorBurstSeconds = 0.60f;
	// 그로기식 연출(잔열 처형과 같은 방식): 쳐올려진 잔향이 가슴을 드러내는 순간(6.30)부터 튀어 나가는 순간(6.80)까지 게임 속도를 0.4배로 늦추고
	//   흑백으로 가라앉히며 화면 가장자리 당김·먹먹한 배경 음악을 건다. 꿰뚫는 순간 다시 느려지며 색을 터뜨린다.
	JanhyangExecution.ApproachSlowStartTime = 6.30f;
	JanhyangExecution.ApproachSlowSpeed = 0.40f;
	JanhyangExecution.ApproachSlowEnterSeconds = 0.15f;
	JanhyangExecution.ApproachWhipTime = 6.80f;
	JanhyangExecution.ApproachWhipSeconds = 0.05f;
	JanhyangExecution.ApproachZoomDegrees = 0.f;
	JanhyangExecution.ApproachZoomEnterSeconds = 1.f;
	JanhyangExecution.ApproachZoomReturnSeconds = 0.18f;
	JanhyangExecution.bApproachRadialPull = true;
	JanhyangExecution.bApproachMuffleAudio = true;
	JanhyangExecution.ApproachSaturation = 0.12f;
	JanhyangExecution.ApproachContrast = 1.10f;
	JanhyangExecution.ApproachVignetteIntensity = 0.55f;
	// 정적: 들어 올리던 힘이 다하는 순간(7.62)부터 칼이 뽑히는 순간(8.56)까지 흑백·먹먹한 소리로 숨을 죽였다가 한 번에 푼다.
	JanhyangExecution.HushStartTime = 7.62f;
	JanhyangExecution.HushEndTime = 8.56f;
	JanhyangExecution.HushEnterSeconds = 0.25f;
	// 기 모으기: 이펙트와 소리는 BP_Knight에서 정한다(바람결이 칼날과 나이트 둘레를 감고, 풀차지 순간 칼날에 작은 음파 고리가 터진다. 칼날에 더 감는 풀차지 이펙트는 비워 둔다).
	//   밤 수면에서는 잔열의 풀차지 섬광(NS_Knight_ParrySpark)이 나이트를 하얗게 덮어 버려, 빛 덩어리가 없는 음파 고리(NS_Janhyang_SonicBurst)를 작게 줄여 쓴다.
	//   6.42 시작(칼을 겨누며) → 6.73 풀차지 → 6.81 해방(튀어 나가기) → 7.58 밀고 나가던 힘이 다하면 칼날 기운이 심장 속으로 사라진다.
	JanhyangExecution.ChargeStartTime = 6.42f;
	JanhyangExecution.ChargeFullTime = 6.73f;
	JanhyangExecution.ChargeReleaseTime = 6.81f;
	JanhyangExecution.ChargeEndTime = 7.58f;
	JanhyangExecution.bChargeSwordEffectOnBlade = true;
	JanhyangExecution.bChargeFullSwordEffectOnBlade = false;
	JanhyangExecution.ChargeSwordLengthScale = 1.f;
	JanhyangExecution.ChargeAuraScale = 2.f;
	JanhyangExecution.ChargeFullEffectScale = 0.24f;
	JanhyangExecution.ChargeFullShake = 0.45f;
	JanhyangExecution.ChargeLoopFadeSeconds = 0.15f;
	// 컷: 0.00 강베기 2타(Cut1) → 1.90 이륙·후퇴 로우앵글 와이드(Cut2) → 3.05 상공 날개 접기·송곳 다이브를 나이트 등 뒤 망원으로 따라가는 컷(Cut3)
	//   → 4.28 쇄도하는 몸통박치기를 퍼펙트 패링으로 받아 내는 순간을 어깨 너머에서(Cut4) → 4.88 물살을 가르며 밀려나다 버티는 힘겨루기를 옆에서 따라가는 컷(Cut5)
	//   → 6.16 쳐올리기·흑백 슬로 기 모으기·튀어 나가기 뒤쪽 사선 로우앵글(Cut6) → 7.04 칼끝이 닿기 직전 끊어 꿰뚫어 올리는 컷(Cut7)
	//   → 7.64 정적 속 심장 박동과 파문을 넓게 잡는 컷(Cut8) → 8.50 칼을 뽑는 순간부터 덮쳐 오는 잔향을 나이트 등 뒤에서 올려다보는 컷(Cut9)
	//   → 9.44 칼을 치켜든 순간의 슬로부터, 내리꽂은 칼에서 파문이 달려가고 메아리가 터지는 것을 옆에서 넓게(Cut10).
	JanhyangExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-32.f, 1.55f, -0.05f, -0.1f, 46.f, 0.2f, 0.f, 0.3f, true, 0.55f, 0.18f)),
		MakeCut(1.90f, MakeDefaultShot(-26.f, 1.35f, 0.1f, -0.08f, 58.f, 0.2f, 0.f, 0.3f, true, 0.60f, 0.04f)),
		MakeCut(3.05f, MakeDefaultShot(-14.f, 1.50f, 0.f, -0.10f, 36.f, 0.20f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(4.28f, MakeDefaultShot(-20.f, 1.50f, 0.f, -0.10f, 52.f, 0.20f, 0.f, 0.3f, true, 0.f, 0.10f)),
		MakeCut(4.88f, MakeDefaultShot(-62.f, 1.40f, 0.f, -0.10f, 56.f, 0.12f, 0.f, 0.3f, true, 0.50f, 0.06f)),
		MakeCut(6.16f, MakeDefaultShot(-38.f, 1.20f, 0.02f, -0.10f, 58.f, 0.25f, 0.f, 0.3f, true, 0.90f, 0.06f)),
		MakeCut(7.04f, MakeDefaultShot(-60.f, 1.20f, 0.02f, -0.05f, 60.f, 0.12f, 0.f, 0.3f, true, 0.50f, 0.f)),
		MakeCut(7.64f, MakeDefaultShot(-62.f, 1.75f, 0.12f, -0.04f, 52.f, 0.20f, 0.f, 0.3f, true, 0.45f, 0.08f)),
		MakeCut(8.50f, MakeDefaultShot(-28.f, 1.40f, 0.05f, -0.05f, 60.f, 0.15f, 0.f, 0.3f, true, 0.50f, 0.f)),
		MakeCut(9.44f, MakeDefaultShot(-70.f, 1.75f, 0.12f, -0.04f, 56.f, 0.15f, 0.f, 0.4f, true, 0.45f, 0.f))
	};
	// 보스 반응: 두 강베기에 움찔·비명, 쳐올려지는 순간 아주 짧게 움찔한다.
	//   심장을 꿰뚫린 뒤로는 전용 몽타주가 움찔거림까지 담고 있어 움찔을 더하지 않고(칼이 가슴에서 어긋나 보인다) 목소리만 낸다.
	//   마지막 음파(10.52)는 마주 선 방향에서 목 뼈에 강한 물리 충격을 주면 히트스톱 중 머리가 가슴 쪽으로 접혀 들어가므로 물리 킥을 끄고 사망 비명을 낸다.
	JanhyangExecution.BossPhysicsBone = TEXT("neck_01");
	JanhyangExecution.BossReactions = {
		MakeBossReaction(0.41f, 0.12f, 0.55f),
		MakeBossReaction(1.42f, 0.15f, 0.65f),
		MakeBossReaction(6.16f, 0.10f, 0.25f),
		MakeBossReaction(7.09f, 0.f, 0.30f),
		MakeBossReaction(10.52f, 0.f, 0.70f, true)
	};
	// 여운: 칼을 꽂고 무릎 꿇은 나이트의 등 뒤에서, 몸부림치다 수면으로 무너지는 잔향을 함께 본다(구도는 "Exec_Janhyang_Finale").
	//   사망 몽타주에서 잔향이 수면에 닿는 것은 시작하고 약 2초 뒤이고, 그 뒤 나이트가 일어나 칼을 돌려 세우므로 여운을 길게 둔다.
	JanhyangExecution.FinaleSeconds = 3.8f;
	JanhyangExecution.FinaleShot = MakeDefaultShot(-24.f, 2.0f, 0.1f, 0.2f, 58.f, 0.5f, 0.f, 1.1f, true, 0.f, 0.06f);
	JanhyangExecution.FinaleSlowMotionDilation = 0.6f;
	JanhyangExecution.FinaleSlowMotionSeconds = 0.5f;

	// 흑관 처형(13컷 + 여운) 「입안에서 머리 꿰뚫기」: 외갑 강베기 2타(Cut1) → 몸을 일으켜 고개를 높이 치켜드는 흑관 로우앵글 와이드(Cut2)
	//   → 고개를 젖혀 입에서 화염구를 터뜨리는 흑관 머리를 발치에서 올려다보는 로우앵글(Cut3, 보스가 주인공)
	//   → 나이트 어깨 뒤에서 렌즈로 달려드는 화염구 클로즈업(Cut4, 공중 비행 궤적은 보여 주지 않는다)
	//   → 대검으로 화염구를 받아 버티는 나이트 정면 근접(Cut5, 틸트·흔들림) → 강베기로 화염구를 쳐 올리는 튕겨내기(Cut6, 히트스톱·섬광)
	//   → 얼굴에서 터진 화염구에 젖혀졌다가 앞발로 땅을 찍으며 내려오는 흑관 로우앵글 와이드(Cut7)
	//   → 목을 치켜들었다가 물어 오는 부리를 대검으로 받아 내는 순간을 나이트 등 뒤에서(Cut8) → 부리에 물린 칼날을 버티다 한쪽 무릎까지 짓눌리는 측면 근접(Cut9)
	//   → 턱을 쳐올리고 무릎 꿇은 채 칼을 세우는 나이트와 그 머리 위에서 불이 차오르는 입(Cut10, 흑백 슬로)
	//   → 솟구쳐 일어서며 내려오는 입안에서 부리 위로 꿰뚫고, 갇힌 불이 새어 나오는 컷(Cut11) → 넣은 방향 그대로 칼을 뽑아 물러나며 털어 내는 컷(Cut12)
	//   → 돌아서서 걸어 나오는 나이트 뒤로 흑관이 날개를 펴고 일어서 마지막 불을 뿜으려다 머리 안에서 터져 무너지는 정면 컷(Cut13) → 여운(Finale).
	//   처형 내내 나이트의 발은 땅에서 떨어지지 않는다.
	//   흑관 메시는 위턱과 아래턱의 살이 붙어 있어 턱을 20°보다 크게 벌리면 입 옆 살이 늘어난다. 그래서 나이트는 입안에 들어가지 않고, 비어 있는 부리 끝으로 칼날을 문다.
	// 컷은 모두 같은 쪽(Yaw 음수)에서 잡아 컷이 바뀌어도 나이트와 흑관 머리의 좌우가 뒤집히지 않게 한다(구도는 카메라 컴포넌트 "Exec_Heukgwan_CutN").
	HeukgwanExecution.ExecutionSpotBone = TEXT("head");
	HeukgwanExecution.Duration = 12.90f;
	// 아래 단일 타격 값은 Impacts가 비어 있을 때만 쓰는 예비 값이다(꿰뚫는 시각에 맞춘다).
	HeukgwanExecution.ImpactDelay = 8.58f;
	HeukgwanExecution.MontagePlayRate = 0.88f;
	HeukgwanExecution.HitStop = 0.18f;
	HeukgwanExecution.SlowMotionDilation = 0.32f;
	HeukgwanExecution.SlowMotionSeconds = 0.58f;
	HeukgwanExecution.ShakeIntensity = 1.50f;
	HeukgwanExecution.FlashAlpha = 0.0f;
	HeukgwanExecution.FlashDuration = 0.08f;
	// 나이트: 강베기 2타(0.00·0.86)를 끝까지 휘두른 뒤 1.85 몽타주를 부드럽게 내려 자연스러운 기본 대기(Idle) 자세로 기상·발사를 지켜본다.
	//   → 화염구가 닿기 0.18초 전(3.73) 대기 자세에서 빠르게 대검을 올려(1.25배속) 도착 순간(3.91) 정확히 퍼펙트 패링으로 받아 내고 버틴다.
	//   → 4.65 칼에 막힌 화염구를 강베기(Heavy_2, 휘두르기 직전 0.30초부터)로 쳐 올려 흑관 얼굴로 되돌려 보낸다.
	//   → 5.55 머리 꿰뚫기 몽타주(AM_Knight_Execution_SkullPierce) 하나로 처형 끝과 여운까지 이어 간다.
	// 머리 꿰뚫기 몽타주(몽타주 초 = 처형 시각 - 5.55, 히트스톱만큼씩 늦어져 물린 뒤 0.12, 쳐올린 뒤 0.17, 꿰뚫은 뒤 0.29, 폭발 뒤 0.39 늦다):
	//   0~0.62 휘두른 칼을 돌려 세우며 파고듦 → 0.75 가로로 누인 칼날(왼손은 칼날을 받친다)로 부리를 받음 → 1.95까지 0.6m 밀리며 한쪽 무릎을 꿇음
	//   → 2.12~2.30 턱을 쳐올림 → 2.62까지 칼을 돌려 세워 두 손으로 쥐고 무릎 꿇음 → 2.74~2.86 일어서며 수직에 가깝게 찔러 올림(칼 각도 77도)
	//   → 3.25까지 머리를 들어 올림(69도) → 4.02~4.15 찌른 직선 그대로 칼을 뽑음 → 4.62까지 물러나며 칼을 바깥으로 털어 냄 → 5.10까지 왼쪽으로 돌아섬
	//   → 칼을 늘어뜨린 채 걸어 나가 8.89에 멈춰 섬. 뒤에서 머리가 터져도 돌아보지 않는다.
	// 돌진 끝(모션 워핑 창 0.62)은 흑관 앞 11.28m 자리다(WarpThroughPoint). 그 뒤로 밀리고 물러나는 거리는 흑관 전용 동작과 똑같이 맞춰 두었으므로,
	//   두 몽타주(나이트·흑관의 SkullPierce)와 이 자리, 두 시작 시각(5.55·5.18)의 차이는 함께 바꿔야 칼과 부리가 어긋나지 않는다.
	// 나이트 몸은 무거운 기계처럼 상체가 늦게 따라오게 되어 있어(Mass Lag), 맞물리는 동안(0.60~4.4초)에는 애니 커브(MassLagOff)로 그 지연을 끈다.
	//   왼손이 칼날을 받치거나 비어 있는 동안에는 양손 자루 보정도 끈다(TwoHandGripOff).
	HeukgwanExecution.MotionSteps = {
		MakeMotionStep(0.f, 0.95f),
		MakeMotionStep(0.86f, 1.00f),
		MakeMotionStep(1.85f, 1.00f, 0.f, -1.f, -1.f, 0.25f),
		MakeMotionStep(3.73f, 1.25f, 0.f, -1.f, 0.22f),
		MakeMotionStep(4.65f, 1.00f, 0.30f, 0.30f),
		MakeMotionStep(5.55f, 1.00f)
	};
	// 강베기로 나아간 자리에서 그대로 파고든다. 부리와 얼굴을 맞대므로 보스 캡슐에 막히거나 밀려나지 않게 한다.
	HeukgwanExecution.MotionSteps[5].bReturnToStrikeStand = false;
	HeukgwanExecution.MotionSteps[5].bWarpThroughBoss = true;
	HeukgwanExecution.MotionSteps[5].WarpThroughPoint = FVector2D(1128.f, 0.f);
	HeukgwanExecution.MotionSteps[5].WarpThroughDistance = 0.f;
	HeukgwanExecution.MotionSteps[5].bIgnoreBossCollision = true;
	// 보스: 2타 팔로스루 뒤 Cut2 하드컷(1.85)에 맞춰 몸을 일으키고(AM_Heukgwan_GetUp), 2.53 고개를 높이 치켜들었다가 입에서 화염구를 내쏘는 자세
	//   (AM_Heukgwan_BreathShot, 1.40배속)의 발사 순간(0.90, 약 0.83초 뒤인 3.36)에 멈춘다. 이 몽타주 자체의 화염구(0.96)와 바닥 불길(1.05)은
	//   나이트를 비켜 바닥으로 떨어지므로 그 전에 멈추고, 칼로 날아오는 화염구는 Projectiles로 띄운다(입 충전 불빛·발사음은 몽타주 그대로 난다).
	//   되돌아간 화염구가 얼굴에서 터지고 히트스톱이 풀리는 순간(5.18)부터 전용 동작(AM_Heukgwan_Execution_SkullPierce) 하나로 처형 끝까지 이어 간다.
	// 전용 동작(몽타주 초 = 처형 시각 - 5.18, 나이트 몽타주보다 0.37 빠르다): 발사 자세(0.90)에서 이어받아 폭발에 고개가 젖혀짐 → 0.71 앞발로 땅을 찍음
	//   → 0.97 목을 치켜들고 턱을 벌림 → 1.12 부리로 칼날을 물어 짓누름 → 2.67 턱이 쳐올려짐 → 3.11 입을 벌린 채 머리 위에서 불을 모음
	//   → 3.23 입안에서 머리 위로 꿰뚫려 들어 올려짐(3.75·4.11 갇힌 불이 튈 때마다 움찔) → 4.52 칼이 빠지며 고개가 튕김 → 5.42까지 날개를 펴고 일어섬
	//   → 5.59·5.73·5.84 머리 안에서 작은 폭발 → 5.95 큰 폭발에 고개가 뒤로 꺾임 → 6.87 앞으로 무너져 땅에 닿고 사망 몽타주(ExecutedDown)의 첫 자세로 끝난다.
	HeukgwanExecution.BossMotions = {
		MakeBossMotion(1.85f, 1.15f),
		MakeBossMotion(2.53f, 1.40f, 0.f, 0.90f),
		MakeBossMotion(5.18f, 1.00f)
	};
	// 처형 자리가 벽 때문에 옆으로 돌아가 잡혀도 두 전용 동작의 축이 맞도록, 일어설 때(하드컷)와 전용 동작을 시작할 때 나이트를 마주 본다.
	HeukgwanExecution.BossMotions[0].bFaceKnight = true;
	HeukgwanExecution.BossMotions[2].bFaceKnight = true;
	// 힘겨루기: 화염구를 퍼펙트 패링으로 받아 낸 순간(3.91)부터 칼에 막힌 화염구에 밀렸다가(구간 60%) 끝(4.65)에 버텨 내고 강베기로 쳐 낸다.
	//   맞물린 보스 부위가 없어 자리는 옮기지 않고 밀리기만 하며, 칼날 가운데(화염구가 막힌 자리)에서 불꽃이 촘촘히 튀고
	//   튈 때마다 화면이 흔들려 정면 수비 컷(Cut5)에서 불을 받아 내는 압력이 보이게 한다.
	//   멈춘 BreathShot도 흔들림만큼 앞뒤로 움직이므로 몽타주 화염구(0.96) 전에 머물도록 흔들림을 작게 둔다.
	HeukgwanExecution.Struggle.StartTime = 3.91f;
	HeukgwanExecution.Struggle.EndTime = 4.65f;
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
	HeukgwanExecution.Struggle.SparkShake = 0.30f;
	// 투사체: 3.36 흑관 입에서 화염구가 터져 나와(입 앞 화염 폭발) 0.55초 동안 살짝 휘며 날아와 3.91 나이트 칼에 부딪히고(칼 위 화염 폭발),
	//   0.87초 동안 칼에 막혀 버틴다. 4.78 강베기에 튕겨(칼날 섬광) 흑관 머리로 0.30초 만에 되날아가 5.08 얼굴에서 크게 터진다(화염구 착탄 폭발).
	// 보스 배율 화염구(ShotBall)는 입자 크기가 월드 단위로 고정돼 나이트를 통째로 덮으므로, 날아가는 화염구는 흑관 3연발 브레스의 나이트 대상
	//   화염구 이펙트를 줄여 쓴다(이펙트는 BP_Knight에서 정한다). 나이트 어깨 뒤 돌진 컷에서는 렌즈 가까이 커 보이고,
	//   칼에 막힌 뒤 정면 수비 컷에서는 나이트 상반신을 덮지 않는 크기다.
	HeukgwanExecution.Projectiles.SetNum(2);
	HeukgwanExecution.Projectiles[0].StartTime = 3.36f;
	HeukgwanExecution.Projectiles[0].FlightSeconds = 0.55f;
	HeukgwanExecution.Projectiles[0].HoldSeconds = 0.87f;
	HeukgwanExecution.Projectiles[0].BossSocket = TEXT("mouth");
	HeukgwanExecution.Projectiles[0].bFromBlade = false;
	HeukgwanExecution.Projectiles[0].ArcHeight = 40.f;
	HeukgwanExecution.Projectiles[0].EffectScale = 0.65f;
	HeukgwanExecution.Projectiles[0].LaunchEffectScale = 2.0f;
	HeukgwanExecution.Projectiles[0].ArrivalEffectScale = 0.4f;
	HeukgwanExecution.Projectiles[1].StartTime = 4.78f;
	HeukgwanExecution.Projectiles[1].FlightSeconds = 0.30f;
	HeukgwanExecution.Projectiles[1].HoldSeconds = 0.f;
	HeukgwanExecution.Projectiles[1].BossSocket = TEXT("head");
	HeukgwanExecution.Projectiles[1].bFromBlade = true;
	HeukgwanExecution.Projectiles[1].ArcHeight = 40.f;
	HeukgwanExecution.Projectiles[1].EffectScale = 0.85f;
	HeukgwanExecution.Projectiles[1].LaunchEffectScale = 0.70f;
	HeukgwanExecution.Projectiles[1].ArrivalEffectScale = 1.15f;
	// 불빛: 어두운 동굴에서 검은 몸이 묻히지 않게, 입안의 불이 나이트와 머리를 실제로 비춘다(이펙트는 BP_Knight에서 정한다).
	//   6.42 부리가 칼날을 문 직후부터 입안에서 불이 새기 시작해 꿰뚫리는 순간(8.58)까지 커진다 → 8.60 꿰뚫린 뒤 갇힌 불이 입가로 새어 나와 잦아든다
	//   → 8.60 부리 위로 뚫고 나온 칼끝을 카메라 쪽에서 불빛으로 비춘다(칼을 뽑는 9.90까지, 조명만. 배경이 어두운 바위여도 칼이 보이게 하고, 불길 이펙트는 칼을 가려 넣지 않는다) → 10.69 일어서며 마지막 불을 다시 끌어모은다
	//   → 11.42 터진 머리가 타오르며 꺼져 간다. 입 소켓(mouth)은 X가 입 밖, Y가 카메라 쪽, Z가 턱 쪽이라 Offset X를 음수로 두면 입안, Z를 음수로 두면 부리 위쪽이다.
	HeukgwanExecution.BossGlows = {
		MakeBossGlow(6.42f, 8.58f, TEXT("mouth"), FVector(-70.f, 0.f, 0.f), 0.40f, 1.90f, FLinearColor(1.f, 0.42f, 0.13f), 160.f, 900.f, 900.f, 0.35f, 11.f, 0.12f),
		MakeBossGlow(8.60f, 10.60f, TEXT("mouth"), FVector(-60.f, 0.f, 0.f), 0.45f, 0.40f, FLinearColor(1.f, 0.36f, 0.10f), 420.f, 120.f, 800.f, 0.60f, 7.f, 0.30f),
		MakeBossGlow(8.60f, 9.90f, TEXT("mouth"), FVector(-50.f, 70.f, -105.f), 1.f, 1.f, FLinearColor(1.f, 0.44f, 0.16f), 640.f, 420.f, 420.f, 0.35f, 10.f, 0.15f),
		MakeBossGlow(10.69f, 11.42f, TEXT("mouth"), FVector(-60.f, 0.f, 0.f), 1.20f, 4.00f, FLinearColor(1.f, 0.42f, 0.13f), 200.f, 2600.f, 1800.f, 0.35f, 13.f, 0.05f),
		MakeBossGlow(11.44f, 12.88f, TEXT("mouth"), FVector(-110.f, 0.f, 0.f), 3.20f, 2.00f, FLinearColor(1.f, 0.36f, 0.10f), 2400.f, 200.f, 1800.f, 0.55f, 8.f, 0.02f)
	};
	// 타격: 강베기 2타(0.41·1.42) → 2.03 일어서는 흑관의 울부짖음(지면 충격파)
	//   → 3.36 화염구 발사(강한 흔들림) → 3.73 직전 패링 가드 올리기 → 3.91 화염구 퍼펙트 패링(히트스톱·짧은 슬로모션·금속 파열음·발치 먼지)
	//   → 4.78 강베기로 화염구를 쳐 내는 순간(2~3프레임 히트스톱·칼날 섬광 이펙트) → 5.08 되돌아간 화염구가 얼굴에서 터지는 순간(폭발은 투사체 도착 이펙트, 강한 흔들림)
	//   → 5.87 나이트가 파고드는 부스터 소리와 먼지 → 5.89 흑관이 앞발로 땅을 찍음 → 6.05 물어뜯으려는 으르렁거림
	//   → 6.30 부리가 칼날을 무는 순간(0.12초 멈춤·0.35배 0.26초 슬로·불꽃) → 6.31 턱이 맞물리는 소리 → 6.33 힘겨루기 음향
	//   → 6.55~7.70 이빨에 칼날이 갈리는 불꽃 일곱 번 → 7.02 목 안에서 불을 모으는 소리 → 7.45 무릎이 꿇리며 발밑에서 얕게 이는 먼지
	//   → 7.82 턱을 쳐올림(0.05초 멈춤) → 8.47 솟구쳐 일어섬(흔들림만. 먼지는 나이트와 칼을 가려 넣지 않는다)
	//   → 8.58 입안에서 머리를 꿰뚫는 순간(그로기 타격처럼 번개 큐·0.12초 멈춤 → 풀림 큐와 0.14배에서 1.2초 동안 점점 빨라지는 슬로, 흑백에서 색이 터짐)
	//   → 8.60·8.62 머리 위로 뚫고 나온 칼끝에서 튀는 비늘과 불꽃 → 9.22·9.58 갇힌 불이 머리 속에서 튀는 소리와 흔들림(이펙트는 칼과 나이트를 가려 넣지 않는다) → 9.86 칼이 뽑히는 소리와 비늘 조각
	//   → 10.69 뒤에서 흑관이 숨을 들이켜며 일어섬 → 11.06·11.20·11.31 머리 안에서 점점 커지는 작은 폭발
	//   → 11.42 머리 폭발(0.10초 멈춤 → 0.15배에서 1.1초 동안 점점 빨라지는 슬로, 색이 터짐) → 11.45 보라 불길이 한 겹 더 → 11.55 흩어지는 비늘
	//   → 12.44·12.50 몸통과 머리가 땅을 치는 먼지와 흔들림.
	// 화염구 구간(3.91·4.78·5.08)은 화면 섬광(FlashAlpha)을 쓰지 않는다. 어두운 동굴에서는 0.05만 줘도 화면 전체가 잠깐 회색으로 바래 보였다.
	HeukgwanExecution.Impacts = {
		MakeImpactEvent(0.41f, 0.10f, 0.30f, 0.30f, 1.20f, 0.f, 0.10f, 1.85f, 0.30f, false, true),
		MakeImpactEvent(1.42f, 0.16f, 0.15f, 0.55f, 1.80f, 0.f, 0.10f, 1.85f, 0.40f, false, true),
		MakeImpactEvent(2.03f, 0.f, 1.f, 0.f, 0.70f, 0.f, 0.14f, 1.00f, 0.50f, false, false),
		MakeImpactEvent(3.36f, 0.f, 1.f, 0.f, 1.00f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(3.73f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(3.91f, 0.12f, 0.40f, 0.22f, 1.20f, 0.f, 0.08f, 1.f, 0.50f, true, false),
		MakeImpactEvent(4.78f, 0.05f, 1.f, 0.f, 1.00f, 0.f, 0.08f, 1.f, 0.50f, true, false),
		MakeImpactEvent(5.08f, 0.10f, 0.50f, 0.25f, 1.60f, 0.f, 0.08f, 1.f, 1.f, false, false),
		MakeImpactEvent(5.87f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 0.25f, true, false),
		MakeImpactEvent(5.89f, 0.f, 1.f, 0.f, 1.00f, 0.f, 0.10f, 1.f, 1.20f, false, false),
		MakeImpactEvent(6.05f, 0.f, 1.f, 0.f, 0.20f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(6.30f, 0.12f, 0.35f, 0.26f, 1.20f, 0.f, 0.08f, 1.10f, 0.30f, false, true),
		MakeImpactEvent(6.31f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.10f, 1.f, false, true),
		MakeImpactEvent(6.33f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(6.55f, 0.f, 1.f, 0.f, 0.14f, 0.f, 0.10f, 0.80f, 1.f, false, true),
		MakeImpactEvent(6.74f, 0.f, 1.f, 0.f, 0.12f, 0.f, 0.10f, 0.65f, 1.f, false, true),
		MakeImpactEvent(6.96f, 0.f, 1.f, 0.f, 0.16f, 0.f, 0.10f, 0.85f, 1.f, false, true),
		MakeImpactEvent(7.18f, 0.f, 1.f, 0.f, 0.20f, 0.f, 0.10f, 0.75f, 1.f, false, true),
		MakeImpactEvent(7.38f, 0.f, 1.f, 0.f, 0.26f, 0.f, 0.10f, 0.95f, 1.f, false, true),
		MakeImpactEvent(7.56f, 0.f, 1.f, 0.f, 0.30f, 0.f, 0.10f, 0.85f, 1.f, false, true),
		MakeImpactEvent(7.70f, 0.f, 1.f, 0.f, 0.36f, 0.f, 0.10f, 1.00f, 1.f, false, true),
		MakeImpactEvent(7.02f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(7.45f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.f, 0.25f, true, false),
		MakeImpactEvent(7.82f, 0.05f, 1.f, 0.f, 0.95f, 0.f, 0.08f, 0.80f, 1.f, false, true),
		MakeImpactEvent(8.47f, 0.f, 1.f, 0.f, 0.45f, 0.f, 0.10f, 1.f, 1.f, true, false),
		MakeImpactEvent(8.58f, 0.12f, 0.14f, 1.20f, 1.30f, 0.f, 0.08f, 0.45f, 1.f, false, true),
		MakeImpactEvent(8.60f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 2.00f, 1.f, true, false),
		MakeImpactEvent(8.62f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 0.80f, 1.f, true, false),
		MakeImpactEvent(9.22f, 0.f, 1.f, 0.f, 0.18f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(9.58f, 0.f, 1.f, 0.f, 0.22f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(9.86f, 0.f, 1.f, 0.f, 0.55f, 0.f, 0.10f, 2.20f, 0.45f, true, false),
		MakeImpactEvent(10.69f, 0.f, 1.f, 0.f, 0.25f, 0.f, 0.10f, 1.f, 1.f, false, false),
		MakeImpactEvent(11.06f, 0.f, 1.f, 0.f, 0.25f, 0.f, 0.10f, 0.60f, 1.f, false, false),
		MakeImpactEvent(11.20f, 0.f, 1.f, 0.f, 0.35f, 0.f, 0.10f, 0.80f, 1.f, false, false),
		MakeImpactEvent(11.31f, 0.f, 1.f, 0.f, 0.50f, 0.f, 0.10f, 1.05f, 1.f, false, false),
		MakeImpactEvent(11.42f, 0.10f, 0.15f, 1.10f, 1.60f, 0.f, 0.08f, 1.50f, 1.f, false, false),
		MakeImpactEvent(11.45f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 1.10f, 1.f, false, false),
		MakeImpactEvent(11.55f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.10f, 7.00f, 1.f, false, false),
		MakeImpactEvent(12.44f, 0.f, 1.f, 0.f, 1.30f, 0.f, 0.10f, 1.f, 3.60f, false, false),
		MakeImpactEvent(12.50f, 0.f, 1.f, 0.f, 0.50f, 0.f, 0.10f, 1.f, 2.40f, false, false)
	};
	// 0~7 앞부분, 8 파고들기, 9 앞발, 10 으르렁, 11~13 물림, 14~20 갈리는 불꽃, 21 목 안의 불, 22 무릎, 23 쳐올리기, 24 솟구치기, 25~27 관통,
	// 28·29 갇힌 불, 30 뽑기, 31 숨 들이켜기, 32~34 작은 폭발, 35~37 머리 폭발, 38·39 무너짐.
	// 40·41은 처음 두 강베기의 멈춤이 풀리는 순간의 흔들림과 먼지(AddOpeningHeavyHits). 두 번째 타의 먼지는 다음 컷까지 남아 BP에서 비워 둔다.
	FOpeningHitTuning HeukgwanHits;
	HeukgwanHits.Shove = 0.6f;
	HeukgwanHits.Lift = 0.9f;
	HeukgwanHits.Dust = 1.1f;
	HeukgwanHits.Light = 1900.f;
	AddOpeningHeavyHits(HeukgwanExecution, HeukgwanHits);
	HeukgwanExecution.Impacts[9].EffectBossBone = TEXT("front_paw_L");
	for (const int32 Index : { 10, 21, 28, 29, 31 })
	{
		HeukgwanExecution.Impacts[Index].EffectBossBone = TEXT("mouth");
	}
	for (const int32 Index : { 26, 27, 30 })
	{
		HeukgwanExecution.Impacts[Index].bSpawnEffectAtBladeTip = true;
	}
	for (const int32 Index : { 32, 33, 34, 35, 36, 37, 39 })
	{
		HeukgwanExecution.Impacts[Index].EffectBossBone = TEXT("head");
	}
	HeukgwanExecution.Impacts[38].EffectBossBone = TEXT("chest");
	HeukgwanExecution.Impacts[25].ImpactCueTag = knightGameplayTags::GameplayCue_Hit_Groggy;
	HeukgwanExecution.Impacts[25].ReleaseCueTag = knightGameplayTags::GameplayCue_Hit_Groggy_Release;
	HeukgwanExecution.Impacts[25].bSlowMotionRamp = true;
	HeukgwanExecution.Impacts[25].ColorBurstSaturation = 1.35f;
	HeukgwanExecution.Impacts[25].ColorBurstContrast = 1.15f;
	HeukgwanExecution.Impacts[25].ColorBurstSeconds = 0.45f;
	HeukgwanExecution.Impacts[35].bSlowMotionRamp = true;
	HeukgwanExecution.Impacts[35].ColorBurstSaturation = 1.35f;
	HeukgwanExecution.Impacts[35].ColorBurstContrast = 1.15f;
	HeukgwanExecution.Impacts[35].ColorBurstSeconds = 0.60f;
	// 그로기식 연출(잔열·잔향 처형과 같은 방식): 턱을 쳐올리고 칼을 거두는 순간(8.09)부터 솟구쳐 일어서는 순간(8.46)까지 게임 속도를 0.32배로 늦추고
	//   흑백으로 가라앉히며 화면 가장자리 당김·먹먹한 배경 음악을 건다. 꿰뚫는 순간 다시 느려지며 색을 터뜨린다.
	HeukgwanExecution.ApproachSlowStartTime = 8.09f;
	HeukgwanExecution.ApproachSlowSpeed = 0.32f;
	HeukgwanExecution.ApproachSlowEnterSeconds = 0.15f;
	HeukgwanExecution.ApproachWhipTime = 8.46f;
	HeukgwanExecution.ApproachWhipSeconds = 0.05f;
	HeukgwanExecution.ApproachZoomDegrees = 0.f;
	HeukgwanExecution.ApproachZoomEnterSeconds = 1.f;
	HeukgwanExecution.ApproachZoomReturnSeconds = 0.18f;
	HeukgwanExecution.bApproachRadialPull = true;
	HeukgwanExecution.bApproachMuffleAudio = true;
	HeukgwanExecution.ApproachSaturation = 0.12f;
	HeukgwanExecution.ApproachContrast = 1.10f;
	HeukgwanExecution.ApproachVignetteIntensity = 0.45f;
	// 정적: 돌아서서 걸어 나가기 시작할 때(10.40)부터 머리가 터지는 순간(11.42)까지 흑백·먹먹한 소리로 숨을 죽였다가 한 번에 푼다.
	HeukgwanExecution.HushStartTime = 10.40f;
	HeukgwanExecution.HushEndTime = 11.42f;
	HeukgwanExecution.HushEnterSeconds = 0.30f;
	// 기 모으기: 이펙트와 소리는 BP_Knight에서 정한다(머리 위의 불을 빨아들이듯 칼날에 불이 감긴다).
	//   8.14 시작(칼을 돌려 세우며) → 8.28 풀차지 → 8.47 해방(솟구치기) → 9.86 칼을 뽑을 때까지 칼날이 불타며 부리 위로 나온 칼끝을 드러낸다.
	HeukgwanExecution.ChargeStartTime = 8.14f;
	HeukgwanExecution.ChargeFullTime = 8.28f;
	HeukgwanExecution.ChargeReleaseTime = 8.47f;
	HeukgwanExecution.ChargeEndTime = 9.86f;
	HeukgwanExecution.bChargeSwordEffectOnBlade = true;
	HeukgwanExecution.bChargeFullSwordEffectOnBlade = false;
	HeukgwanExecution.ChargeSwordLengthScale = 1.f;
	HeukgwanExecution.ChargeAuraScale = 1.6f;
	HeukgwanExecution.ChargeFullEffectScale = 0.35f;
	HeukgwanExecution.ChargeFullShake = 0.40f;
	HeukgwanExecution.ChargeLoopFadeSeconds = 0.15f;
	// 컷: 0.00 강베기 2타(Cut1) → 1.85 일어서며 고개를 치켜드는 흑관 로우앵글 와이드(Cut2) → 2.95 입에 불을 모아 화염구를 뿜는 흑관 로우앵글(Cut3)
	//   → 3.44 렌즈로 달려드는 화염구 클로즈업(Cut4) → 3.91 화염구를 받아 버티는 나이트 정면 근접(Cut5) → 4.55 화염구 튕겨내기(Cut6)
	//   → 4.95 얼굴 폭발·앞발로 내려찍기 로우앵글 와이드(Cut7) → 5.95 물어 오는 부리를 받아 내 버티는 등 뒤 사선(Cut8) → 6.92 입안에 불이 차오르는 힘겨루기 측면 근접(Cut9)
	//   → 7.74 턱 쳐올리기·무릎 꿇고 칼 세우기를 흑관 쪽 앞에서(Cut10) → 8.45 꿰뚫기 측면(Cut11) → 9.79 칼 뽑기·털기(Cut12)
	//   → 10.34 걸어 나오는 나이트와 뒤에서 일어서는 흑관·머리 폭발·무너짐 정면(Cut13).
	HeukgwanExecution.Cuts = {
		MakeCut(0.f, MakeDefaultShot(-42.f, 2.15f, -0.22f, -0.42f, 56.f, 0.25f, 0.22f, 0.3f, true, 0.50f, 0.05f)),
		MakeCut(1.85f, MakeDefaultShot(-10.f, 1.80f, -0.10f, -0.30f, 58.f, 0.25f, 0.f, 0.3f, true, 0.55f, 0.04f)),
		MakeCut(2.95f, MakeDefaultShot(-155.f, 1.80f, 0.f, -0.30f, 50.f, 0.20f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(3.44f, MakeDefaultShot(-25.f, 1.50f, 0.f, -0.30f, 68.f, 0.15f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(3.91f, MakeDefaultShot(-110.f, 1.50f, 0.f, -0.40f, 48.f, 0.20f, 0.f, 0.3f, true, 0.f, 0.08f)),
		MakeCut(4.55f, MakeDefaultShot(-88.f, 1.80f, 0.f, -0.35f, 56.f, 0.20f, 0.f, 0.3f, true, 0.30f, 0.f)),
		MakeCut(4.95f, MakeDefaultShot(-38.f, 2.30f, 0.05f, -0.35f, 62.f, 0.30f, 0.f, 0.3f, true, 0.35f, -0.04f)),
		MakeCut(5.95f, MakeDefaultShot(-28.f, 1.50f, 0.f, -0.30f, 68.f, 0.12f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(6.92f, MakeDefaultShot(-88.f, 1.40f, 0.f, -0.30f, 57.f, 0.15f, 0.f, 0.3f, true, 0.f, 0.12f)),
		MakeCut(7.74f, MakeDefaultShot(-104.f, 1.40f, 0.f, -0.30f, 66.f, 0.15f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(8.45f, MakeDefaultShot(-76.f, 1.60f, 0.f, -0.30f, 58.f, 0.12f, 0.f, 0.3f, true, 0.f, 0.08f)),
		MakeCut(9.79f, MakeDefaultShot(-46.f, 1.60f, 0.f, -0.30f, 58.f, 0.15f, 0.f, 0.3f, true, 0.f, 0.f)),
		MakeCut(10.34f, MakeDefaultShot(-20.f, 1.60f, 0.f, -0.30f, 70.f, 0.15f, 0.f, 0.4f, true, 0.f, 0.f))
	};
	// 보스 반응: 외갑 강베기에 움찔·신음(누운 자세에서 움찔 동작이 0.2를 넘으면 머리가 바닥 밑으로 파고들어, 약하게 주고 밀림으로 보인다), 5.08 얼굴에서 터진 화염구에 목·머리를 뒤·위로 젖히며 비명.
	//   물린 뒤로는 전용 몽타주가 움찔거림까지 담고 있어 움찔과 물리 꺾임을 더하지 않고(칼과 부리가 어긋나 보인다) 목소리만 낸다.
	HeukgwanExecution.BossPhysicsBone = TEXT("neck_02");
	HeukgwanExecution.BossReactions = {
		MakeBossReaction(0.41f, 0.10f, 0.65f),
		MakeBossReaction(1.42f, 0.13f, 0.65f),
		MakeBossReaction(5.08f, 0.40f, 0.60f, false, 500.f, 0.60f, 0.50f, 0.60f),
		MakeBossReaction(8.58f, 0.f, 0.30f),
		MakeBossReaction(11.42f, 0.f, 0.70f, true)
	};
	// 여운: 걸어 나오다 멈춰 서는 나이트의 앞쪽 사선에서, 뒤에 무너져 누운 흑관을 함께 담으며 크레인으로 올라간다(구도는 "Exec_Heukgwan_Finale").
	HeukgwanExecution.FinaleSeconds = 3.2f;
	HeukgwanExecution.FinaleShot = MakeDefaultShot(-30.f, 2.2f, 0.1f, 0.35f, 58.f, 0.5f, 0.f, 1.2f, true, 0.f, 0.04f);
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

	StopExecutionPresentation();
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
	StopBossGlows();
	TriggeredGlowFlags.Init(false, Profile.BossGlows.Num());
	StopBossShove();
	UpdateImpactFlashes(true);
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
	// 슬로·기 모으기는 같은 시각에 시작하는 스텝(당긴 자세를 늘리기 등)보다 먼저 건다.
	// 타격에 밀린 보스 메시는 잠깐 제자리로 돌려 두고 진행한 뒤 다시 민다. 이동·힘겨루기가 밀린 자세를 원래 자세로 기억하지 않게 한다.
	RemoveBossShove();
	UpdateExecutionPresentation(Elapsed);
	UpdateExecutionCharge(Elapsed);
	AdvanceExecutionMotion(Elapsed);
	AdvanceBossMotions(Elapsed);
	AdvanceBossMoves(Elapsed, DeltaTime);
	AdvanceStruggle(Elapsed);
	UpdateMontageHolds();
	AdvanceExecutionProjectiles(Elapsed);
	AdvanceBossGlows(Elapsed);
	AdvanceExecutionImpacts(Elapsed);
	AdvanceBossReactions(Elapsed);
	ApplyBossShove(Elapsed);
	UpdateImpactFlashes(false);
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
			// 나이트 쪽으로 밀고 나갈 때(음수)는 앞에서 밀려나는 나이트가 먼저 벽에 닿으므로, 나이트가 서 있는 만큼 더 앞까지 살핀다.
			const float KnightLead = SafeTargetBack < 0.f ? FVector::Dist2D(Player->GetActorLocation(), Monster->GetActorLocation()) : 0.f;
			const FVector StartProbe = BossStartLocation + FVector(0.f, 0.f, 300.f);
			const FVector EndProbe = StartProbe + BossBackDirection * (SafeTargetBack - KnightLead);
			FCollisionQueryParams WallParams(SCENE_QUERY_STAT(KnightExecutionBossMoveWall), false, Monster);
			WallParams.AddIgnoredActor(Player);
			FHitResult WallHit;
			if (World->SweepSingleByObjectType(WallHit, StartProbe, EndProbe, FQuat::Identity,
				FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(200.f), WallParams)
				&& !WallHit.bStartPenetrating)
			{
				const float Sign = SafeTargetBack >= 0.f ? 1.f : -1.f;
				SafeTargetBack = Sign * FMath::Max(0.f, WallHit.Distance - KnightLead - 240.f);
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

void UknightFinalUltimateExecutionComponent::AdvanceBossGlows(double Elapsed)
{
	if (SequenceMode != EknightUltimateInteraction::Execution || !ActiveExecutionProfile || ActiveExecutionProfile->BossGlows.IsEmpty())
	{
		return;
	}
	UWorld* const World = GetWorld();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const USkeletalMeshComponent* const BossMesh = Monster ? Monster->GetMesh() : nullptr;
	if (!World || !BossMesh)
	{
		return;
	}
	const TArray<FknightExecutionBossGlow>& Glows = ActiveExecutionProfile->BossGlows;
	if (TriggeredGlowFlags.Num() != Glows.Num())
	{
		TriggeredGlowFlags.Init(false, Glows.Num());
	}
	const auto ResolveLocation = [this, Monster, BossMesh](const FknightExecutionBossGlow& Glow)
	{
		const FVector Base = GetProjectileBossPoint(*Monster, Glow.BossSocket);
		return !Glow.BossSocket.IsNone() && BossMesh->DoesSocketExist(Glow.BossSocket)
			? Base + BossMesh->GetSocketRotation(Glow.BossSocket).RotateVector(Glow.Offset) : Base;
	};

	for (int32 Index = 0; Index < Glows.Num(); ++Index)
	{
		const FknightExecutionBossGlow& Glow = Glows[Index];
		if (TriggeredGlowFlags[Index] || Glow.StartTime > Elapsed + 0.001)
		{
			continue;
		}
		TriggeredGlowFlags[Index] = true;
		if (Glow.EndTime <= Glow.StartTime)
		{
			continue;
		}
		const FVector Location = ResolveLocation(Glow);
		FknightActiveExecutionGlow& Active = ActiveBossGlows.AddDefaulted_GetRef();
		Active.Index = Index;
		if (Glow.Effect)
		{
			// 풀을 쓰지 않는다: 끌 때 남은 불꽃이 마저 사라지고 스스로 없어진다.
			Active.Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Glow.Effect, Location, FRotator::ZeroRotator,
				FVector(Glow.EffectScaleStart), false, true, ENCPoolMethod::None);
		}
		if (Glow.LightIntensityStart > 0.f || Glow.LightIntensityEnd > 0.f)
		{
			// 그림자는 만들지 않는다(잠깐 켜는 연출 조명). 노출이 낮은 동굴에서 안개가 하얗게 뜨지 않게 볼류메트릭에도 섞지 않는다.
			UPointLightComponent* const Light = NewObject<UPointLightComponent>(Monster);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetIntensityUnits(ELightUnits::Lumens);
			Light->SetIntensity(Glow.LightIntensityStart);
			Light->SetLightColor(Glow.LightColor);
			Light->SetAttenuationRadius(Glow.LightRadius);
			Light->SetSourceRadius(20.f);
			Light->SetVolumetricScatteringIntensity(0.f);
			Light->SetCastShadows(false);
			Light->RegisterComponentWithWorld(World);
			Light->SetWorldLocation(Location);
			Active.Light = Light;
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss glow %d/%d on %s (%.2f~%.2fs, t=%.2fs)"),
			Index + 1, Glows.Num(), *Glow.BossSocket.ToString(), Glow.StartTime, Glow.EndTime, static_cast<float>(Elapsed));
	}

	for (int32 ActiveIndex = ActiveBossGlows.Num() - 1; ActiveIndex >= 0; --ActiveIndex)
	{
		FknightActiveExecutionGlow& Active = ActiveBossGlows[ActiveIndex];
		if (!Glows.IsValidIndex(Active.Index))
		{
			ActiveBossGlows.RemoveAt(ActiveIndex);
			continue;
		}
		const FknightExecutionBossGlow& Glow = Glows[Active.Index];
		const float Time = static_cast<float>(Elapsed);
		const float Alpha = FMath::Clamp((Time - Glow.StartTime) / (Glow.EndTime - Glow.StartTime), 0.f, 1.f);
		const float Fade = Time <= Glow.EndTime ? 1.f
			: (Glow.FadeOutSeconds > 0.f ? FMath::Clamp(1.f - (Time - Glow.EndTime) / Glow.FadeOutSeconds, 0.f, 1.f) : 0.f);
		const FVector Location = ResolveLocation(Glow);
		if (UNiagaraComponent* const FX = Active.Effect.Get())
		{
			FX->SetWorldLocation(Location);
			FX->SetWorldScale3D(FVector(FMath::Lerp(Glow.EffectScaleStart, Glow.EffectScaleEnd, Alpha)));
			if (!Active.bEffectStopped && Time >= Glow.EndTime)
			{
				Active.bEffectStopped = true;
				FX->SetAutoDestroy(true);
				FX->Deactivate();
			}
		}
		if (UPointLightComponent* const Light = Active.Light.Get())
		{
			const float Noise = 0.5f + 0.5f * FMath::PerlinNoise1D(Time * Glow.FlickerFrequency + Active.Index * 17.3f);
			Light->SetWorldLocation(Location);
			Light->SetIntensity(FMath::Lerp(Glow.LightIntensityStart, Glow.LightIntensityEnd, Alpha) * Fade * (1.f - Glow.FlickerAmount * Noise));
		}
		if (Time >= Glow.EndTime && Fade <= 0.f)
		{
			if (UPointLightComponent* const Light = Active.Light.Get())
			{
				Light->DestroyComponent();
			}
			ActiveBossGlows.RemoveAt(ActiveIndex);
		}
	}
}

void UknightFinalUltimateExecutionComponent::TriggerImpactWeight(int32 ImpactIndex, double Elapsed)
{
	const FknightExecutionImpactEvent& Event = ActiveExecutionProfile->Impacts[ImpactIndex];
	const APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (!Player || !Monster)
	{
		return;
	}
	const bool bShove = Event.BossShoveDistance > 0.f || !FMath::IsNearlyZero(Event.BossShoveLift) || !FMath::IsNearlyZero(Event.BossShoveTwist)
		|| Event.BossShakeDistance > 0.f;
	if (bShove)
	{
		StopBossShove();
		ShoveMesh = Monster->GetMesh();
		ShoveImpactIndex = ImpactIndex;
		ShoveStartElapsed = Elapsed;
		ShoveDirection = (Monster->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D();
		if (ShoveDirection.IsNearlyZero())
		{
			ShoveDirection = Player->GetActorForwardVector().GetSafeNormal2D();
		}
		// 몸 가운데에서 나이트 쪽으로 뻗은 부위(머리)가 위로 들리는 회전축.
		ShoveLiftAxis = FVector::CrossProduct(-ShoveDirection, FVector::UpVector).GetSafeNormal();
		bShoveActive = ShoveMesh.IsValid();
	}
	if (Event.CameraPunchDistance != 0.f || Event.CameraPunchFov != 0.f || Event.CameraPunchRoll != 0.f)
	{
		if (UknightFinalUltimateCameraComponent* const UltimateCamera = GetUltimateCamera())
		{
			UltimateCamera->PunchShot(Event.CameraPunchDistance, Event.CameraPunchFov, Event.CameraPunchRoll, Event.HitStop, Event.CameraPunchReturnSeconds);
		}
	}
	UWorld* const World = GetWorld();
	if (Event.FlashLightIntensity > 0.f && World)
	{
		// 맞은 자리에서 카메라 쪽으로 조금 띄워, 화면에 보이는 면이 밝아지게 한다. 그림자와 안개에는 섞지 않는다.
		FVector Location = GetPresentationFocus();
		const APlayerController* const PC = Cast<APlayerController>(Player->GetController());
		if (PC && PC->PlayerCameraManager)
		{
			constexpr float TowardCamera = 140.f;
			Location += (PC->PlayerCameraManager->GetCameraLocation() - Location).GetSafeNormal() * TowardCamera;
		}
		UPointLightComponent* const Light = NewObject<UPointLightComponent>(Monster);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Lumens);
		Light->SetIntensity(Event.FlashLightIntensity);
		Light->SetLightColor(Event.FlashLightColor);
		Light->SetAttenuationRadius(Event.FlashLightRadius);
		Light->SetSourceRadius(20.f);
		Light->SetVolumetricScatteringIntensity(0.f);
		Light->SetCastShadows(false);
		Light->RegisterComponentWithWorld(World);
		Light->SetWorldLocation(Location);
		FknightActiveExecutionFlash& Flash = ActiveImpactFlashes.AddDefaulted_GetRef();
		Flash.Light = Light;
		Flash.StartRealTime = FPlatformTime::Seconds();
		Flash.Intensity = Event.FlashLightIntensity;
		Flash.Seconds = FMath::Max(Event.FlashLightSeconds, 0.02f);
	}
}

void UknightFinalUltimateExecutionComponent::RemoveBossShove()
{
	if (!bShoveApplied)
	{
		return;
	}
	bShoveApplied = false;
	if (USkeletalMeshComponent* const Mesh = ShoveMesh.Get())
	{
		Mesh->SetRelativeLocationAndRotation(Mesh->GetRelativeLocation() - AppliedShoveOffset,
			AppliedShoveRotation.Inverse() * Mesh->GetRelativeRotation().Quaternion());
	}
	AppliedShoveOffset = FVector::ZeroVector;
	AppliedShoveRotation = FQuat::Identity;
}

void UknightFinalUltimateExecutionComponent::ApplyBossShove(double Elapsed)
{
	USkeletalMeshComponent* const Mesh = bShoveActive ? ShoveMesh.Get() : nullptr;
	const USceneComponent* const Parent = Mesh ? Mesh->GetAttachParent() : nullptr;
	if (!Parent || !ActiveExecutionProfile || !ActiveExecutionProfile->Impacts.IsValidIndex(ShoveImpactIndex))
	{
		bShoveActive = false;
		return;
	}
	const FknightExecutionImpactEvent& ShoveEvent = ActiveExecutionProfile->Impacts[ShoveImpactIndex];
	// 히트스톱이 풀린 뒤로 흐른 시간. 멈춘 동안은 음수다.
	const float Released = static_cast<float>(Elapsed - ShoveStartElapsed) - ShoveEvent.HitStop;
	const float PushSeconds = FMath::Max(ShoveEvent.BossShovePushSeconds, 0.01f);
	const float ReturnSeconds = FMath::Max(ShoveEvent.BossShoveReturnSeconds, 0.01f);
	if (Released >= PushSeconds + ReturnSeconds)
	{
		bShoveActive = false;
		return;
	}
	float Amount = ShoveEvent.BossShoveFreezeAmount;
	float ShakeAmount = 1.f;
	if (Released > 0.f)
	{
		Amount = Released < PushSeconds
			? FMath::Lerp(ShoveEvent.BossShoveFreezeAmount, 1.f, FMath::InterpEaseOut(0.f, 1.f, Released / PushSeconds, 2.5f))
			: 1.f - FMath::SmoothStep(0.f, 1.f, (Released - PushSeconds) / ReturnSeconds);
		ShakeAmount = FMath::Square(1.f - FMath::Clamp(Released / (PushSeconds + ReturnSeconds), 0.f, 1.f));
	}
	// 앞뒤와 좌우를 서로 다른 빠르기로 떨어, 한 방향으로 왕복하는 것처럼 보이지 않게 한다.
	const float ShakePhase = 2.f * UE_PI * ShoveEvent.BossShakeFrequency * static_cast<float>(Elapsed - ShoveStartElapsed);
	const float Shake = ShoveEvent.BossShakeDistance * ShakeAmount;
	const FVector Side = FVector::CrossProduct(FVector::UpVector, ShoveDirection);
	const FVector WorldOffset = ShoveDirection * (ShoveEvent.BossShoveDistance * Amount + 0.5f * Shake * FMath::Sin(ShakePhase * 1.31f))
		+ Side * (Shake * FMath::Cos(ShakePhase));
	const FQuat WorldTurn = FQuat(FVector::UpVector, FMath::DegreesToRadians(ShoveEvent.BossShoveTwist * Amount))
		* FQuat(ShoveLiftAxis, FMath::DegreesToRadians(ShoveEvent.BossShoveLift * Amount));
	const FTransform& ParentTransform = Parent->GetComponentTransform();
	const FQuat ParentRotation = ParentTransform.GetRotation();
	AppliedShoveOffset = ParentTransform.InverseTransformVector(WorldOffset);
	AppliedShoveRotation = ParentRotation.Inverse() * WorldTurn * ParentRotation;
	bShoveApplied = true;
	Mesh->SetRelativeLocationAndRotation(Mesh->GetRelativeLocation() + AppliedShoveOffset,
		AppliedShoveRotation * Mesh->GetRelativeRotation().Quaternion());
}

void UknightFinalUltimateExecutionComponent::StopBossShove()
{
	RemoveBossShove();
	bShoveActive = false;
	ShoveImpactIndex = INDEX_NONE;
	ShoveMesh.Reset();
}

void UknightFinalUltimateExecutionComponent::UpdateImpactFlashes(bool bStop)
{
	const double Now = FPlatformTime::Seconds();
	for (int32 Index = ActiveImpactFlashes.Num() - 1; Index >= 0; --Index)
	{
		const FknightActiveExecutionFlash& Flash = ActiveImpactFlashes[Index];
		UPointLightComponent* const Light = Flash.Light.Get();
		const float Fade = 1.f - static_cast<float>((Now - Flash.StartRealTime) / Flash.Seconds);
		if (bStop || !Light || Fade <= 0.f)
		{
			if (Light)
			{
				Light->DestroyComponent();
			}
			ActiveImpactFlashes.RemoveAt(Index);
			continue;
		}
		Light->SetIntensity(Flash.Intensity * FMath::Square(Fade));
	}
}

void UknightFinalUltimateExecutionComponent::StopBossGlows()
{
	for (const FknightActiveExecutionGlow& Active : ActiveBossGlows)
	{
		if (UNiagaraComponent* const FX = Active.Effect.Get())
		{
			FX->SetAutoDestroy(true);
			FX->Deactivate();
		}
		if (UPointLightComponent* const Light = Active.Light.Get())
		{
			Light->DestroyComponent();
		}
	}
	ActiveBossGlows.Reset();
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
	// bReturnToStrikeStand를 끈 스텝(밀쳐 낸 뒤·돌진해 지나간 뒤)은 지금 자리에서 그대로 이어 간다.
	if (bHasStrikeSurface && BestIndex > 0 && Step.bReturnToStrikeStand && (!bInOrAfterStruggle || !bAnchoredAtContact))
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
	if (Step.bWarpThroughBoss)
	{
		// 보스 몸 밑으로 통과하기: 지금 자리에서 통과 지점(보스 기준)을 지나는 곧은 길 끝을 워프 목표로 정하고 그 길을 보게 한다.
		const FVector PlayerLoc = Player->GetActorLocation();
		const FVector Through = Monster->GetActorLocation()
			+ Monster->GetActorForwardVector().GetSafeNormal2D() * Step.WarpThroughPoint.X
			+ Monster->GetActorRightVector().GetSafeNormal2D() * Step.WarpThroughPoint.Y;
		const FVector Dir = (Through - PlayerLoc).GetSafeNormal2D();
		if (!Dir.IsNearlyZero())
		{
			FVector Target = Through + Dir * Step.WarpThroughDistance;
			Target.Z = PlayerLoc.Z;
			const FRotator Facing(0.f, Dir.Rotation().Yaw, 0.f);
			Player->SetActorRotation(Facing);
			UpdateExecutionWarpTarget(*Player, Target, Facing);
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: motion %d warp through the boss (gap %.0fcm ahead, stops %.0fcm ahead, t=%.2fs)"),
				BestIndex + 1, FVector::Dist2D(PlayerLoc, Through), FVector::Dist2D(PlayerLoc, Target), static_cast<float>(Elapsed));
		}
	}
	if (Step.bIgnoreBossCollision)
	{
		SetIgnoreBossCollision(true);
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
		// 그로기식 슬로(bSlowMotionRamp)는 히트스톱이 풀린 뒤 따로 건다(TriggerGroggyStyleImpact).
		const bool bRamp = Event.bSlowMotionRamp && Event.SlowMotionSeconds > 0.f && Event.SlowMotionDilation < 0.99f;
		TriggerImpactFeedback(Event.HitStop, Event.SlowMotionDilation, bRamp ? 0.f : Event.SlowMotionSeconds, Event.ShakeIntensity,
			Event.FlashAlpha, Event.FlashDuration, Event.Effect, Event.EffectScale, Event.SecondaryEffect,
			Event.SecondaryEffectScale, Event.bSpawnEffectOnPlayer, Event.Sound, *Label, Event.bSpawnEffectAtBladeContact, Event.EffectBossBone,
			Event.SecondaryEffectHeight, Event.SecondaryEffectRotation, Event.bSpawnEffectAtBladeTip, Event.SoundVolume);
		TriggerGroggyStyleImpact(Event);
		TriggerImpactWeight(Index, Elapsed);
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
	if (ActiveCutIndex != INDEX_NONE)
	{
		// 하드컷 순간에 되돌려, 밀렸던 몸이 제자리로 오는 것이 보이지 않게 한다.
		StopBossShove();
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
	float SecondaryEffectScale, bool bOnPlayer, USoundBase* Sound, const TCHAR* Label, bool bAtBladeContact, FName BossBone,
	float SecondaryHeight, const FRotator& SecondaryRotation, bool bAtBladeTip, float SoundVolume)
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
		SpawnImpactFX(*Monster, *Player, Effect, EffectScale, SecondaryEffect, SecondaryEffectScale, bOnPlayer, Sound, bAtBladeContact, BossBone,
			SecondaryHeight, SecondaryRotation, bAtBladeTip, SoundVolume);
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
	StopExecutionPresentation();
	SetIgnoreBossCollision(false);
	// 보스 이동·힘겨루기가 저장한 메시 자세를 되돌리기 전에, 더해 둔 밀림부터 뺀다.
	StopBossShove();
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
	StopBossGlows();
	TriggeredGlowFlags.Reset();
	UpdateImpactFlashes(true);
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
	bool bAtBladeContact, FName BossBone, float SecondaryHeight, const FRotator& SecondaryRotation, bool bAtBladeTip,
	float SoundVolume) const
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
	// 보스 뼈를 정한 타격(나이트가 지나간 뒤 갈라진 몸이 터지는 폭발)은 칼·나이트와 상관없이 그 뼈 자리에서 띄운다.
	const bool bAtBossBone = !BossBone.IsNone() && BossMesh && BossMesh->DoesSocketExist(BossBone);
	// 칼을 내리꽂는 타격은 칼끝에서 띄운다. 칼끝이 바닥 밑으로 들어가 있으면 바닥(물이면 수면) 위로 올린다.
	FVector BladeStart = FVector::ZeroVector;
	FVector BladeTipLoc = FVector::ZeroVector;
	const bool bUseBladeTip = !bAtBossBone && bAtBladeTip && GetBladeSegment(BladeStart, BladeTipLoc);
	BladeTipLoc.Z = FMath::Max(BladeTipLoc.Z, PlayerFeetZ + 6.f + SecondaryHeight);
	const bool bKeepScale = bAtBossBone || bUseBladeTip;
	const FVector ImpactLoc = bAtBossBone ? BossMesh->GetSocketLocation(BossBone)
		: bUseBladeTip ? BladeTipLoc
		: (bOnPlayer ? PlayerChargeLoc : (bUseBladeContact ? BladeContactLoc : StrikeLoc));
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
		// 보스 뼈에서 터지는 폭발은 멀리서 보므로 정한 크기를 그대로 쓴다.
		const float EffectiveScale = bKeepScale ? Scale : (bOnPlayer ? FMath::Min(Scale * 0.34f, 0.34f) : FMath::Min(Scale * 0.62f, 1.15f));
		UNiagaraComponent* const Primary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, ImpactLoc, ImpactRot, FVector(EffectiveScale), true, true);
		ScheduleAutoDeactivate(Primary, bOnPlayer && !bUseBladeTip ? 0.55f : 2.5f);
	}
	if (SecondaryEffect)
	{
		const float EffectiveSecondaryScale = bKeepScale ? SecondaryScale : FMath::Min(SecondaryScale * 0.80f, 1.60f);
		const float GroundZ = bAtBossBone ? Monster.GetActorLocation().Z - Monster.GetSimpleCollisionHalfHeight() : PlayerFeetZ;
		const FVector GroundLoc = FVector(ImpactLoc.X, ImpactLoc.Y, GroundZ + 6.f + SecondaryHeight);
		// 세로로 서는 고리를 눕혀 수면의 파문으로 쓰는 경우처럼, 정한 만큼 이펙트 기준으로 돌려 놓는다.
		const FRotator SecondaryRot = SecondaryRotation.IsNearlyZero() ? ImpactRot : (ImpactRot.Quaternion() * SecondaryRotation.Quaternion()).Rotator();
		UNiagaraComponent* const Secondary = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SecondaryEffect, GroundLoc, SecondaryRot, FVector(EffectiveSecondaryScale), true, true);
		ScheduleAutoDeactivate(Secondary, 2.5f);
	}
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, ImpactLoc, SoundVolume);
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
		if (Character->PlayAnimMontage(Montage, FMath::Max(PlayRate, 0.05f)) > 0.f && StartPosition > 0.f)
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

void UknightFinalUltimateExecutionComponent::UpdateExecutionPresentation(double Elapsed)
{
	const FknightFinalExecutionProfile* const Profile = ActiveExecutionProfile;
	APawn* const Player = SequencePlayer.Get();
	AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	if (SequenceMode != EknightUltimateInteraction::Execution || !Profile || !Player || !Monster)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const APlayerController* const PC = Cast<APlayerController>(Player->GetController());
	AknightPlayerCameraManager* const CameraManager = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
	float Speed = 1.f;
	// 슬로의 흑백 정도(0~1). 속도와 같은 곡선으로 들어가고, 채찍처럼 풀릴 때 함께 돌아온다.
	float ApproachGrade = 0.f;

	// 다가가는 슬로: 그로기 예측 슬로처럼 느리게 다가가다 ApproachWhipTime(칼이 닿기 직전이나 튀어 나가는 순간)에 채찍처럼 정상 속도로 푼다.
	// 처형 시각(Elapsed)은 게임 시간이라 함께 느려지므로 몽타주·타격 시간표가 그대로 맞는다.
	if (Profile->ApproachSlowStartTime >= 0.f && !bApproachDone && Elapsed >= Profile->ApproachSlowStartTime)
	{
		const float SlowSpeed = FMath::Clamp(Profile->ApproachSlowSpeed, 0.05f, 1.f);
		if (!bApproachStarted)
		{
			bApproachStarted = true;
			ApproachStartRealTime = Now;
			if (CameraManager && Profile->ApproachZoomDegrees > 0.f)
			{
				CameraManager->StartKnockdownZoom(Player, Profile->ApproachZoomDegrees, Profile->ApproachZoomEnterSeconds, Now);
				bApproachZoomActive = true;
			}
			if (Profile->bApproachRadialPull)
			{
				if (UknightGroggyFeedbackComponent* const Groggy = Player->FindComponentByClass<UknightGroggyFeedbackComponent>())
				{
					Groggy->PlayRadialPull(Monster, bHasStrikeSurface ? StrikeSurfacePoint : GetPresentationFocus());
					bApproachRadialPullActive = true;
				}
			}
			if (Profile->bApproachMuffleAudio)
			{
				SetApproachAudio(true);
			}
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: approach slow %.2fx from t=%.2fs (zoom %.1fdeg), whip at t=%.2fs"),
				SlowSpeed, static_cast<float>(Elapsed), Profile->ApproachZoomDegrees, Profile->ApproachWhipTime);
		}
		if (Elapsed < Profile->ApproachWhipTime)
		{
			const float Enter = Profile->ApproachSlowEnterSeconds > 0.f
				? FMath::Clamp(static_cast<float>((Now - ApproachStartRealTime) / Profile->ApproachSlowEnterSeconds), 0.f, 1.f) : 1.f;
			// 처음 빠르게, 끝에 부드럽게 느려진다.
			ApproachGrade = 1.f - FMath::Square(1.f - Enter);
			Speed = FMath::Lerp(1.f, SlowSpeed, ApproachGrade);
		}
		else
		{
			if (!bApproachWhipStarted)
			{
				bApproachWhipStarted = true;
				ApproachWhipRealTime = Now;
				// 속도가 풀리는 순간 소리를 바로 되돌려 이어지는 돌진음·타격음이 크게 들리게 한다.
				SetApproachAudio(false);
			}
			const float Whip = Profile->ApproachWhipSeconds > 0.f
				? FMath::Clamp(static_cast<float>((Now - ApproachWhipRealTime) / Profile->ApproachWhipSeconds), 0.f, 1.f) : 1.f;
			Speed = FMath::Lerp(SlowSpeed, 1.f, FMath::SmoothStep(0.f, 1.f, Whip));
			ApproachGrade = 1.f - FMath::SmoothStep(0.f, 1.f, Whip);
			if (Whip >= 1.f)
			{
				bApproachDone = true;
			}
		}
	}

	// 정적: 게임 속도는 그대로 두고 슬로 때와 같은 색 빼기와 먹먹한 소리만 걸었다가, 폭발 순간 한 번에 푼다.
	if (Profile->HushStartTime >= 0.f && Profile->HushEndTime > Profile->HushStartTime && !bHushDone && Elapsed >= Profile->HushStartTime)
	{
		if (!bHushStarted)
		{
			bHushStarted = true;
			HushStartRealTime = Now;
			if (Profile->bApproachMuffleAudio)
			{
				SetApproachAudio(true);
			}
			UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: hush from t=%.2fs to t=%.2fs"), static_cast<float>(Elapsed), Profile->HushEndTime);
		}
		if (Elapsed < Profile->HushEndTime)
		{
			const float Enter = Profile->HushEnterSeconds > 0.f
				? FMath::Clamp(static_cast<float>((Now - HushStartRealTime) / Profile->HushEnterSeconds), 0.f, 1.f) : 1.f;
			ApproachGrade = FMath::Max(ApproachGrade, FMath::SmoothStep(0.f, 1.f, Enter));
		}
		else
		{
			bHushDone = true;
			SetApproachAudio(false);
		}
	}

	// 히트스톱이 풀리는 순간: 풀림 큐(충격파·불꽃·강한 흔들림)를 내고, 줌을 되돌리며, 점점 빨라지는 슬로를 시작한다.
	if (bGroggyReleasePending && Now >= GroggyReleaseRealTime)
	{
		bGroggyReleasePending = false;
		if (GroggyReleaseCue.IsValid())
		{
			ExecuteBossCue(GroggyReleaseCue, GroggyReleaseLocation);
		}
		if (bApproachZoomActive && CameraManager)
		{
			CameraManager->ReturnKnockdownZoom(Profile->ApproachZoomReturnSeconds);
			bApproachZoomActive = false;
		}
		if (GroggyReleaseRampSeconds > 0.f)
		{
			bGroggyRampActive = true;
			GroggyRampStartRealTime = Now;
			GroggyRampFrom = GroggyReleaseRampFrom;
			GroggyRampSeconds = GroggyReleaseRampSeconds;
		}
	}
	if (bGroggyRampActive)
	{
		const float Ramp = FMath::Clamp(static_cast<float>((Now - GroggyRampStartRealTime) / FMath::Max(GroggyRampSeconds, 0.01f)), 0.f, 1.f);
		// 그로기 풀기처럼 처음엔 천천히, 끝에 빨리 정상 속도로 돌아온다.
		Speed = FMath::Min(Speed, FMath::Lerp(GroggyRampFrom, 1.f, Ramp * Ramp));
		if (Ramp >= 1.f)
		{
			bGroggyRampActive = false;
		}
	}
	UpdateExecutionGrade(ApproachGrade, Now);
	if (Speed < 0.999f)
	{
		// 이번 프레임의 속도를 한 프레임 남짓만 요청한다. 겹친 요청 중 가장 느린 값이 적용되고, 요청이 끊기면 원래 속도로 돌아온다.
		UknightTimeDilationSubsystem::RequestSlowMotion(this, Speed, FMath::Max(static_cast<float>(FApp::GetDeltaTime()) * 1.5f, 0.02f));
	}
}

void UknightFinalUltimateExecutionComponent::TriggerGroggyStyleImpact(const FknightExecutionImpactEvent& Event)
{
	APawn* const Player = SequencePlayer.Get();
	if (!Player || !ActiveExecutionProfile)
	{
		return;
	}
	const bool bRamp = Event.bSlowMotionRamp && Event.SlowMotionSeconds > 0.f && Event.SlowMotionDilation < 0.99f;
	const bool bColorBurst = Event.ColorBurstSeconds > 0.f
		&& (!FMath::IsNearlyEqual(Event.ColorBurstSaturation, 1.f) || !FMath::IsNearlyEqual(Event.ColorBurstContrast, 1.f));
	if (!Event.ImpactCueTag.IsValid() && !Event.ReleaseCueTag.IsValid() && !bRamp && Event.ZoomPunchDegrees <= 0.f && !bColorBurst)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (bColorBurst)
	{
		// 흑백 슬로에서 정상 속도로 풀린 뒤 맞는 순간 색을 터뜨렸다가 되돌린다.
		bColorBurstActive = true;
		ColorBurstStartRealTime = Now;
		ColorBurstSaturation = Event.ColorBurstSaturation;
		ColorBurstContrast = Event.ColorBurstContrast;
		ColorBurstSeconds = Event.ColorBurstSeconds;
	}
	FVector Focus = GetPresentationFocus();
	if (!Event.EffectBossBone.IsNone())
	{
		const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
		const USkeletalMeshComponent* const BossMesh = Monster ? Monster->GetMesh() : nullptr;
		if (BossMesh && BossMesh->DoesSocketExist(Event.EffectBossBone))
		{
			Focus = BossMesh->GetSocketLocation(Event.EffectBossBone);
		}
	}
	// 그로기 타격처럼: 맞는 순간 번개 큐와 줌 당김 → 히트스톱 동안 멈춤 → 풀리는 순간 충격파 큐와 점점 빨라지는 슬로.
	if (Event.ImpactCueTag.IsValid())
	{
		ExecuteBossCue(Event.ImpactCueTag, Focus);
	}
	if (Event.ZoomPunchDegrees > 0.f)
	{
		const APlayerController* const PC = Cast<APlayerController>(Player->GetController());
		if (AknightPlayerCameraManager* const CameraManager = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
		{
			if (bApproachZoomActive)
			{
				CameraManager->PunchKnockdownZoom(Event.ZoomPunchDegrees, Event.ZoomPunchSeconds);
			}
			else
			{
				CameraManager->StartKnockdownZoom(Player, Event.ZoomPunchDegrees, Event.ZoomPunchSeconds, Now);
				bApproachZoomActive = true;
			}
		}
	}
	bGroggyReleasePending = true;
	GroggyReleaseRealTime = Now + FMath::Max(Event.HitStop, 0.f);
	GroggyReleaseCue = Event.ReleaseCueTag;
	GroggyReleaseLocation = Focus;
	GroggyReleaseRampFrom = Event.SlowMotionDilation;
	GroggyReleaseRampSeconds = bRamp ? Event.SlowMotionSeconds : 0.f;
}

void UknightFinalUltimateExecutionComponent::StopExecutionPresentation()
{
	SetApproachAudio(false);
	StopExecutionCharge();
	if (bApproachZoomActive)
	{
		const APawn* const Player = SequencePlayer.Get();
		const APlayerController* const PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (AknightPlayerCameraManager* const CameraManager = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
		{
			if (ActiveExecutionProfile)
			{
				CameraManager->ReturnKnockdownZoom(ActiveExecutionProfile->ApproachZoomReturnSeconds);
			}
			else
			{
				CameraManager->CancelKnockdownZoom();
			}
		}
	}
	bApproachZoomActive = false;
	bApproachRadialPullActive = false;
	bApproachStarted = false;
	bApproachWhipStarted = false;
	bApproachDone = false;
	bHushStarted = false;
	bHushDone = false;
	bGroggyReleasePending = false;
	bGroggyRampActive = false;
	GroggyReleaseCue = FGameplayTag();
	bColorBurstActive = false;
	if (ExecutionGradePP)
	{
		ExecutionGradePP->BlendWeight = 0.f;
	}
}

void UknightFinalUltimateExecutionComponent::UpdateExecutionGrade(float ApproachGrade, double Now)
{
	const FknightFinalExecutionProfile* const Profile = ActiveExecutionProfile;
	float Burst = 0.f;
	if (bColorBurstActive)
	{
		const float Alpha = FMath::Clamp(static_cast<float>((Now - ColorBurstStartRealTime) / FMath::Max(ColorBurstSeconds, 0.01f)), 0.f, 1.f);
		// 터진 색은 처음엔 빨리, 끝에 천천히 돌아온다.
		Burst = FMath::Pow(1.f - Alpha, 1.5f);
		if (Alpha >= 1.f)
		{
			bColorBurstActive = false;
		}
	}
	const bool bApproachGrade = Profile && (!FMath::IsNearlyEqual(Profile->ApproachSaturation, 1.f)
		|| !FMath::IsNearlyEqual(Profile->ApproachContrast, 1.f) || Profile->ApproachVignetteIntensity >= 0.f);
	const float ApproachWeight = bApproachGrade ? FMath::Clamp(ApproachGrade, 0.f, 1.f) : 0.f;
	if (ApproachWeight <= KINDA_SMALL_NUMBER && Burst <= KINDA_SMALL_NUMBER)
	{
		if (ExecutionGradePP)
		{
			ExecutionGradePP->BlendWeight = 0.f;
		}
		return;
	}
	if (!ExecutionGradePP)
	{
		// 컷 카메라로 시점이 넘어가도 화면 색이 바뀌도록 카메라가 아니라 월드 포스트 프로세스(경계 없음, 가장 높은 우선순위)로 건다.
		AActor* const Owner = GetOwner();
		if (!Owner)
		{
			return;
		}
		ExecutionGradePP = NewObject<UPostProcessComponent>(Owner, TEXT("ExecutionGradePP"));
		ExecutionGradePP->bUnbound = true;
		ExecutionGradePP->Priority = 10000.f;
		ExecutionGradePP->BlendWeight = 0.f;
		ExecutionGradePP->RegisterComponent();
	}
	FPostProcessSettings Settings;
	float Weight = 0.f;
	if (Burst > ApproachWeight)
	{
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(ColorBurstSaturation, ColorBurstSaturation, ColorBurstSaturation, 1.f);
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = FVector4(ColorBurstContrast, ColorBurstContrast, ColorBurstContrast, 1.f);
		Weight = Burst;
	}
	else
	{
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(Profile->ApproachSaturation, Profile->ApproachSaturation, Profile->ApproachSaturation, 1.f);
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = FVector4(Profile->ApproachContrast, Profile->ApproachContrast, Profile->ApproachContrast, 1.f);
		if (Profile->ApproachVignetteIntensity >= 0.f)
		{
			Settings.bOverride_VignetteIntensity = true;
			Settings.VignetteIntensity = Profile->ApproachVignetteIntensity;
		}
		Weight = ApproachWeight;
	}
	ExecutionGradePP->Settings = Settings;
	ExecutionGradePP->BlendWeight = Weight;
}

void UknightFinalUltimateExecutionComponent::SetApproachAudio(bool bMuffled)
{
	if (bMuffled == bApproachAudioPushed || (bMuffled && ApproachMuffledClasses.IsEmpty()))
	{
		return;
	}
	if (bMuffled && !ApproachSoundMix)
	{
		// 튜닝값(클래스·주파수·볼륨)만 컴포넌트에 두고, 믹스는 처음 쓸 때 런타임에 만든다(그로기 피드백과 같은 방식).
		ApproachSoundMix = NewObject<USoundMix>(this, TEXT("ExecutionApproachMix"));
		ApproachSoundMix->FadeInTime = ActiveExecutionProfile ? FMath::Max(ActiveExecutionProfile->ApproachSlowEnterSeconds, 0.02f) : 0.02f;
		ApproachSoundMix->FadeOutTime = 0.03f;
		for (USoundClass* const SoundClass : ApproachMuffledClasses)
		{
			if (!SoundClass)
			{
				continue;
			}
			FSoundClassAdjuster Adjuster;
			Adjuster.SoundClassObject = SoundClass;
			Adjuster.VolumeAdjuster = ApproachVolumeScale;
			Adjuster.LowPassFilterFrequency = ApproachLowPassFrequency;
			Adjuster.bApplyToChildren = true;
			ApproachSoundMix->SoundClassEffects.Add(Adjuster);
		}
	}
	if (!ApproachSoundMix)
	{
		return;
	}
	if (bMuffled)
	{
		UGameplayStatics::PushSoundMixModifier(this, ApproachSoundMix);
	}
	else
	{
		UGameplayStatics::PopSoundMixModifier(this, ApproachSoundMix);
	}
	bApproachAudioPushed = bMuffled;
}

void UknightFinalUltimateExecutionComponent::UpdateExecutionCharge(double Elapsed)
{
	const FknightFinalExecutionProfile* const Profile = ActiveExecutionProfile;
	ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	if (SequenceMode != EknightUltimateInteraction::Execution || !Profile || !CharacterMesh || Profile->ChargeStartTime < 0.f || bChargeEnded)
	{
		return;
	}
	// 단계 시각이 앞 단계보다 이르면 앞 단계와 같은 시각에 일어난다.
	const float StartTime = Profile->ChargeStartTime;
	const float FullTime = FMath::Max(Profile->ChargeFullTime, StartTime);
	const float ReleaseTime = FMath::Max(Profile->ChargeReleaseTime, FullTime);
	const float EndTime = FMath::Max(Profile->ChargeEndTime, ReleaseTime);

	// 기 모으기 시작: 칼날에 이펙트를 감고 발밑 오라를 띄우며 차지 시작·반복 소리를 낸다.
	if (!bChargeStarted && Elapsed >= StartTime)
	{
		bChargeStarted = true;
		ChargeSwordFX = SpawnBladeEffect(Profile->ChargeSwordEffect, Profile->bChargeSwordEffectOnBlade, Profile->ChargeSwordLengthScale);
		if (Profile->ChargeAuraEffect)
		{
			ChargeAuraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(Profile->ChargeAuraEffect, CharacterMesh, NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, FVector(Profile->ChargeAuraScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, true);
		}
		if (Profile->ChargeStartSound)
		{
			UGameplayStatics::SpawnSoundAttached(Profile->ChargeStartSound, CharacterMesh);
		}
		if (Profile->ChargeLoopSound)
		{
			ChargeLoopAudio = UGameplayStatics::SpawnSoundAttached(Profile->ChargeLoopSound, CharacterMesh, NAME_None, FVector::ZeroVector,
				EAttachLocation::KeepRelativeOffset, true);
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: charge start (sword %s, aura %s, t=%.2fs)"),
			*GetNameSafe(ChargeSwordFX ? Profile->ChargeSwordEffect.Get() : nullptr),
			*GetNameSafe(ChargeAuraFX ? Profile->ChargeAuraEffect.Get() : nullptr), static_cast<float>(Elapsed));
	}
	// 풀차지: 칼날 가운데서 섬광을 한 번 터뜨리고 소리·흔들림을 내며, 칼에 이펙트를 하나 더 감는다.
	if (bChargeStarted && !bChargeFullDone && Elapsed >= FullTime)
	{
		bChargeFullDone = true;
		ChargeFullSwordFX = SpawnBladeEffect(Profile->ChargeFullSwordEffect, Profile->bChargeFullSwordEffectOnBlade, Profile->ChargeSwordLengthScale);
		UMeshComponent* Weapon = nullptr;
		FVector BladeCenter = FVector::ZeroVector;
		FRotator BladeRotation = FRotator::ZeroRotator;
		float BladeLength = 0.f;
		const bool bBlade = GetBladeAttach(Weapon, BladeCenter, BladeRotation, BladeLength);
		USceneComponent* const BurstParent = Weapon ? static_cast<USceneComponent*>(Weapon) : static_cast<USceneComponent*>(CharacterMesh);
		int32 Bursts = 0;
		for (UNiagaraSystem* const Effect : Profile->ChargeFullEffects)
		{
			if (Effect && UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, BurstParent, NAME_None, bBlade ? BladeCenter : FVector::ZeroVector,
				bBlade ? BladeRotation : FRotator::ZeroRotator, FVector(Profile->ChargeFullEffectScale), EAttachLocation::KeepRelativeOffset, true,
				ENCPoolMethod::None, true))
			{
				++Bursts;
			}
		}
		if (Profile->ChargeFullSound)
		{
			UGameplayStatics::SpawnSoundAttached(Profile->ChargeFullSound, CharacterMesh);
		}
		if (Profile->ChargeFullShake > 0.f)
		{
			const APlayerController* const PC = Cast<APlayerController>(Character->GetController());
			if (AknightPlayerCameraManager* const CameraManager = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
			{
				CameraManager->PlayHeavyImpactShake(Profile->ChargeFullShake);
			}
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: charge full (%d bursts %s, extra sword %s, shake %.2f, t=%.2fs)"),
			Bursts, bBlade ? TEXT("on the blade") : TEXT("on the weapon origin"),
			*GetNameSafe(ChargeFullSwordFX ? Profile->ChargeFullSwordEffect.Get() : nullptr), Profile->ChargeFullShake, static_cast<float>(Elapsed));
	}
	// 해방: 발밑 오라와 반복 소리를 끄고 해방 소리를 낸다(돌진 시작).
	if (bChargeFullDone && !bChargeReleased && Elapsed >= ReleaseTime)
	{
		bChargeReleased = true;
		if (IsValid(ChargeAuraFX))
		{
			ChargeAuraFX->Deactivate();
		}
		ChargeAuraFX = nullptr;
		if (IsValid(ChargeLoopAudio))
		{
			ChargeLoopAudio->FadeOut(Profile->ChargeLoopFadeSeconds, 0.f);
		}
		ChargeLoopAudio = nullptr;
		if (Profile->ChargeReleaseSound)
		{
			UGameplayStatics::SpawnSoundAttached(Profile->ChargeReleaseSound, CharacterMesh);
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: charge release (t=%.2fs)"), static_cast<float>(Elapsed));
	}
	// 끝: 칼날 기운을 끈다.
	if (bChargeReleased && !bChargeEnded && Elapsed >= EndTime)
	{
		bChargeEnded = true;
		for (TObjectPtr<UNiagaraComponent>* const Fx : { &ChargeSwordFX, &ChargeFullSwordFX })
		{
			if (IsValid(*Fx))
			{
				(*Fx)->Deactivate();
			}
			*Fx = nullptr;
		}
		UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: charge end (t=%.2fs)"), static_cast<float>(Elapsed));
	}
}

void UknightFinalUltimateExecutionComponent::StopExecutionCharge()
{
	for (TObjectPtr<UNiagaraComponent>* const Fx : { &ChargeSwordFX, &ChargeFullSwordFX, &ChargeAuraFX })
	{
		if (IsValid(*Fx))
		{
			(*Fx)->Deactivate();
		}
		*Fx = nullptr;
	}
	if (IsValid(ChargeLoopAudio))
	{
		ChargeLoopAudio->Stop();
	}
	ChargeLoopAudio = nullptr;
	bChargeStarted = false;
	bChargeFullDone = false;
	bChargeReleased = false;
	bChargeEnded = false;
}

bool UknightFinalUltimateExecutionComponent::GetBladeAttach(UMeshComponent*& OutWeapon, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const
{
	OutWeapon = nullptr;
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	if (!Character)
	{
		return false;
	}
	// 칼 메시(태그 Weapon)의 날 양 끝 소켓(GetBladeSegment와 같은 기준). 칼날 가운데에 칼날 방향(+Z)으로 붙인다(강공격 차지 검신과 같은 방식).
	static const FName WeaponComponentTag(TEXT("Weapon"));
	static const FName BladeStartSocket(TEXT("weapon_start"));
	static const FName BladeEndSocket(TEXT("weapon_end"));
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh != Character->GetMesh() && Mesh->ComponentHasTag(WeaponComponentTag))
		{
			OutWeapon = Mesh;
			break;
		}
	}
	if (!OutWeapon || !OutWeapon->DoesSocketExist(BladeStartSocket) || !OutWeapon->DoesSocketExist(BladeEndSocket))
	{
		return false;
	}
	const FTransform WeaponTransform = OutWeapon->GetComponentTransform();
	const FVector BladeStart = WeaponTransform.InverseTransformPosition(OutWeapon->GetSocketLocation(BladeStartSocket));
	const FVector BladeEnd = WeaponTransform.InverseTransformPosition(OutWeapon->GetSocketLocation(BladeEndSocket));
	OutCenter = (BladeStart + BladeEnd) * 0.5f;
	OutLength = FVector::Distance(BladeStart, BladeEnd);
	OutRotation = FRotationMatrix::MakeFromZ((BladeEnd - BladeStart).GetSafeNormal()).Rotator();
	return OutLength > KINDA_SMALL_NUMBER;
}

UNiagaraComponent* UknightFinalUltimateExecutionComponent::SpawnBladeEffect(UNiagaraSystem* System, bool bOnBlade, float LengthScale) const
{
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	USkeletalMeshComponent* const CharacterMesh = Character ? Character->GetMesh() : nullptr;
	if (!System || !CharacterMesh)
	{
		return nullptr;
	}
	UMeshComponent* Weapon = nullptr;
	FVector BladeCenter = FVector::ZeroVector;
	FRotator BladeRotation = FRotator::ZeroRotator;
	float BladeLength = 0.f;
	const bool bBlade = GetBladeAttach(Weapon, BladeCenter, BladeRotation, BladeLength) && bOnBlade;
	// 칼 메시가 없으면 손 소켓(weapon_r)에, 칼날 가운데에 붙이지 않으면 칼 메시 원점(손잡이)에 붙인다.
	USceneComponent* const Parent = Weapon ? static_cast<USceneComponent*>(Weapon) : static_cast<USceneComponent*>(CharacterMesh);
	const FName Socket = Weapon ? NAME_None : FName(TEXT("weapon_r"));
	UNiagaraComponent* const Fx = UNiagaraFunctionLibrary::SpawnSystemAttached(System, Parent, Socket,
		bBlade ? BladeCenter : FVector::ZeroVector, bBlade ? BladeRotation : FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true, false);
	if (Fx)
	{
		// 첫 프레임부터 칼날 길이로 나오게 길이를 넣은 뒤 켠다.
		if (bBlade && BladeLength > KINDA_SMALL_NUMBER)
		{
			Fx->SetVariableFloat(TEXT("User.SwordLength"), BladeLength * LengthScale);
		}
		Fx->Activate(true);
	}
	return Fx;
}

void UknightFinalUltimateExecutionComponent::ExecuteBossCue(const FGameplayTag& CueTag, const FVector& Location) const
{
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	const APawn* const Player = SequencePlayer.Get();
	UAbilitySystemComponent* const ASC = Monster ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Monster) : nullptr;
	if (!ASC || !CueTag.IsValid())
	{
		return;
	}
	FGameplayCueParameters Params;
	Params.Instigator = const_cast<APawn*>(Player);
	Params.EffectCauser = const_cast<APawn*>(Player);
	Params.Location = Location;
	Params.Normal = Player ? (Player->GetActorLocation() - Location).GetSafeNormal() : FVector::UpVector;
	ASC->ExecuteGameplayCue(CueTag, Params);
}

FVector UknightFinalUltimateExecutionComponent::GetPresentationFocus() const
{
	FVector Focus = FVector::ZeroVector;
	if (GetBladeContactPoint(Focus))
	{
		return Focus;
	}
	if (bHasStrikeSurface)
	{
		return StrikeSurfacePoint;
	}
	const AknightMonsterCharacterBase* const Monster = SequenceBoss.Get();
	return Monster ? Monster->GetActorLocation() : FVector::ZeroVector;
}

void UknightFinalUltimateExecutionComponent::SetBossPushOutSuspended(bool bSuspend)
{
	if (bSuspend)
	{
		const AActor* const Boss = SequenceBoss.Get();
		UknightMonsterPushOutComponent* const PushOut = Boss ? Boss->FindComponentByClass<UknightMonsterPushOutComponent>() : nullptr;
		if (PushOut && PushOut->IsComponentTickEnabled())
		{
			PushOut->SetComponentTickEnabled(false);
			SuspendedPushOut = PushOut;
		}
		return;
	}
	if (UknightMonsterPushOutComponent* const PushOut = SuspendedPushOut.Get())
	{
		PushOut->SetComponentTickEnabled(true);
	}
	SuspendedPushOut.Reset();
}

void UknightFinalUltimateExecutionComponent::SetIgnoreBossCollision(bool bIgnore)
{
	if (bIgnore == bIgnoringBossCollision)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(SequencePlayer.Get());
	UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	if (bIgnore)
	{
		AActor* const Boss = SequenceBoss.Get();
		if (!Capsule || !Boss)
		{
			return;
		}
		Capsule->IgnoreActorWhenMoving(Boss, true);
		// 보스 쪽도 나이트를 무시해야 한다. 그러지 않으면 배 밑으로 들어온 나이트를 보스 이동 처리가 발판으로 보고 보스를 위로 튕겨 올려 밀어낸다.
		if (UPrimitiveComponent* const BossRoot = Cast<UPrimitiveComponent>(Boss->GetRootComponent()))
		{
			BossRoot->IgnoreActorWhenMoving(SequencePlayer.Get(), true);
		}
		IgnoredCollisionBoss = Boss;
	}
	else
	{
		if (Capsule && IgnoredCollisionBoss.IsValid())
		{
			Capsule->IgnoreActorWhenMoving(IgnoredCollisionBoss.Get(), false);
			if (UPrimitiveComponent* const BossRoot = Cast<UPrimitiveComponent>(IgnoredCollisionBoss->GetRootComponent()))
			{
				BossRoot->IgnoreActorWhenMoving(SequencePlayer.Get(), false);
			}
		}
		IgnoredCollisionBoss.Reset();
	}
	SetBossPushOutSuspended(bIgnore);
	bIgnoringBossCollision = bIgnore;
	UE_LOG(LogknightCombat, Log, TEXT("final ultimate execution: boss collision %s"), bIgnore ? TEXT("ignored") : TEXT("restored"));
}
