#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Raid/knightRaidGameMode.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightGhostTrailActor.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Components/AudioComponent.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Camera/CameraShakeBase.h"
#include "Components/DecalComponent.h"
#include "Components/PostProcessComponent.h"
#include "ProceduralMeshComponent.h"
#include "Environment/KnightSandstorm.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/AssetManager.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightCollapseAfterglowComponent.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDebug.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include "knight.h"

namespace
{
constexpr int32 PillarCount = 5;
// Act 1: absorb, then land the cover pillars and start the first sweep.
constexpr float AbsorbSeconds = 2.f;
constexpr float GatherSeconds = 1.6f;
constexpr float LaunchAt = .35f;
constexpr float ImpactAt = 1.f;
constexpr float AfterImpactSeconds = .3f;
// L_Raid03: the first flight montage reaches 1,890 cm from the capsule axis with its wings open.
constexpr float FirstBreathWingClearance = 2200.f;
// When no clear ground is near the player, a closer landing may brush a pillar with a wingtip instead of breathing from across the arena.
constexpr float FirstBreathNearClearance = 1200.f;
constexpr float OpeningHalfSweep = 100.f;
constexpr float FollowHalfSweep = 45.f;
constexpr float FirstSweepSeconds = 2.2f;
constexpr float CycleSweepSeconds = 3.1f;
// The last pressure cycle sweeps there and back; each pass is this long before the cycle speed-up.
constexpr float ReturnSweepPassSeconds = 2.2f;
constexpr float SweepHoldSeconds = .32f;
constexpr float AirFlameTravel = .10f;
constexpr float GroundRushStart = AirFlameTravel + .05f;
// Act 2: three pressure cycles (blink, inhale with two spears, sweep, three rapid spears), each 10% faster.
constexpr int32 FirstCycleSweep = 2;
constexpr int32 LastCycleSweep = 4;
constexpr float CycleSpeedUp = .1f;

float CycleSpeed(int32 SweepNumber)
{
	return 1.f + CycleSpeedUp * FMath::Max(SweepNumber - FirstCycleSweep, 0);
}

float SweepDuration(int32 SweepNumber)
{
	if (SweepNumber < FirstCycleSweep) return FirstSweepSeconds;
	const float Base = SweepNumber == LastCycleSweep ? 2.f * ReturnSweepPassSeconds : CycleSweepSeconds;
	return Base / CycleSpeed(SweepNumber);
}

float SweepAngle(float Time, float Duration, bool bReturn, float HalfSweep)
{
	// Hold the first lane until the flame has reached the outer arena.
	const float Alpha = FMath::Clamp((Time - SweepHoldSeconds) / (Duration - SweepHoldSeconds), 0.f, 1.f);
	const float Pass = bReturn ? 1.f - FMath::Abs(2.f * Alpha - 1.f) : Alpha;
	return FMath::Lerp(-HalfSweep, HalfSweep, FMath::SmoothStep(0.f, 1.f, Pass));
}

float GroundRushDistance(float Time)
{
	return 500000.f * FMath::Square(FMath::Max(Time - GroundRushStart, 0.f));
}

/**
 * 화염방사 이펙트(NS_Heukgwan_BreathSprayer_Rage, 메시 스케일 12)를 켠 뒤 Time초에 불 끝이 입에서 나간 거리(cm).
 * 실측 곡선이다: 0.5초 35 m, 1초 62 m, 2초 96 m, 3초 116 m. 피해 앞부분이 이 불 끝을 따라간다.
 */
float FlameTipDistance(float Time)
{
	return 14060.f * (1.f - FMath::Exp(-FMath::Max(Time, 0.f) / 1.73f));
}
constexpr float BlinkWarningSeconds = 1.25f; // Same path at 80% of the original speed.
constexpr float BlinkArrivalSeconds = .2f;
// The body opens inside the arrival veil while the smoke is still near opaque.
constexpr float BlinkBodyReformSeconds = .5f;
// Departure burns the body away from the wing tips and tail toward the chest over this part of the warning.
constexpr float BlinkBurnStart = .02f;
constexpr float BlinkBurnEnd = .36f;
// Matches BlinkDissolveNoise in M_Heukgwan_EnrageBlend_PartBreak: the ragged edge reaches this far past the radius.
constexpr float BlinkDissolveNoise = 260.f;
// M_Heukgwan_BlinkSoul uses primitive data 0 for opacity, 1 for the unclamped flight clock,
// and 4..7 for the world-space path displacement and arc height.
constexpr int32 BlinkFlightClockSlot = 1;
constexpr int32 BlinkPathSlot = 4;

float BlinkFlightClock(float SecondsSinceWarning)
{
	constexpr float LiftOff = .12f * BlinkWarningSeconds;
	return (SecondsSinceWarning - LiftOff) / (BlinkWarningSeconds - LiftOff);
}

// The central slam sends one shock front across the arena before the cover phase begins.
constexpr float BlastChargeSeconds = 4.f;
constexpr float OverloadSlamAt = 3.f;
constexpr float SlamTrackStart = .7f;
// Measured: the forefeet are highest at track 2.9 and touch the ground at 3.72.
constexpr float SlamTrackImpact = 3.72f;
constexpr float SlamRate = 1.2f;
constexpr float SlamPlayAt = OverloadSlamAt - (SlamTrackImpact - SlamTrackStart) / SlamRate;
// Slow enough to watch the crest roll in and time the roll over it.
constexpr float RingSpeed = 1800.f;
constexpr float RingWidth = 180.f;
constexpr float RingMaxRadius = 6500.f;
constexpr float OverloadSeconds = OverloadSlamAt + (RingMaxRadius + RingWidth) / RingSpeed + .35f;
constexpr float RingDamage = 16.f;
constexpr float CoverDebrisSeconds = .6f;
// Authored shader time: the front travels for .72 s and the last dust fades over .52 s.
constexpr float DebrisFlight = .72f;
constexpr float DebrisFade = .52f;
constexpr float SpikeStep = 400.f;
constexpr float RockSpacing = 300.f;
constexpr int32 RockMaxPerStep = 24;
constexpr float BlastTrackStart = 8.4f;
constexpr float BlastRate = 1.2f;
constexpr float FirstSweepInhaleSeconds = 1.8f;
constexpr float CycleInhaleSeconds = 1.8f;
// Arrival to flame: long enough to find the boss, read the path on the ground and reach cover. Pressure cycles
// speed up but never below MinBreathWindupSeconds.
constexpr float MinBreathWindupSeconds = 1.8f;
// The boss glares at the player through the inhale and turns to the first lane only at its end.
constexpr float BreathTurnSeconds = .45f;
constexpr float BreathTurnLead = .55f;

float SweepWindupSeconds(int32 SweepNumber)
{
	if (SweepNumber < FirstCycleSweep) return BlinkArrivalSeconds + FirstSweepInhaleSeconds;
	return FMath::Max((BlinkArrivalSeconds + CycleInhaleSeconds) / CycleSpeed(SweepNumber), MinBreathWindupSeconds);
}

// Flight clips cut from the BlinkBack montage track (its authored rate is 1.25): crouch and take off, hover,
// inhale, then breathe downward from 3.0. Clips play at or near authored speed instead of being stretched.
constexpr float TakeoffTrackEnd = 1.4f;
// Track = Skill11_Fly time - 4. Measured jaw: open 6.6-7.8, shut 8.1-8.7, held open 8.9-11.7 (anim time).
// The flame rides the held-open window; the inhale starts high in the hover and sinks into it.
constexpr float InhaleTrackStart = 2.4f;
constexpr float BreathTrackStart = 4.9f;
constexpr float BreathTrackLength = 2.6f;
// Spear spit: the head dips lowest at anim 7.5 with the jaw open; the spear leaves on that dip.
constexpr float SpearSpitTrack = 3.5f;
constexpr float SpearSpitRate = 1.25f;
constexpr float MinSweepFlightRate = .8f;
// Roar keeps only the rise and the wing-spread call; absorb reaches its wing burst as the gathering ends.
constexpr float RoarStartAt = 1.4f;
constexpr float RoarRate = 1.2f;
constexpr float AbsorbRate = 1.25f;
constexpr float StaggerRate = 1.5f;
constexpr float TurnSpeed = 270.f;
constexpr float SweepRecoverySeconds = .4f;
constexpr float SpearRadius = 14.f;
constexpr float SpearLength = 400.f;
// A volley's first spear (and every spear of a chained volley) grows longer so the player can read it.
constexpr float SpearFormationSeconds = .6f;
constexpr float FollowupSpearFormation = .3f;
constexpr float SpearRecoverySeconds = .18f;
// Launch vertically and bend towards the player before committing to the marked line.
constexpr float SpearApproachSeconds = .84f;
constexpr float SpearAimSeconds = .24f;
constexpr float SpearCommitDistance = 1550.f;
constexpr float SpearRushSeconds = .5f;
// Volleys never land two spears closer than this, so each parry has its own beat.
// Long enough to recover from a hit or a roll and still choose parry or roll for the next spear.
constexpr float SpearMinImpactGap = 1.4f;
// A rolled spear keeps flying until it lodges in the ground or a wall, then shatters (presentation only).
constexpr float SpearPassSpeed = 6000.f;
constexpr float SpearPassSeconds = 1.5f;
constexpr float SpearEmbedSeconds = .3f;
constexpr float SpearDamage = 14.f;
constexpr float ReturnSeconds = .4f;
constexpr float StaggerSeconds = 1.2f;
// Two opening spears leave time for the longer pressure sweeps.
constexpr int32 SingleSpears = 2;
constexpr float SingleSpearGap = .3f;
constexpr int32 RapidSpears = 2;
constexpr float RapidSpearSpacing = 1.4f;

const TCHAR* const HeukgwanFX = TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Systems/");
const TCHAR* const HeukgwanSound = TEXT("/Game/Knight/Creatures/Heukgwan/Sounds/");

FSoftObjectPath AssetIn(const TCHAR* Folder, const TCHAR* Name)
{
	return FSoftObjectPath(FString::Printf(TEXT("%s%s.%s"), Folder, Name, Name));
}

FknightCollapseEffect MakeEffect(const FSoftObjectPath& Path, float Scale = 1.f, TArray<FName> Emitters = {}, TMap<FName, float> Floats = {},
    float Height = 0.f)
{
	FknightCollapseEffect Effect;
	Effect.System = Path;
	Effect.Scale = Scale;
	Effect.Height = Height;
	Effect.OnlyEmitters = MoveTemp(Emitters);
	Effect.FloatParameters = MoveTemp(Floats);
	return Effect;
}

// Spawned inactive so the chosen emitters and inputs are set before the first frame.
UNiagaraComponent* StartEffect(UNiagaraComponent* Component, const FknightCollapseEffect& Effect)
{
	if (!Component)
	{
		return nullptr;
	}
	if (!Effect.OnlyEmitters.IsEmpty())
	{
		for (const FNiagaraEmitterHandle& Handle : Effect.System->GetEmitterHandles())
		{
			Component->SetEmitterEnable(Handle.GetName(), Effect.OnlyEmitters.Contains(Handle.GetName()));
		}
	}
	for (const TPair<FName, float>& Input : Effect.FloatParameters)
	{
		Component->SetVariableFloat(Input.Key, Input.Value);
	}
	Component->Activate(true);
	return Component;
}

int32 EffectsQualityLevel()
{
	return UknightCombatLibrary::GetEffectsQualityLevel();
}
} // namespace

UknightGameplayAbility_HeukgwanCrystalCollapse::UknightGameplayAbility_HeukgwanCrystalCollapse(const FObjectInitializer& Initializer)
    : Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	PillarClass = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal.BP_Heukgwan_Crystal_C"));
	RockThrowClass = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Abilities/GA_Heukgwan_RockThrow.GA_Heukgwan_RockThrow_C"));
	RoarMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_FinalRoar.AM_Heukgwan_FinalRoar"));
	FinalRestMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_FinalRest.AM_Heukgwan_FinalRest"));
	ExecutedHeadPhysics = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Physics/PHYS_Heukgwan_ExecutedHead.PHYS_Heukgwan_ExecutedHead"));
	AbsorbMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_CrystalAbsorb.AM_Heukgwan_CrystalAbsorb"));
	BlinkMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BlinkBack.AM_Heukgwan_BlinkBack"));
	StaggerMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Hit.AM_Heukgwan_Hit"));
	SlamMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_PawSlam.AM_Heukgwan_PawSlam"));
	BlastMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Ult.AM_Heukgwan_Ult"));

	// 지금은 기존 흑관 에셋과 새 범위 공격 팩을 빌려 쓴다. 전용 에셋이 생기면 값만 바꾼다.
	const FSoftObjectPath CrystalFlower(TEXT("/Game/External/__AoeVFX/NS/NS_AOE_CrystalFlower.NS_AOE_CrystalFlower"));
	AbsorbCrystalEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockRelease")));
	// Hold the ground marker at the intended impact point until the thrown rock lands.
	PillarWarningEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")), 1.3f);
	GroundFireEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_ShotGround_Rage")));
	SlamGroundEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RoarGround")), 1.5f);
	SlamWaveEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RoarWave")), 1.5f);
	BlastShockEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_EnrageShock")), 2.f);
	BodyGlowOverlay = FSoftObjectPath(TEXT("/Game/External/___FlameThrowerDragonBreath/_GenericSource/Material/MI/MI_Vfx_Overlay_Berserk_Purple.MI_Vfx_Overlay_Berserk_Purple"));
	CrystallizeOverlay = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Execution/M_Heukgwan_ExecutionMineral.M_Heukgwan_ExecutionMineral"));
	ShoulderCrystalMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Execution/SM_Heukgwan_ExecutionShoulder.SM_Heukgwan_ExecutionShoulder"));
	SpikeMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/M_Heukgwan_Crystal.M_Heukgwan_Crystal"));
	struct FRockChunkGroup { const TCHAR* Suffix; int32 Count; };
	for (const FRockChunkGroup& Group : {FRockChunkGroup{TEXT("A"), 16}, FRockChunkGroup{TEXT("B"), 16}, FRockChunkGroup{TEXT("C"), 13}})
	{
		for (int32 Index = 0; Index < Group.Count; ++Index)
		{
			const FString Name = FString::Printf(TEXT("SM_Heukgwan_CoverRock_%s_Chunk%02d"), Group.Suffix, Index);
			RockWaveMeshes.Add(TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(FString::Printf(
				TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/Chunks/%s.%s"), *Name, *Name))));
		}
	}
	StormClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/Game/Knight/Environment/Sandstorm/BP_KnightSandstorm.BP_KnightSandstorm_C")));
	StormSound = FSoftObjectPath(TEXT("/Game/Knight/Audio/Ambience/AMB_Raid01_SandstormGust_Spot_Loop.AMB_Raid01_SandstormGust_Spot_Loop"));
	ShockWallMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/ShockRing/M_Heukgwan_Bedrock.M_Heukgwan_Bedrock"));
	RockWaveDustEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_FootDust")), 2.f);
	RockWaveDebrisEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockWallCrumble")), .5f);
	// The destination usually sits behind a pillar; shards gather at the height Heukgwan appears so the mark clears the cover.
	BlinkWarningEffects.Add(MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltCharge")), 1.f, {}, {}, 650.f));
	BlinkWarningEffects.Add(MakeEffect(CrystalFlower, 1.f, {TEXT("Fog")}));
	SweepDestinationCore = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockForm")), 1.4f, {}, {}, 650.f);
	SweepDestinationSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Contaminated_Pulse"));
	BlinkDepartEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")));
	BlinkArriveEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkSmoke")));
	BlinkVeilEffect = MakeEffect(AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Blink/"), TEXT("NS_Heukgwan_BlinkVeil")));
	BlinkTrailEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkTrail")));
	BlinkSoulMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Blink/"), TEXT("SM_Heukgwan_BlinkSoul"));
	BlinkSoulMaterial = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Blink/"), TEXT("M_Heukgwan_BlinkSoul"));
	BlinkDissolveMaterial = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Blink/"), TEXT("MI_Heukgwan_BlinkDissolve"));
	BlinkMistMaterial = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Blink/"), TEXT("M_Heukgwan_BlinkMist"));
	// The finale breathes black flame whether or not Heukgwan is enraged.
	BreathChargeEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathCharge_Rage")));
	BreathChargeRageEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathCharge_Rage")));
	FinalBreathMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/SM_Heukgwan_FinalBreath.SM_Heukgwan_FinalBreath"));
	GroundFlameMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/"), TEXT("SM_Heukgwan_GroundFlame"));
	RockContactMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/RockContact/Obsidian/"), TEXT("SM_Heukgwan_ObsidianJet"));
	FirstSweepGroundMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/RockContact/Obsidian/"), TEXT("SM_Heukgwan_ObsidianSurge"));
	FirstSweepAirMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/RockContact/Obsidian/"), TEXT("SM_Heukgwan_ObsidianPlume"));
	FirstSweepFlameMaterial = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/"), TEXT("M_Heukgwan_VioletFlame"));
	const TCHAR* VolumeFX = TEXT("/Game/Knight/Creatures/Heukgwan/VFX/FinalBreath/RockContact/Volume/");
	FirstBreathSystem = AssetIn(VolumeFX, TEXT("NS_Heukgwan_FirstBreath"));
	FaceRecoilSystem = AssetIn(VolumeFX, TEXT("NS_Heukgwan_FaceRecoil"));
	FlameSprayerSystem = AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathSprayer_Rage"));
	BreathSprayEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathSprayLong_Rage")), 1.f, {TEXT("Core"), TEXT("Rim"), TEXT("Embers")});
	BreathSprayRageEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathSprayLong_Rage")), 1.f, {TEXT("Core"), TEXT("Rim"), TEXT("Embers")});
	PillarCrackEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockDust")));
	PillarBreakEffect = MakeEffect(CrystalFlower, 1.f, {TEXT("FinalRock"), TEXT("FinalFog")}, {{TEXT("User._AoeVfxDuration"), .25f}});
	SpearWarningEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockForm")), .5f);
	SpearEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_Fireball_Rage")), .9f);
	SpearGroundShake = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/Effects/CS_Monster_GroundImpact.CS_Monster_GroundImpact_C"));
	CrystalLanceMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/CrystalLance/"), TEXT("SM_Heukgwan_CrystalLance"));
	SpearTipMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Mesh/SM_Janyeol_BackSpike.SM_Janyeol_BackSpike"));
	for (int32 Index = 1; Index <= 5; ++Index)
	{
		const FString Name = FString::Printf(TEXT("SM_Heukgwan_SpearShard%02d"), Index);
		SpearShardMeshes.Emplace(AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/SpearFracture/"), *Name));
	}
	SpearTipMaterial = FSoftObjectPath(TEXT("/Game/UndergroundTunnel/Materials/MI_Emissive_White01a.MI_Emissive_White01a"));
	SpearImpactEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Dark/NS_Hit_Dark_Once.NS_Hit_Dark_Once")));
	SpearFlashEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Fire/NS_Hit_Fire_Once.NS_Hit_Fire_Once")), .22f);
	SpearReflectEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Dark/NS_Hit_Dark_Once.NS_Hit_Dark_Once")), .18f);
	BlastChargeEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltCharge")));
	const TCHAR* OverloadFX = TEXT("/Game/Knight/Creatures/Heukgwan/VFX/OverloadGround/");
	OverloadWaveMaterial = AssetIn(OverloadFX, TEXT("M_OverloadGroundWave"));
	OverloadVeinMaterial = AssetIn(OverloadFX, TEXT("M_OverloadRisingVeins"));
	OverloadConduitMesh = AssetIn(OverloadFX, TEXT("SM_OverloadChestConduit"));
	const TCHAR* PressureFX = TEXT("/Game/Knight/Creatures/Heukgwan/VFX/OverloadGround/Pressure/");
	PressureGravelMesh = AssetIn(PressureFX, TEXT("SM_OverloadGravelFront"));
	PressureDustMesh = AssetIn(PressureFX, TEXT("SM_OverloadSettlingDust"));
	PressureFaultMaterial = AssetIn(PressureFX, TEXT("M_OverloadCompressionFault"));
	BlastEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_CollapseBlast")));
	CollapseAfterglowCard = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/CollapseAfterglow/"), TEXT("SM_CollapseAfterglow"));

	AbsorbLoopSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Absorb_Loop"));
	PillarWarningSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Rock_Scrape"));
	PillarRiseSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Rock_Embed"));
	BlinkArriveSound = AssetIn(HeukgwanSound, TEXT("SC_Heukgwan_Ult_WingFlap"));
	BreathChargeSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Ult_Charge"));
	BreathSound = AssetIn(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/"), TEXT("S_Janyeol_Breath_Fire_Loop"));
	PillarCrackSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Deflect"));
	SweepRockImpactSound = AssetIn(HeukgwanSound, TEXT("SC_Heukgwan_Breath_Impact"));
	BlinkRoarSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Roar_Encounter"));
	BreathPathDecal = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_GroundFireCrack.M_Janyeol_GroundFireCrack"));
	CoverSplashEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_ShotImpact_Rage")), 1.3f);
	PillarBreakSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_WeakPoint_Break"));
	SpearFlySound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Rock_Fly"));
	SpearImpactSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Rock_Embed"));
	SpearReflectSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Deflect"));
	BlastRiseSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Detonate_Warn"));
	BlastSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Global_Blast"));
	SlamSound = AssetIn(HeukgwanSound, TEXT("SC_Heukgwan_PawSlam_Impact"));
	SpikeCrackSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Part_Break"));
	TakeoffSound = AssetIn(HeukgwanSound, TEXT("SC_Heukgwan_WingFlap_Heavy"));
	for (const TCHAR* Name : {TEXT("SC_Knight_SFX"), TEXT("SC_Knight_BGM"), TEXT("SC_Knight_Voice")})
	{
		SilencedClasses.Add(TSoftObjectPtr<USoundClass>(AssetIn(TEXT("/Game/Knight/Audio/Settings/"), Name)));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}
	if (auto* Monster = Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get()))
	{
		Monster->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::OnFinalPhase);
	}
	// The finale starts on the killing blow; load its presentation ahead so nothing pops in late.
	TArray<FSoftObjectPath> Paths;
	TArray<const FknightCollapseEffect*> All = {&AbsorbCrystalEffect, &PillarWarningEffect, &SweepDestinationCore, &BlinkDepartEffect, &BlinkArriveEffect, &BlinkVeilEffect, &BlinkTrailEffect,
		&BreathChargeEffect, &BreathChargeRageEffect, &BreathSprayEffect, &BreathSprayRageEffect, &PillarCrackEffect, &PillarBreakEffect,
		&GroundFireEffect, &SlamGroundEffect, &SlamWaveEffect, &BlastShockEffect, &CoverSplashEffect, &RockWaveDustEffect, &RockWaveDebrisEffect,
		&SpearWarningEffect, &SpearEffect, &SpearImpactEffect, &SpearReflectEffect, &SpearFlashEffect, &BlastChargeEffect, &BlastEffect, &CollapseEffect};
	for (const FknightCollapseEffect& Effect : BlinkWarningEffects)
	{
		All.Add(&Effect);
	}
	for (const FknightCollapseEffect* Effect : All)
	{
		if (!Effect->System.IsNull()) Paths.AddUnique(Effect->System.ToSoftObjectPath());
	}
	for (const TSoftObjectPtr<USoundBase>* Sound : {&AbsorbLoopSound, &PillarWarningSound, &PillarRiseSound, &BlinkWarningSound, &SweepDestinationSound, &BlinkArriveSound,
		     &BreathChargeSound, &BreathSound, &SweepRockImpactSound, &PillarCrackSound, &BlinkRoarSound, &PillarBreakSound, &SpearWarningSound, &SpearFlySound, &SpearImpactSound,
		     &SpearReflectSound, &BlastRiseSound, &BlastSound, &SlamSound, &SpikeCrackSound, &TakeoffSound, &StormSound, &CollapseSound})
	{
		if (!Sound->IsNull()) Paths.AddUnique(Sound->ToSoftObjectPath());
	}
	for (const FSoftObjectPath& Asset : {PillarClass.ToSoftObjectPath(), RockThrowClass.ToSoftObjectPath(), StormClass.ToSoftObjectPath(),
		     RoarMontage.ToSoftObjectPath(), FinalRestMontage.ToSoftObjectPath(), ExecutedHeadPhysics.ToSoftObjectPath(),
		     AbsorbMontage.ToSoftObjectPath(), BlinkMontage.ToSoftObjectPath(),
		     StaggerMontage.ToSoftObjectPath(), SlamMontage.ToSoftObjectPath(), BlastMontage.ToSoftObjectPath(), FinalBreathMesh.ToSoftObjectPath(),
		     GroundFlameMesh.ToSoftObjectPath(), BlinkMistMaterial.ToSoftObjectPath(), BlinkSoulMesh.ToSoftObjectPath(), BlinkSoulMaterial.ToSoftObjectPath(), CrystalLanceMesh.ToSoftObjectPath(), SpearTipMesh.ToSoftObjectPath(), SpearTipMaterial.ToSoftObjectPath(),
		     CollapseAfterglowCard.ToSoftObjectPath(), BodyGlowOverlay.ToSoftObjectPath(), CrystallizeOverlay.ToSoftObjectPath(), ShoulderCrystalMesh.ToSoftObjectPath(),
		     SpikeMaterial.ToSoftObjectPath(), ShockWallMaterial.ToSoftObjectPath(), BreathPathDecal.ToSoftObjectPath(), SpearGroundShake.ToSoftObjectPath()})
	{
		if (!Asset.IsNull()) Paths.AddUnique(Asset);
	}
	for (const auto& Shard : SpearShardMeshes)
	{
		if (!Shard.IsNull()) Paths.AddUnique(Shard.ToSoftObjectPath());
	}
	for (const auto& RockMesh : RockWaveMeshes)
	{
		if (!RockMesh.IsNull()) Paths.AddUnique(RockMesh.ToSoftObjectPath());
	}
	for (const auto& SoundClass : SilencedClasses)
	{
		if (!SoundClass.IsNull()) Paths.AddUnique(SoundClass.ToSoftObjectPath());
	}
	if (!RockContactMesh.IsNull()) Paths.AddUnique(RockContactMesh.ToSoftObjectPath());
	if (!FirstSweepGroundMesh.IsNull()) Paths.AddUnique(FirstSweepGroundMesh.ToSoftObjectPath());
	if (!FirstSweepAirMesh.IsNull()) Paths.AddUnique(FirstSweepAirMesh.ToSoftObjectPath());
	if (!FirstSweepFlameMaterial.IsNull()) Paths.AddUnique(FirstSweepFlameMaterial.ToSoftObjectPath());
	if (!FirstBreathSystem.IsNull()) Paths.AddUnique(FirstBreathSystem.ToSoftObjectPath());
	if (!FaceRecoilSystem.IsNull()) Paths.AddUnique(FaceRecoilSystem.ToSoftObjectPath());
	if (bUseFlameSprayer && !FlameSprayerSystem.IsNull()) Paths.AddUnique(FlameSprayerSystem.ToSoftObjectPath());
	if (!PressureGravelMesh.IsNull()) Paths.AddUnique(PressureGravelMesh.ToSoftObjectPath());
	if (!PressureDustMesh.IsNull()) Paths.AddUnique(PressureDustMesh.ToSoftObjectPath());
	if (bUseGroundOverload)
	{
		auto AddIfValid = [&Paths](const FSoftObjectPath& Path)
		{
			if (!Path.IsNull()) Paths.AddUnique(Path);
		};
		if (bUsePressureFront)
		{
			AddIfValid(PressureFaultMaterial.ToSoftObjectPath());
		}
		else
		{
			AddIfValid(OverloadWaveMaterial.ToSoftObjectPath());
			AddIfValid(OverloadVeinMaterial.ToSoftObjectPath());
		}
		AddIfValid(OverloadConduitMesh.ToSoftObjectPath());
	}
	if (!Paths.IsEmpty())
	{
		Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	RestoreBodyOverlay();
	CleanupEndingEffects();
	if (auto* Monster = Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get()))
	{
		Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::OnFinalPhase);
	}
	if (Preload.IsValid()) Preload->ReleaseHandle();
	Preload.Reset();
	Super::OnRemoveAbility(ActorInfo, Spec);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnFinalPhase(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 Round)
{
	if (Phase == EknightFinalUltimatePhase::Preparing)
	{
		if (UAnimMontage* Roar = RoarMontage.LoadSynchronous())
		{
			// Skip the idle lead-in: rise and the wing-spread call fill the intro cut.
			if (UAnimInstance* Anim = Monster->GetMesh()->GetAnimInstance())
			{
				Anim->Montage_Play(Roar, RoarRate, EMontagePlayReturnType::MontageLength, RoarStartAt);
			}
		}
	}
	else if (Phase == EknightFinalUltimatePhase::ExecutionReady)
	{
		// Keep the original knockdown through its first struggle, including the execution opening.
		UAnimInstance* Anim = Monster->GetMesh()->GetAnimInstance();
		UAnimMontage* Down = Monster->GetAbilitySystemComponent()->GetCurrentMontage();
		if (Anim && Down && Down->IsValidSectionName(TEXT("Loop")))
		{
			if (FOnMontageSectionChanged* Changed = Anim->Montage_GetSectionChangedDelegate(Down))
			{
				Changed->BindUObject(this, &ThisClass::OnFallenLoop);
			}
		}
	}
	else if (Phase == EknightFinalUltimatePhase::Executing || Phase == EknightFinalUltimatePhase::Finished ||
	         Phase == EknightFinalUltimatePhase::Disabled)
	{
		// The execution animates the crystallized body again; any other exit clears it.
		CleanupEndingEffects();
		RestoreBodyOverlay();
		if (Phase == EknightFinalUltimatePhase::Finished && Monster->GetNetMode() != NM_DedicatedServer)
		{
			if (UPhysicsAsset* Physics = ExecutedHeadPhysics.LoadSynchronous())
			{
				USkeletalMeshComponent* Mesh = Monster->GetMesh();
				Mesh->SetPhysicsAsset(Physics);
				Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
				Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
				Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
				Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				// Rebuilding physics also recreates bodies for previously severed parts.
				for (int32 Index = 0; Index < Mesh->GetNumBones(); ++Index)
				{
					if (Mesh->IsBoneHidden(Index)) Mesh->TermBodiesBelow(Mesh->GetBoneName(Index));
				}
				// The execution physics asset permits limb-to-torso contacts and keeps the head chain independent.
				for (const FName Root : {FName(TEXT("neck_02")), FName(TEXT("upperarm_L")), FName(TEXT("upperarm_R")),
					FName(TEXT("thigh_L")), FName(TEXT("thigh_R"))})
				{
					Mesh->SetAllBodiesBelowSimulatePhysics(Root, true, true);
					Mesh->SetAllBodiesBelowPhysicsBlendWeight(Root, 1.f, false, true);
				}
			}
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnFallenLoop(UAnimMontage* Down, FName Section, bool bLooped)
{
	if (!bLooped || Section != TEXT("Loop")) return;
	auto* Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster) return;
	const EknightFinalUltimatePhase Phase = Monster->GetFinalUltimatePhase();
	if (Phase != EknightFinalUltimatePhase::ExecutionReady && Phase != EknightFinalUltimatePhase::Executing) return;
	UAnimInstance* Anim = Monster->GetMesh()->GetAnimInstance();
	if (Anim && Anim->GetCurrentActiveMontage() == Down)
	{
		if (UAnimMontage* Rest = FinalRestMontage.LoadSynchronous()) Anim->Montage_Play(Rest);
	}
}

UNiagaraComponent* UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnEffect(const FknightCollapseEffect& Effect, const FVector& Location,
    const FRotator& Rotation)
{
	UNiagaraSystem* const System = Effect.System.LoadSynchronous();
	if (!System || !GetWorld()) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System,
		Location + FVector(0.f, 0.f, Effect.Height), Rotation,
		FVector(Effect.Scale), true, false, ENCPoolMethod::None, false), Effect);
	if (Component)
	{
		TArray<TWeakObjectPtr<UNiagaraComponent>>& Bucket = bBlasted ? EndingEffects : Effects;
		Bucket.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& Old) { return !Old.IsValid(); });
		Bucket.Add(Component);
	}
	return Component;
}

UNiagaraComponent* UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnEffectAttached(const FknightCollapseEffect& Effect, FName Socket)
{
	UNiagaraSystem* const System = Effect.System.LoadSynchronous();
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!System || !Mesh) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAttached(System, Mesh, Socket, FVector::ZeroVector,
		FRotator::ZeroRotator, FVector(Effect.Scale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, false, false), Effect);
	if (Component)
	{
		TArray<TWeakObjectPtr<UNiagaraComponent>>& Bucket = bBlasted ? EndingEffects : Effects;
		Bucket.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& Old) { return !Old.IsValid(); });
		Bucket.Add(Component);
	}
	return Component;
}

UAudioComponent* UknightGameplayAbility_HeukgwanCrystalCollapse::PlaySound(const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location)
{
	USoundBase* const Asset = Sound.LoadSynchronous();
	UAudioComponent* const Audio = Asset ? UGameplayStatics::SpawnSoundAtLocation(this, Asset, Location) : nullptr;
	if (Audio) Sounds.Add(Audio);
	return Audio;
}

UAudioComponent* UknightGameplayAbility_HeukgwanCrystalCollapse::PlaySoundAttached(const TSoftObjectPtr<USoundBase>& Sound, USceneComponent* Parent, FName Socket)
{
	USoundBase* const Asset = Sound.LoadSynchronous();
	UAudioComponent* const Audio = Asset && Parent ? UGameplayStatics::SpawnSoundAttached(Asset, Parent, Socket) : nullptr;
	if (Audio) Sounds.Add(Audio);
	return Audio;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopEffect(TWeakObjectPtr<UNiagaraComponent>& Effect)
{
	if (UNiagaraComponent* const Component = Effect.Get())
	{
		Component->DeactivateImmediate();
	}
	Effect.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopSound(TWeakObjectPtr<UAudioComponent>& Sound) const
{
	if (UAudioComponent* const Audio = Sound.Get())
	{
		Audio->FadeOut(SoundFadeOutTime, 0.f);
	}
	Sound.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnStageEntered()
{
	if (!Boss.IsValid())
	{
		return;
	}
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	const FVector Feet = Boss->GetActorLocation() - FVector(0.f, 0.f, Boss->GetSimpleCollisionHalfHeight());
	static const FName ChestSocket(TEXT("chest"));
	switch (Stage)
	{
	case EknightCrystalCollapseStage::Absorb:
		Loop = PlaySoundAttached(AbsorbLoopSound, Mesh, ChestSocket);
		break;
	case EknightCrystalCollapseStage::PillarWarning:
		StopSound(Loop);
		for (const FVector& At : PillarLocations)
		{
			if (auto* Mark = SpawnEffect(PillarWarningEffect, At))
			{
				Mark->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
				Mark->SetDesiredAge(.22f);
				LandingMarks.Add(Mark);
			}
		}
		PlaySound(PillarWarningSound, Layout);
		break;
	case EknightCrystalCollapseStage::Rise:
		for (auto& Mark : LandingMarks) StopEffect(Mark);
		LandingMarks.Reset();
		break;
	case EknightCrystalCollapseStage::BlinkWarning:
		// A blocked blink announces again; only the latest destination keeps its marker.
		for (TWeakObjectPtr<UNiagaraComponent>& Mark : BlinkMarks)
		{
			StopEffect(Mark);
		}
		BlinkMarks.Reset();
		if (bCenterBlink)
		{
			for (const FknightCollapseEffect& Effect : BlinkWarningEffects)
			{
				BlinkMarks.Add(SpawnEffect(Effect, BlinkDestination));
			}
		}
		else
		{
			if (UMaterialInterface* Mist = BlinkMistMaterial.LoadSynchronous())
			{
				BlinkMist = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Mist, FVector(180.f, 610.f, 610.f),
					BlinkDestination, FRotator(-90.f, 0.f, 0.f), BlinkWarningSeconds + .05f);
				if (BlinkMist.IsValid()) BlinkMist->SetFadeOut(0.f, BlinkWarningSeconds, false);
			}
			PlaySound(SweepDestinationSound, BlinkDestination);
		}
		PlaySound(BlinkWarningSound, BlinkDestination);
		// Crouch and take off over the warning; the flight clip continues from the hover in Blink().
		PlayFlightClip(0.f, TakeoffTrackEnd / BlinkWarningSeconds);
		PlaySoundAttached(TakeoffSound, Mesh, ChestSocket);
		break;
	case EknightCrystalCollapseStage::BreathReady:
		bRageBreath = UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(Boss.Get());
		if (GetWorld()->GetNetMode() != NM_DedicatedServer)
		{
			if (bUseFlameSprayer) PrepareFlameSprayer();
			else PrepareBreathVolume();
		}
		break;
	case EknightCrystalCollapseStage::Sweep:
	{
		auto CreateFlame = [&](UStaticMesh* Flame, FName Name) -> USplineMeshComponent*
		{
			if (!Flame) return nullptr;
			auto* Jet = NewObject<USplineMeshComponent>(Boss.Get(), MakeUniqueObjectName(Boss.Get(), USplineMeshComponent::StaticClass(), Name), RF_Transient);
			Jet->SetAbsolute(true, true, true);
			Jet->SetMobility(EComponentMobility::Movable);
			Jet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Jet->SetGenerateOverlapEvents(false);
			Jet->SetCanEverAffectNavigation(false);
			Jet->SetCastShadow(false);
			Jet->SetVisibility(false);
			Jet->SetStaticMesh(Flame);
			Jet->SetStartScale(FVector2D(1.40f, 1.05f), false);
			Jet->RegisterComponent();
			return Jet;
		};
		if (UNiagaraComponent* Sprayer = FlameSprayer.Get())
		{
			// 화염방사 이펙트 하나가 입에서 바닥까지 다 보여 주므로 메시 불은 만들지 않는다.
			Sprayer->Activate(true);
		}
		else if (UNiagaraComponent* Volume = BreathVolume.Get())
		{
			VolumeStartTime = GetWorld()->GetTimeSeconds();
			Volume->Activate(true);
			if (SweepNumber == 2)
			{
				FinalBreath = CreateFlame(FirstSweepAirMesh.LoadSynchronous(), TEXT("MouthJet"));
				if (FinalBreath.IsValid()) FinalBreath->SetCustomPrimitiveDataFloat(0, 6.f);
			}
		}
		else
		{
			UStaticMesh* FeedMesh = RockContactMesh.LoadSynchronous();
			UStaticMesh* Ground = FeedMesh ? FirstSweepGroundMesh.LoadSynchronous() : nullptr;
			if (!Ground) Ground = FeedMesh ? FeedMesh : GroundFlameMesh.LoadSynchronous();
			UStaticMesh* AirMesh = FeedMesh ? FirstSweepAirMesh.LoadSynchronous() : nullptr;
			FinalBreath = CreateFlame(AirMesh ? AirMesh : FinalBreathMesh.LoadSynchronous(), TEXT("AirFlame"));
			GroundFlame = CreateFlame(Ground, TEXT("GroundFront"));
			if (FeedMesh && FeedMesh->GetMaterial(0))
			{
				if (AirMesh)
				{
					FinalBreath->SetCustomPrimitiveDataFloat(0, 6.f);
					FinalBreath->SetStartScale(FVector2D(1.f, 1.f), false);
				}
				GroundFlame->SetCustomPrimitiveDataFloat(0, 5.f);
				UMaterialInterface* Surface = FeedMesh->GetMaterial(0);
				if (UMaterialInterface* FirstSurface = SweepNumber == 1 ? FirstSweepFlameMaterial.LoadSynchronous() : nullptr)
				{
					if (AirMesh) FinalBreath->SetMaterial(0, FirstSurface);
					GroundFlame->SetMaterial(0, FirstSurface);
					Surface = FirstSurface;
				}
				ContactFire = UMaterialInstanceDynamic::Create(Surface, this);
				ContactFeed = CreateFlame(FeedMesh, TEXT("ContactFeed"));
				ContactFeed->SetCustomPrimitiveDataFloat(0, 2.f);
				ContactFeed->SetMaterial(0, ContactFire);
				for (int32 Side = 0; Side < 2; ++Side)
				{
					auto* Curl = CreateFlame(FeedMesh, Side == 0 ? TEXT("ContactCurlLeft") : TEXT("ContactCurlRight"));
					Curl->SetCustomPrimitiveDataFloat(0, 3.f + Side);
					Curl->SetBoundsScale(2.f);
					Curl->SetMaterial(0, ContactFire);
					CoverFlames[Side] = Curl;
				}
			}
			if (!ContactFire)
			{
				CoverFlames[0] = CreateFlame(Ground, TEXT("CoverFlameLeft"));
				CoverFlames[1] = CreateFlame(Ground, TEXT("CoverFlameRight"));
			}
		}
		if (UAnimInstance* Anim = Mesh->GetAnimInstance(); Anim && Playing && Anim->Montage_IsPlaying(Playing))
		{
			// Breathe at near-authored speed; a longer sweep keeps breathing through the hover that follows.
			Anim->Montage_SetPlayRate(Playing, FMath::Max(MinSweepFlightRate, BreathTrackLength / CurrentSweepSeconds));
		}
		StopEffect(Charge);
		SprayCountdown = 0.f;
		SweepFireAudio = PlaySound(BreathSound, Mesh->GetSocketLocation(BreathSocket));
		break;
	}
	// Spear warning, flight and reflection effects belong to each spear (several can be in the air at once).
	case EknightCrystalCollapseStage::Overload:
		// Keep at least two pillars for the blast; the run to them starts while the rings spread.
		EnsureCover(2);
		Charge = SpawnEffectAttached(BlastChargeEffect, ChestSocket);
		PlaySound(BlastRiseSound, Feet);
		break;
	case EknightCrystalCollapseStage::BlastWarning:
		// After the ground wave, give the player the full warning to reach an intact pillar.
		PlayMontageClip(BlastMontage.LoadSynchronous(), BlastTrackStart, BlastRate);
		break;
	case EknightCrystalCollapseStage::Blast:
		StopEffect(Charge);
		bBlasted = true;
		SpawnEffect(BlastEffect, Feet);
		SpawnEffect(BlastShockEffect, Feet);
		if (Mesh && GetWorld()->GetNetMode() != NM_DedicatedServer)
		{
			if (UStaticMesh* Card = CollapseAfterglowCard.Get())
			{
				UknightCollapseAfterglowComponent::Play(*Mesh, *Card, Feet);
			}
		}
		PlaySound(BlastSound, Feet);
		break;
	case EknightCrystalCollapseStage::Collapse:
		SpawnEffect(CollapseEffect, Feet);
		CrystallizeFallenBody();
		ShakeAt(Feet, .8f, 6000.f);
		PlaySoundAttached(CollapseSound, Mesh, ChestSocket);
		break;
	default:
		break;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnSoulSmoke(const FknightCollapseEffect& Effect, const FVector& At)
{
	// The body folds into (or opens out of) the soul inside a veil of smoke; the old burst keeps only its ground roll.
	SpawnEffect(BlinkVeilEffect, At);
	FknightCollapseEffect Roll = Effect;
	Roll.OnlyEmitters = {TEXT("Roll")};
	Roll.Scale *= 1.5f;
	SpawnEffect(Roll, At);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BeginBlinkDissolve()
{
	USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	UMaterialInterface* Dissolve = BlinkDissolveMaterial.LoadSynchronous();
	if (!Mesh || !Dissolve || BlinkDissolve) return;
	// Only a body that wears the dissolve's own base material can take it; anything else keeps the scale fold.
	const UMaterial* Base = Dissolve->GetBaseMaterial();
	const int32 Slots = Mesh->GetNumMaterials();
	for (int32 Slot = 0; Slot < Slots; ++Slot)
	{
		UMaterialInterface* Worn = Mesh->GetMaterial(Slot);
		if (!Worn || Worn->GetBaseMaterial() != Base) return;
	}
	BlinkDissolve = UMaterialInstanceDynamic::Create(Dissolve, this);
	BlinkBodyMaterials.Reset(Slots);
	for (int32 Slot = 0; Slot < Slots; ++Slot)
	{
		UMaterialInterface* Worn = Mesh->GetMaterial(Slot);
		BlinkBodyMaterials.Add(Worn);
		// Carry over the live enrage and wound values so the swap itself does not show.
		if (Slot == 0)
		{
			if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Worn)) BlinkDissolve->CopyParameterOverrides(Instance);
		}
		Mesh->SetMaterial(Slot, BlinkDissolve);
	}
	BlinkDissolveReach = 0.f;
	const FVector Chest = Mesh->GetSocketLocation(TEXT("chest"));
	for (int32 Bone = 0; Bone < Mesh->GetNumBones(); ++Bone)
	{
		BlinkDissolveReach = FMath::Max(BlinkDissolveReach, float(FVector::Dist(Chest, Mesh->GetBoneLocation(Mesh->GetBoneName(Bone)))));
	}
	// The berserk overlay draws a second shell over the whole mesh; it would outline the burnt-away parts.
	BlinkHiddenOverlay = Mesh->GetOverlayMaterial();
	bBlinkOverlayHidden = BlinkHiddenOverlay != nullptr;
	if (bBlinkOverlayHidden) Mesh->SetOverlayMaterial(nullptr);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SetBlinkDissolveRadius(float Radius)
{
	if (!BlinkDissolve || !Boss.IsValid()) return;
	const FVector Chest = Boss->GetMesh()->GetSocketLocation(TEXT("chest"));
	BlinkDissolve->SetVectorParameterValue(TEXT("BlinkDissolveCenter"), FLinearColor(Chest.X, Chest.Y, Chest.Z, 0.f));
	BlinkDissolve->SetScalarParameterValue(TEXT("BlinkDissolveRadius"), Radius);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EndBlinkDissolve()
{
	USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (Mesh && BlinkDissolve)
	{
		for (int32 Slot = 0; Slot < BlinkBodyMaterials.Num() && Slot < Mesh->GetNumMaterials(); ++Slot)
		{
			if (Mesh->GetMaterial(Slot) == BlinkDissolve) Mesh->SetMaterial(Slot, BlinkBodyMaterials[Slot]);
		}
		// Something else may have set its own overlay meanwhile; only put ours back over an empty slot.
		if (bBlinkOverlayHidden && !Mesh->GetOverlayMaterial()) Mesh->SetOverlayMaterial(BlinkHiddenOverlay);
	}
	if (ShoulderCrystal.IsValid()) ShoulderCrystal->SetVisibility(true);
	BlinkBodyMaterials.Reset();
	BlinkDissolve = nullptr;
	BlinkHiddenOverlay = nullptr;
	bBlinkOverlayHidden = false;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateBlinkDeparture()
{
	if (!Boss.IsValid() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	if (FVector::DistSquared2D(Boss->GetActorLocation(), BlinkDestination) < 4.f) return;

	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	if (!BlinkMeshScale.IsSet()) BlinkSoulOrigin = Mesh->GetSocketLocation(TEXT("chest"));
	const FVector End = BlinkDestination + FVector::UpVector * SweepDestinationCore.Height;
	const FVector Span = End - BlinkSoulOrigin;
	const double Lift = FMath::Min(Span.Size2D() * .065, 250.);
	if (!BlinkMeshScale.IsSet())
	{
		BlinkMeshScale = Mesh->GetRelativeScale3D();
		BeginBlinkDissolve();
		SpawnSoulSmoke(BlinkDepartEffect, BlinkSoulOrigin);
		UStaticMesh* const SoulMesh = BlinkSoulMesh.LoadSynchronous();
		if (!SoulMesh) return;
		auto* Soul = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Soul->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Soul->SetGenerateOverlapEvents(false);
		Soul->SetCanEverAffectNavigation(false);
		Soul->SetCastShadow(false);
		Soul->SetStaticMesh(SoulMesh);
		if (UMaterialInterface* Material = BlinkSoulMaterial.LoadSynchronous()) Soul->SetMaterial(0, Material);
		Soul->SetCustomPrimitiveDataVector4(BlinkPathSlot, FVector4(Span, Lift));
		Soul->RegisterComponent();
		BlinkSoul = Soul;
		AknightGhostTrailActor::SpawnGhostFromCharacter(Boss.Get(), nullptr, FLinearColor(.24f, .08f, .36f), .36f, .32f);
	}
	if (!BlinkSoul.IsValid()) return;
	const float Phase = FMath::Clamp(Age / BlinkWarningSeconds, 0.f, 1.f);
	const float Unfurl = FMath::SmoothStep(0.f, .32f, Phase);
	if (BlinkDissolve)
	{
		// The body burns away from the far edges toward the chest, then folds once nothing is left to see.
		const float Burn = FMath::SmoothStep(BlinkBurnStart, BlinkBurnEnd, Phase);
		SetBlinkDissolveRadius(FMath::Lerp(BlinkDissolveReach + BlinkDissolveNoise, -BlinkDissolveNoise, Burn));
		Mesh->SetRelativeScale3D(BlinkMeshScale.GetValue() * (Burn >= 1.f ? .015f : 1.f));
		if (ShoulderCrystal.IsValid()) ShoulderCrystal->SetVisibility(Burn < .6f);
	}
	else
	{
		const float Fold = FMath::SmoothStep(.10f, .36f, Phase);
		Mesh->SetRelativeScale3D(BlinkMeshScale.GetValue() * FMath::Lerp(1.f, .015f, Fold));
	}

	const float FlightClock = BlinkFlightClock(Age);
	const double Travel = FMath::SmoothStep(0.f, 1.f, FlightClock);
	const FVector At = BlinkSoulOrigin + Span * Travel + FVector::UpVector * Lift * FMath::Sin(PI * Travel);
	const FVector Tangent = Span + FVector::UpVector * Lift * PI * FMath::Cos(PI * Travel);
	// The mesh origin is the core. The two swept wings and tail extend behind it in flight space.
	const FVector Size(FMath::Lerp(.20f, 1.f, Unfurl), FMath::Lerp(.32f, 1.f, Unfurl), FMath::Lerp(.35f, 1.f, Unfurl));
	BlinkSoul->SetWorldTransform(FTransform(Tangent.Rotation(), At, Size));
	BlinkSoul->SetCustomPrimitiveDataFloat(0, Unfurl);
	BlinkSoul->SetCustomPrimitiveDataFloat(BlinkFlightClockSlot, FlightClock);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateBlinkArrival()
{
	if (!BlinkMeshScale.IsSet() || !BlinkSoul.IsValid()) return;
	const float Reform = FMath::SmoothStep(0.f, BlinkBodyReformSeconds, Age);
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	if (BlinkDissolve)
	{
		// The body fills back out from the chest, its edge still burning.
		Mesh->SetRelativeScale3D(BlinkMeshScale.GetValue());
		SetBlinkDissolveRadius(FMath::Lerp(-BlinkDissolveNoise, BlinkDissolveReach + BlinkDissolveNoise, Reform));
		if (ShoulderCrystal.IsValid()) ShoulderCrystal->SetVisibility(Reform > .4f);
	}
	else
	{
		Mesh->SetRelativeScale3D(BlinkMeshScale.GetValue() * FMath::Lerp(.015f, 1.f, Reform));
	}
	// Let the trailing fire catch up to the actual animated chest as the body opens around it.
	const FVector End = BlinkDestination + FVector::UpVector * SweepDestinationCore.Height;
	BlinkSoul->SetWorldLocation(FMath::Lerp(End, Mesh->GetSocketLocation(TEXT("chest")), Reform));
	BlinkSoul->SetWorldScale3D(FVector(1.f - .78f * Reform, 1.f - .60f * Reform, 1.f - .54f * Reform));
	BlinkSoul->SetCustomPrimitiveDataFloat(0, 1.f - Reform);
	BlinkSoul->SetCustomPrimitiveDataFloat(BlinkFlightClockSlot, BlinkFlightClock(BlinkWarningSeconds + Age));
	if (Age >= BlinkBodyReformSeconds) ClearBlinkDeparture();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearBlinkDeparture()
{
	if (BlinkMeshScale.IsSet() && Boss.IsValid()) Boss->GetMesh()->SetRelativeScale3D(BlinkMeshScale.GetValue());
	BlinkMeshScale.Reset();
	EndBlinkDissolve();
	if (BlinkSoul.IsValid()) BlinkSoul->DestroyComponent();
	BlinkSoul.Reset();
	if (BlinkMist.IsValid()) BlinkMist->DestroyComponent();
	BlinkMist.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnBlinkTrail(const FVector& FromFeet, const FVector& ToFeet)
{
	// Same path as the regular blink: from body height at departure up to where Heukgwan reappears.
	const FVector Start = FromFeet + FVector(0.f, 0.f, 450.f);
	const FVector End = ToFeet + FVector(0.f, 0.f, 650.f);
	const int32 Segments = FMath::Max(1, FMath::RoundToInt(FVector::Dist(Start, End) / BlinkTrailSpacing));
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		SpawnEffect(BlinkTrailEffect, FMath::Lerp(Start, End, (Index + .5f) / Segments), (End - Start).Rotation());
	}
}

float UknightGameplayAbility_HeukgwanCrystalCollapse::SprayBreath(float Delta, float& SurfaceReach)
{
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	const FVector Mouth = Mesh->GetSocketLocation(BreathSocket);
	const APawn* Player = TrackedBreathTarget.Get();
	const FVector Forward = Player ? (Player->GetActorLocation() - Mouth).GetSafeNormal2D() : FRotator(0, BreathYaw, 0).Vector();
	AknightMonsterCrystal* Rock = nullptr;
	const FVector Origin = SweepNumber >= FirstCycleSweep ? Boss->GetActorLocation() : Mouth;
	const FVector End = FinalBreathEnd(Origin, Forward, Rock);
	const float Reach = FVector::Dist2D(Origin, End);
	SurfaceReach = Reach;
	const float FeetZ = Boss->GetActorLocation().Z - Boss->GetSimpleCollisionHalfHeight();
	const auto FloorPoint = [&](FVector At)
	{
		FHitResult Floor;
		At.Z = FeetZ;
		if (GetWorld()->LineTraceSingleByObjectType(Floor, At + FVector::UpVector * 450., At - FVector::UpVector * 1200.,
			FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(CollapseFlameFloor), false, Boss.Get())) &&
			Boss->GetCharacterMovement()->IsWalkable(Floor))
		{
			At.Z = Floor.ImpactPoint.Z;
		}
		return At + FVector::UpVector * 8.;
	};
	float Landing = FMath::Clamp((Mouth.Z - FeetZ) * 1.15f, 250., 1800.);
	if (Player) Landing = FMath::Min<double>(Landing, .7 * FVector::Dist2D(Mouth, Player->GetActorLocation()));
	Landing = FMath::Min(Landing, Reach * .90f);
	float DamageReach = Age < AirFlameTravel + Delta ? -1.f : Landing + GroundRushDistance(Age - Delta) + 40.f;
	const float SprayFront = FMath::Min(Reach, Landing + GroundRushDistance(Age) + 40.f);
	// 조준은 빠르게 벽까지 옮겨 불이 처음부터 끝 방향으로 날아가게 한다.
	const bool bReachedCover = Rock && Age >= AirFlameTravel && SprayFront >= Reach - 2.f;
	const FVector FrontPoint = bReachedCover ? End : FloorPoint(Origin + Forward * SprayFront);
	// 화염방사 이펙트를 쓰면 피해와 결정 충돌은 보이는 불 끝(실측 곡선)을 따라간다. 조준보다 늦게 도착한다.
	bool bFlameAtCover = bReachedCover;
	FVector FlameTip = FrontPoint;
	if (const UNiagaraComponent* Sprayer = FlameSprayer.Get())
	{
		const FVector SprayFrom = Sprayer->GetComponentLocation();
		const FVector Flight = (FrontPoint - SprayFrom).GetSafeNormal();
		const auto TipReach = [&](float Time) { return float(FVector::Dist2D(Origin, SprayFrom + Flight * FlameTipDistance(Time))); };
		if (DamageReach >= 0.f) DamageReach = TipReach(Age - Delta);
		bFlameAtCover = bReachedCover && TipReach(Age) >= Reach - 2.f;
		FlameTip = SprayFrom + Flight * FMath::Min(FlameTipDistance(Age), float(FVector::Dist(SprayFrom, FrontPoint)));
	}
	if (UAudioComponent* Audio = SweepFireAudio.Get())
	{
		const APawn* Listener = Target();
		Audio->SetWorldLocation(Listener ? FMath::ClosestPointOnSegment(Listener->GetActorLocation(), Mouth, FlameTip) : Mouth);
	}
	if (bFlameAtCover && Rock->GetOwner() == Boss.Get() && Rock->GetCollapseBlocksLeft() > 0 && !Blocked.Contains(Rock))
	{
		Blocked.Add(Rock);
		Rock->ShowCollapseSweepImpact();
		PlaySound(SweepRockImpactSound, End);
		SpawnEffect(CoverSplashEffect, End, (-Forward).Rotation());
		UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse breath %d: flame contact %s at %s"), SweepNumber, *Rock->GetName(), *End.ToCompactString());
	}
	if (FlameSprayer.IsValid())
	{
		// 조준점(착지 뒤 바닥을 타고 밀려가는 지점)을 향해 뿜고, 불 길이도 조준점까지로 맞춘다. 피해는 위에서 불 끝을 따라간다.
		// 쓸기 중에는 흑관이 플레이어 쪽으로 돌아서 입 방향과 거의 같다.
		UpdateFlameSprayer(FrontPoint, bReachedCover ? Rock : nullptr, End);
		return DamageReach;
	}
	if (BreathVolume.IsValid())
	{
		if (const APawn* Hero = Player ? Player : Target()) UpdateBreathVolume(Mouth, Forward, *Hero);
		return DamageReach;
	}
	const FVector Ignite = FloorPoint(Origin + Forward * Landing);
	const FVector AirPath = Ignite - Mouth;
	const FRotator Nozzle = AirPath.Rotation();
	if (auto* Air = FinalBreath.Get())
	{
		const float Alpha = FMath::Clamp(Age / AirFlameTravel, 0.f, 1.f);
		Air->SetWorldLocation(Mouth);
		Air->SetEndScale(FVector2D(1.85f * Alpha, 1.4f * Alpha), false);
		Air->SetStartAndEnd({}, AirPath * Alpha, AirPath * Alpha, AirPath * Alpha);
		Air->SetVisibility(Alpha > 0.f);
	}

	const float Front = FMath::Min(Reach, Landing + GroundRushDistance(Age) + 40.f);
	const FVector Tip = FloorPoint(Origin + Forward * Front);
	if (auto* Fire = GroundFlame.Get())
	{
		Fire->SetVisibility(Age >= AirFlameTravel);
		if (Fire->IsVisible())
		{
			const FVector Span = Tip - Ignite;
			const FVector Middle = FloorPoint((Tip + Ignite) * .5);
			const FVector Bend = 4. * (Middle - (Tip + Ignite) * .5);
			Fire->SetWorldLocation(Ignite);
			Fire->SetStartScale(FVector2D(1.65f, ContactFire ? 1.32f : .68f), false);
			float TipWidth = FMath::Clamp(1.8f + (Front - Landing) / 2600.f, 1.8f, 4.8f);
			if (Rock && ContactFire)
			{
				// Gather the incoming sheet into the struck face; the surface flame supplies its width on impact.
				const float ContactWidth = FMath::Clamp(Rock->GetCoverRadius() / 220.f, .45f, 1.1f);
				TipWidth = FMath::Lerp(ContactWidth, TipWidth, FMath::SmoothStep(0.f, 420.f, Reach - Front));
			}
			Fire->SetEndScale(FVector2D(TipWidth, 1.12f), false);
			Fire->SetStartAndEnd({}, Span + Bend, Span, Span - Bend);
		}
	}
	const bool bContact = Rock && Age >= AirFlameTravel && Front >= Reach - 2.f;
	if (ContactFire) UpdateContactFire(bContact ? Rock : nullptr, Tip, Forward);
	for (int32 Index = 0; !ContactFire && Index < 2; ++Index)
	{
		auto* Flank = CoverFlames[Index].Get();
		if (!Flank) continue;
		Flank->SetVisibility(bContact);
		if (!bContact) continue;
		const FVector RockCenter = Rock->GetActorLocation();
		const FVector Face = (Tip - RockCenter).GetSafeNormal2D(UE_SMALL_NUMBER, -Forward);
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Face) * (Index == 0 ? -1. : 1.);
		const float Radius = Rock->GetCoverRadius();
		const FVector Lip = FloorPoint(RockCenter + Radius * (1.3 * Side - .18 * Face));
		Flank->SetWorldLocation(Tip);
		Flank->SetStartScale(FVector2D(.85f, .78f), false);
		Flank->SetEndScale(FVector2D(.42f, .32f), false);
		Flank->SetStartAndEnd({}, Side * Radius * 2., Lip - Tip, (Side * .4 - Face) * Radius);
	}

	// The obsidian jet supplies its own nozzle. Use Niagara pulses with the legacy flames.
	if (!ContactFire)
	{
		SprayCountdown -= Delta;
		while (SprayCountdown <= 0.f)
		{
			SprayCountdown += BreathSprayInterval;
			const FknightCollapseEffect& Effect = bRageBreath ? BreathSprayRageEffect : BreathSprayEffect;
			if (UNiagaraComponent* Component = SpawnEffect(Effect, Mouth, Nozzle))
			{
				Component->SetWorldScale3D(Mesh->GetComponentScale() * Effect.Scale);
			}
		}
	}
	// Grounded players can take damage only after the visible front has crossed their position.
	return DamageReach;
}

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::FinalBreathEnd(const FVector& Mouth, const FVector& Forward, AknightMonsterCrystal*& CoverRock) const
{
	const float FeetZ = Boss->GetActorLocation().Z - Boss->GetSimpleCollisionHalfHeight();
	const FVector FloorStart(Mouth.X, Mouth.Y, FeetZ);
	const FVector Probe = FloorStart + FVector::UpVector * 170.f;
	const FVector TraceOffset = Forward * 30000.f;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseFlameExtent), false, Boss.Get());
	FHitResult Wall;
	const bool bHitWall = GetWorld()->LineTraceSingleByObjectType(Wall, Probe, Probe + TraceOffset,
		FCollisionObjectQueryParams(ECC_WorldStatic), Query);
	FVector End = bHitWall ? Wall.ImpactPoint : Probe + TraceOffset;
	if (!bHitWall || Boss->GetCharacterMovement()->IsWalkable(Wall))
	{
		// On rising terrain follow the playable floor to its edge instead of ending the flame halfway across the arena.
		FVector Edge;
		if (UNavigationSystemV1::NavigationRaycast(Boss.Get(), FloorStart, FloorStart + TraceOffset, Edge) &&
			FVector::DistSquared2D(Probe, Edge) > (bHitWall ? FVector::DistSquared2D(Probe, End) : 1.))
		{
			End = Edge + FVector::UpVector * 150.f;
		}
	}
	// The flame has width: the leading edge catches a cover pillar slightly before the core crosses its center.
	FHitResult Cover;
	if (GetWorld()->SweepSingleByObjectType(Cover, Probe, End, FQuat::Identity, FCollisionObjectQueryParams(ECC_Destructible),
		FCollisionShape::MakeSphere(75.f), Query))
	{
		CoverRock = Cast<AknightMonsterCrystal>(Cover.GetActor());
		End = FMath::ClosestPointOnSegment(Cover.ImpactPoint, Probe, End);
	}
	return End;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateContactFire(AknightMonsterCrystal* Rock, const FVector& Tip, const FVector& Forward)
{
	auto* Surface = Rock ? Cast<UStaticMeshComponent>(Rock->GetRootComponent()) : nullptr;
	if (Surface && Surface->GetStaticMesh())
	{
		const bool bNewContact = !ContactShells[0].IsValid() || ContactShells[0]->GetAttachParent() != Surface || Age - LastContact > .18f;
		if (bNewContact)
		{
			ContactStart = Age;
			for (int32 Layer = 0; Layer < UE_ARRAY_COUNT(ContactShells); ++Layer)
			{
				auto* Shell = ContactShells[Layer].Get();
				if (!Shell)
				{
					Shell = NewObject<UStaticMeshComponent>(Boss.Get(), MakeUniqueObjectName(Boss.Get(), UStaticMeshComponent::StaticClass(), TEXT("ContactShell")), RF_Transient);
					Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Shell->SetGenerateOverlapEvents(false);
					Shell->SetCanEverAffectNavigation(false);
					Shell->SetCastShadow(false);
					Shell->bReceivesDecals = false;
					Shell->SetBoundsScale(2.f);
					Shell->SetCustomPrimitiveDataFloat(0, float(Layer));
					Shell->RegisterComponent();
					ContactShells[Layer] = Shell;
				}
				Shell->AttachToComponent(Surface, FAttachmentTransformRules::SnapToTargetIncludingScale);
				Shell->SetStaticMesh(Surface->GetStaticMesh());
				for (int32 Slot = 0; Slot < Shell->GetNumMaterials(); ++Slot) Shell->SetMaterial(Slot, ContactFire);
				Shell->SetVisibility(true);
			}
		}
		LastContact = Age;
		const FVector ContactCenter(Surface->Bounds.Origin.X, Surface->Bounds.Origin.Y, Tip.Z);
		const FVector Face = (Tip - ContactCenter).GetSafeNormal2D(UE_SMALL_NUMBER, -Forward);
		if (auto* Feed = ContactFeed.Get())
		{
			// The ground flame texture tapers before its spline endpoint. Carry that tail into the physical rock face.
			const float Radius = Rock->GetCoverRadius();
			const FVector Start = Tip - Forward * (Radius * 2.8f) + FVector::UpVector * 8.;
			const FVector AtHeight = ContactCenter + FVector::UpVector * (Radius * .40f);
			FHitResult FaceHit;
			const bool bHit = Surface->LineTraceComponent(FaceHit, AtHeight + Face * (Radius * 3.f), AtHeight, FCollisionQueryParams(SCENE_QUERY_STAT(CollapseContactFace), true));
			const FVector End = bHit ? FaceHit.ImpactPoint - Face * 12.f : Tip + FVector::UpVector * (Radius * .40f);
			const FVector Span = End - Start;
			Feed->SetWorldLocation(Start);
			Feed->SetStartScale(FVector2D(.95f, .74f), false);
			Feed->SetEndScale(FVector2D(1.15f, .86f), false);
			Feed->SetStartAndEnd({}, Forward * Span.Size(), Span, Span * .72 + FVector::UpVector * 85.);
			Feed->SetVisibility(true);
			// Reveal each curved streamline from the wetted face outwards. Its tail dissolves beside the rock.
			for (int32 Index = 0; Index < 2; ++Index)
			{
				auto* Curl = CoverFlames[Index].Get();
				if (!Curl) continue;
				const bool bLeft = Index == 0;
				const FVector Side = FVector::CrossProduct(FVector::UpVector, Face) * (bLeft ? -1. : 1.);
				// The face gathers first. Unequal travel times keep the two streams from opening in lockstep.
				const float TravelStart = bLeft ? .055f : .075f;
				const float TravelEnd = bLeft ? .48f : .54f;
				const float Advance = FMath::SmoothStep(TravelStart, TravelEnd, Age - ContactStart);
				Curl->SetVisibility(Advance > .001f);
				if (Advance <= .001f) continue;
				const FVector Tail = ContactCenter + Radius * (Side * (bLeft ? 2.18f : 2.02f) - Face * (bLeft ? 1.47f : 1.33f)) + FVector::UpVector * (bLeft ? 24.f : 18.f);
				FVector AlongFace = (Side * 2.75f + Face * .28f + FVector::UpVector * .10f) * Radius;
				FVector AlongSide = (Side * .76f - Face * 2.28f - FVector::UpVector * .18f) * Radius;
				const FVector Length = Tail - End;
				// Place the middle of the cubic just outside the visible flank, including asymmetric cover meshes.
				const FVector Shoulder = ContactCenter + FVector::UpVector * (Radius * .34f);
				const FVector Outward = (Side + Face * .18f).GetSafeNormal();
				FHitResult FlankHit;
				if (Surface->LineTraceComponent(FlankHit, Shoulder + Outward * Radius * 3.f, Shoulder, FCollisionQueryParams(SCENE_QUERY_STAT(CollapseContactFlank), true)))
				{
					const FVector Mid = End + FMath::CubicInterp(FVector::ZeroVector, AlongFace, Length, AlongSide, .5f);
					const FVector Adjust = (FlankHit.ImpactPoint + Outward * 20.f - Mid) * 4.f;
					AlongFace += Adjust;
					AlongSide -= Adjust;
				}
				const FVector Leading = FMath::CubicInterp(FVector::ZeroVector, AlongFace, Length, AlongSide, Advance);
				const FVector Tangent = FMath::CubicInterpDerivative(FVector::ZeroVector, AlongFace, Length, AlongSide, Advance);
				Curl->SetWorldLocation(End);
				Curl->SetStartScale(FVector2D(.85f, 1.1f), false);
				Curl->SetEndScale(FVector2D(1.25f, 1.72f), false);
				Curl->SetStartAndEnd({}, AlongFace * Advance, Leading, Tangent * Advance);
			}
		}
		ContactFire->SetVectorParameterValue(TEXT("Center"), FLinearColor(ContactCenter));
		ContactFire->SetVectorParameterValue(TEXT("Face"), FLinearColor(Face));
		ContactFire->SetScalarParameterValue(TEXT("Radius"), FMath::Max(1.f, Rock->GetCoverRadius()));
	}
	else if (!ContactShells[0].IsValid())
	{
		return;
	}
	const float Fade = 1.f - FMath::SmoothStep(0.f, .18f, Age - LastContact);
	ContactFire->SetScalarParameterValue(TEXT("ContactAge"), Age - ContactStart);
	ContactFire->SetScalarParameterValue(TEXT("Strength"), Fade);
	if (Fade <= 0.f)
	{
		if (ContactFeed.IsValid()) ContactFeed->SetVisibility(false);
		for (auto& Curl : CoverFlames)
			if (Curl.IsValid()) Curl->SetVisibility(false);
		for (auto& Shell : ContactShells)
			if (Shell.IsValid()) Shell->SetVisibility(false);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopFinalBreath()
{
	for (auto& Shell : ContactShells)
	{
		if (Shell.IsValid()) Shell->DestroyComponent();
		Shell.Reset();
	}
	ContactFire = nullptr;
	for (auto* Flame : {&FinalBreath, &GroundFlame, &CoverFlames[0], &CoverFlames[1], &ContactFeed})
	{
		if (Flame->IsValid()) Flame->Get()->DestroyComponent();
		Flame->Reset();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BreakPillar(AknightMonsterCrystal& Rock)
{
	SpawnEffect(PillarBreakEffect, Rock.GetActorLocation());
	PlaySound(PillarBreakSound, Rock.GetActorLocation());
	ShakeAt(Rock.GetActorLocation(), .5f, 3000.f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopPresentation()
{
	StopBreathVolume();
	StopFlameSprayer(false);
	StopSound(SweepFireAudio);
	StopOverloadGround();
	ClearBlinkDeparture();
	StopFinalBreath();
	ClearSpears();
	ClearFallingCrystals();
	ClearGroundFire();
	ClearBreathPath(0.f);
	ClearScorch();
	StopBreathWarning();
	StopSpearPulse();
	EndStorm();
	BurnEdgeLeft = 0.f;
	ClearSpikeRings();
	EndSilence();
	if (!MoodLights.IsEmpty() || !MoodSkies.IsEmpty() || !MoodFogs.IsEmpty())
	{
		MoodLastTime = GetWorld()->GetRealTimeSeconds();
		GetWorld()->GetTimerManager().SetTimer(MoodTimer, this, &ThisClass::RestoreMoodStep, 1.f / 30.f, true);
	}
	for (FNewPillar& Pending : NewPillars) StopEffect(Pending.Mark);
	NewPillars.Reset();
	ClearSpearFragments();
	ClearAbsorbShards();
	for (auto& Mark : LandingMarks) StopEffect(Mark);
	LandingMarks.Reset();
	// After the blast the remaining smoke and sound belong to the ending; any other exit (raid lost, boss removed) cuts everything.
	StopEffect(Charge);
	for (TWeakObjectPtr<UNiagaraComponent>& Mark : BlinkMarks)
	{
		StopEffect(Mark);
	}
	StopSound(Loop);
	for (TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
	{
		StopEffect(Effect);
	}
	Effects.Reset();
	if (!bBlasted)
	{
		RestoreBodyOverlay();
		CleanupEndingEffects();
		for (TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
		{
			StopSound(Sound);
		}
	}
	else
	{
		// Super::EndAbility() clears timers bound to `this`, so EndingCleanupTimer is armed after it returns.
	}
	Sounds.Reset();
	BlinkMarks.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FadeEndingEffects()
{
	for (TWeakObjectPtr<UNiagaraComponent>& Effect : EndingEffects)
	{
		if (UNiagaraComponent* const Component = Effect.Get())
		{
			Component->Deactivate();
		}
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(EndingCleanupTimer, this, &ThisClass::CleanupEndingEffects, 2.5f, false);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::CleanupEndingEffects()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EndingCleanupTimer);
	}
	for (TWeakObjectPtr<UNiagaraComponent>& Effect : EndingEffects)
	{
		StopEffect(Effect);
	}
	EndingEffects.Reset();
}

APawn* UknightGameplayAbility_HeukgwanCrystalCollapse::Target() const
{
	const auto* PC = GetWorld()->GetFirstPlayerController();
	return PC ? PC->GetPawn() : nullptr;
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::GroundAt(const FVector& At, FVector& Ground) const
{
	FVector Nav;
	if (!UNavigationSystemV1::K2_ProjectPointToNavigation(Boss.Get(), At, Nav, nullptr, {}, FVector(180, 180, 1600)))
	{
		return false;
	}
	FHitResult HitResult;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseGround), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	if (!GetWorld()->LineTraceSingleByObjectType(
	        HitResult, Nav + FVector(0, 0, 90), Nav - FVector(0, 0, 250), FCollisionObjectQueryParams(ECC_WorldStatic), Query) ||
	    !Boss->GetCharacterMovement()->IsWalkable(HitResult))
	{
		return false;
	}
	Ground = HitResult.ImpactPoint;
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, Info, Activation, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !Boss.IsValid() ||
	    !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		EndAbility(Handle, Info, Activation, true, true);
		return;
	}
	CleanupEndingEffects();
	FBox Arena(ForceInit);
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Boss->GetActorLocation()))
		{
			Arena = Bounds;
			break;
		}
	}
	const FVector ArenaMid = Arena.IsValid ? Arena.GetCenter() : Boss->GetActorLocation();
	const FVector SurfaceSeed(ArenaMid.X, ArenaMid.Y, Boss->GetActorLocation().Z - Boss->GetSimpleCollisionHalfHeight());
	if (!Arena.IsValid || !GroundAt(SurfaceSeed, Center) || !Target() || !PillarClass.LoadSynchronous() || !RockThrowClass.LoadSynchronous())
	{
		UE_LOG(LogknightAI, Error, TEXT("Crystal collapse could not initialize the arena, player or pillar class."));
		FinishPattern();
		return;
	}
	SweepNumber = SpearNumber = BlinkRetries = 0;
	ClearFallingCrystals();
	ClearGroundFire();
	NewPillars.Reset();
	bTurning = false;
	ClearSpears();
	bBlasted = false;
	Boss->GetCharacterMovement()->StopMovementImmediately();
	const auto* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>();
	const FVector Landing = Raid && Raid->GetUltimateBoss() == Boss.Get() ? Raid->GetEntranceCombatLocation()
		: Center + FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const FRotator Facing = (Target()->GetActorLocation() - Landing).GetSafeNormal2D().Rotation();
	SpawnEffect(BlinkDepartEffect, Boss->GetActorLocation());
	if (!Boss->TeleportTo(Landing, Facing))
	{
		UE_LOG(LogknightAI, Warning, TEXT("Crystal collapse: entrance landing obstructed at %s"), *Landing.ToCompactString());
	}
	SpawnEffect(BlinkArriveEffect, Boss->GetActorLocation());
	Playing = AbsorbMontage.LoadSynchronous();
	// The crouch gathers for two seconds and the wings burst open as the absorb ends; the flapping loop carries the pillar landing.
	if (Playing && Boss->PlayAnimMontage(Playing, AbsorbRate) > 0.f)
	{
		if (auto* Instance = Boss->GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(Playing))
		{
			Instance->PushDisableRootMotion();
		}
	}
	const auto Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->GetCrystals();
	for (const auto& Weak : Crystals)
	{
		auto* Rock = Weak.Get();
		if (!Rock || !Arena.IsInsideXY(Rock->GetActorLocation()) || (Rock->IsThrown() && Rock->GetOwner() != Boss.Get()))
		{
			continue;
		}
		if (Rock->IsCover() || Rock->IsAirborne())
		{
			const FVector Start = Rock->GetActorLocation() + FVector::UpVector * 160.f;
			SpawnEffect(AbsorbCrystalEffect, Start);
			if (auto* Source = Cast<UStaticMeshComponent>(Rock->GetRootComponent()); Source && Source->GetStaticMesh())
			{
				auto* Shard = NewObject<UStaticMeshComponent>(Boss.Get());
				Shard->SetStaticMesh(Source->GetStaticMesh());
				Shard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Shard->SetCanEverAffectNavigation(false);
				Shard->SetCastShadow(false);
				Shard->SetWorldScale3D(Source->GetComponentScale() * .35f);
				Shard->SetWorldLocation(Start);
				Shard->RegisterComponent();
				AbsorbShards.Emplace(Start, Shard);
			}
		}
		Rock->SetCollapseAbsorbed(true);
		Absorbed.Add(Rock);
	}
	LastTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	BeginMood();
	BeginStorm();
	if (UMaterialInterface* const GlowBase = BodyGlowOverlay.LoadSynchronous())
	{
		// The stock berserk overlay paints a magenta pattern over the whole body. Keep only a faint
		// rim so the silhouette still reads against the dark sky without tinting the scales.
		UMaterialInstanceDynamic* const Glow = UMaterialInstanceDynamic::Create(GlowBase, this);
		Glow->SetScalarParameterValue(TEXT("_VfxMix"), BodyGlowMix);
		Glow->SetScalarParameterValue(TEXT("MAXMix"), BodyGlowMix * .3f);
		Glow->SetScalarParameterValue(TEXT("RimBoost(RF)"), BodyGlowRimBoost);
		Glow->SetVectorParameterValue(TEXT("DetailColor(RF)"), FLinearColor(.04f, 0.f, .035f));
		Glow->SetVectorParameterValue(TEXT("ColorGlowRim(RF)"), BodyGlowColor);
		SetBodyOverlay(Glow);
	}
	SetStage(EknightCrystalCollapseStage::Absorb);
	if (IsActive() && (!Boss.IsValid() || !Boss->StartFinalUltimateRound(1))) K2_EndAbility();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SetStage(EknightCrystalCollapseStage Next)
{
	if (Stage == EknightCrystalCollapseStage::SweepRecovery || (Stage == EknightCrystalCollapseStage::Sweep && Next != EknightCrystalCollapseStage::SweepRecovery))
	{
		StopBreathVolume();
	}
	if (Stage == EknightCrystalCollapseStage::Sweep)
	{
		StopFinalBreath();
		// 새 불은 멈추고 이미 뿜은 불은 날아가 사라지게 둔다.
		StopFlameSprayer(true);
		StopSound(SweepFireAudio);
	}
	// Keep the travelling soul through a successful landing; obstruction retries and interruptions restore the body.
	if (Next != EknightCrystalCollapseStage::BreathReady && Next != EknightCrystalCollapseStage::Overload &&
		(BlinkMeshScale.IsSet() || BlinkMist.IsValid())) ClearBlinkDeparture();
	if (Stage == EknightCrystalCollapseStage::BlastWarning) StopOverloadGround();
	Age = 0.f;
	Stage = Next;
	OnStageEntered();
	OnStageChanged.Broadcast(Stage);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PlayFlightClip(float TrackStart, float Rate)
{
	// The BlinkBack montage contains three normal-attack damage notifies. Reuse its flight
	// motion and slot; only this ability owns hit windows and cover consumption during the finale.
	PlayMontageClip(BlinkMontage.LoadSynchronous(), TrackStart, Rate);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PlayMontageClip(UAnimMontage* Montage, float TrackStart, float Rate)
{
	UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
	if (!Anim || !Montage || Montage->SlotAnimTracks.IsEmpty()) return;
	const FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[0];
	if (const FAnimSegment* Segment = Slot.AnimTrack.GetSegmentAtTime(TrackStart))
	{
		Playing = Anim->PlaySlotAnimationAsDynamicMontage(Segment->GetAnimReference(), Slot.SlotName, .15f, .2f, Rate, 1, -1.f,
		    Segment->ConvertTrackPosToAnimPos(TrackStart));
		// Blinks and the arena layout place the boss; the clip must not carry it off its announced spot.
		if (FAnimMontageInstance* Instance = Playing ? Anim->GetActiveInstanceForMontage(Playing) : nullptr)
		{
			Instance->PushDisableRootMotion();
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::TurnToward(const FVector& Location)
{
	const FVector Facing = (Location - Boss->GetActorLocation()).GetSafeNormal2D();
	if (Facing.IsNearlyZero()) return;
	TurnYaw = Facing.Rotation().Yaw;
	bTurning = true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateTurn(float Delta)
{
	// Breath stages aim the body themselves every frame.
	if (!bTurning || Stage == EknightCrystalCollapseStage::BreathReady || Stage == EknightCrystalCollapseStage::Sweep)
	{
		bTurning = false;
		return;
	}
	const float Current = Boss->GetActorRotation().Yaw;
	const float Next = FMath::FixedTurn(Current, TurnYaw, TurnSpeed * Delta);
	Boss->SetActorRotation(FRotator(0.f, Next, 0.f));
	bTurning = !FMath::IsNearlyEqual(FRotator::NormalizeAxis(Next - TurnYaw), 0.f, .5f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::DropCrystal(const FVector& Near, float Delay)
{
	// The first crystal targets the player; the rest scatter close enough that standing still is not safe.
	FVector At = Near;
	if (!FallingCrystals.IsEmpty())
	{
		const FVector Offset = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector() * FMath::FRandRange(300.f, 750.f);
		At += Offset;
	}
	FVector Ground;
	FFallingCrystal& Drop = FallingCrystals.AddDefaulted_GetRef();
	Drop.At = GroundAt(At, Ground) ? Ground : At - FVector::UpVector * 90.f;
	Drop.WarnAt = Delay;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateFallingCrystals(float Delta)
{
	constexpr float Warning = .8f;
	constexpr float FallSeconds = .25f;
	constexpr float FallHeight = 2500.f;
	for (int32 Index = FallingCrystals.Num() - 1; Index >= 0; --Index)
	{
		FFallingCrystal& Drop = FallingCrystals[Index];
		Drop.Age += Delta;
		if (Drop.Age < Drop.WarnAt) continue;
		if (!Drop.bMarked)
		{
			Drop.bMarked = true;
			if (UNiagaraComponent* Mark = SpawnEffect(PillarWarningEffect, Drop.At))
			{
				Mark->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
				Mark->SetDesiredAge(.22f);
				Drop.Mark = Mark;
			}
		}
		const float Impact = Drop.WarnAt + Warning;
		const float Fall = FMath::Clamp((Drop.Age - (Impact - FallSeconds)) / FallSeconds, 0.f, 1.f);
		if (Fall > 0.f && !Drop.Shard.IsValid())
		{
			if (UStaticMesh* Mesh = SpearTipMesh.LoadSynchronous())
			{
				auto* Shard = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
				Shard->SetStaticMesh(Mesh);
				Shard->SetMaterial(0, SpearTipMaterial.LoadSynchronous());
				Shard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Shard->SetCanEverAffectNavigation(false);
				Shard->SetCastShadow(false);
				Shard->RegisterComponent();
				Drop.Shard = Shard;
				PlaySound(SpearFlySound, Drop.At + FVector::UpVector * 1200.f);
			}
		}
		if (UStaticMeshComponent* Shard = Drop.Shard.Get())
		{
			// Point first, straight down onto the mark.
			Shard->SetWorldLocationAndRotation(Drop.At + FVector::UpVector * (FallHeight * (1.f - Fall * Fall)),
			    FRotationMatrix::MakeFromZ(FVector::DownVector).ToQuat());
			Shard->SetWorldScale3D(FVector(1.6f, 1.6f, 3.f));
		}
		if (Drop.Age < Impact) continue;
		StopEffect(Drop.Mark);
		if (UStaticMeshComponent* Shard = Drop.Shard.Get()) Shard->DestroyComponent();
		SpawnEffect(PillarBreakEffect, Drop.At);
		ShakeAt(Drop.At, .6f, 2500.f);
		PlaySound(PillarRiseSound, Drop.At);
		if (APawn* Hero = Target(); Hero && FVector::Dist2D(Hero->GetActorLocation(), Drop.At) <= 280.f &&
		    FMath::Abs(Hero->GetActorLocation().Z - Drop.At.Z) <= 400.f)
		{
			Hit(*Hero, 10.f, false, Drop.At + FVector::UpVector * 200.f);
		}
		FallingCrystals.RemoveAt(Index);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearFallingCrystals()
{
	for (FFallingCrystal& Drop : FallingCrystals)
	{
		StopEffect(Drop.Mark);
		if (UStaticMeshComponent* Shard = Drop.Shard.Get()) Shard->DestroyComponent();
	}
	FallingCrystals.Reset();
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::IsCoveredFrom(const FVector& From, const FVector& At) const
{
	TArray<AknightMonsterCrystal*> Between;
	GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->FindCoveringCrystals(From, At, Between);
	return Between.ContainsByPredicate([this](const AknightMonsterCrystal* Rock)
	{
		return Rock->GetOwner() == Boss.Get() && Rock->IsCover() && Rock->GetCollapseBlocksLeft() > 0;
	});
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::FindExposingBlink(const APawn& Player, FVector& OutDestination, FVector& OutHide) const
{
	const FVector At = Player.GetActorLocation();
	const FVector Previous = (Boss->GetActorLocation() - Layout).GetSafeNormal2D();
	float Best = -MAX_flt;
	FVector BestGround = FVector::ZeroVector;
	bool bNeedsPillar = false;
	for (int32 Step = 0; Step < 18; ++Step)
	{
		const FVector Direction = FRotator(0.f, Step * 20.f, 0.f).Vector();
		for (float Radius : {2600.f, 3200.f})
		{
			FVector Ground;
			if (!BlinkGroundAt(Layout + Direction * Radius, Ground)) continue;
			const float ToPlayer = FVector::Dist2D(Ground, At);
			if (ToPlayer < 1800.f || ToPlayer > 5200.f) continue;
			// Only spots where the player's current cover does not shield them.
			const FVector Eye = Ground + FVector::UpVector * 600.f;
			if (IsCoveredFrom(Eye, At)) continue;
			// The nearest standing pillar that would shield a spot within a short run from here.
			float Run = MAX_flt;
			for (const auto& Weak : Pillars)
			{
				const AknightMonsterCrystal* Rock = Weak.Get();
				if (!Rock || !Rock->IsCover() || Rock->GetCollapseBlocksLeft() <= 0) continue;
				FVector Spot = Rock->GetActorLocation() + (Rock->GetActorLocation() - Ground).GetSafeNormal2D() * 350.f;
				Spot.Z = At.Z;
				const float Distance = FVector::Dist2D(At, Spot);
				if (Distance < 2200.f && IsCoveredFrom(Eye, Spot)) Run = FMath::Min(Run, Distance);
			}
			const float Alignment = FVector::DotProduct((Ground - Layout).GetSafeNormal2D(), Previous);
			const float Score = (Run < MAX_flt ? 2000.f - Run : 0.f) - Alignment * 600.f - FMath::Abs(ToPlayer - 3200.f) * .3f;
			if (Score > Best)
			{
				Best = Score;
				BestGround = Ground;
				bNeedsPillar = Run == MAX_flt;
			}
		}
	}
	if (Best == -MAX_flt) return false;
	OutDestination = BestGround;
	OutHide = FVector::ZeroVector;
	if (bNeedsPillar)
	{
		// Raise new cover about a second's run to the side, with the pillar on the boss's side of the hiding spot.
		const FVector Line = (At - BestGround).GetSafeNormal2D();
		for (float Side : {1.f, -1.f, .6f, -.6f})
		{
			const FVector Spot = At + FVector::CrossProduct(FVector::UpVector, Line) * (900.f * Side);
			FVector Ground;
			if (GroundAt(Spot + (BestGround - Spot).GetSafeNormal2D() * 350.f, Ground) &&
			    !PillarLocations.ContainsByPredicate([&](const FVector& P) { return FVector::Dist2D(P, Ground) < 900.; }))
			{
				OutHide = Ground;
				break;
			}
		}
	}
	return true;
}

namespace
{
FknightThrownRockImpact MakePillarImpact(const UknightGameplayAbility_MonsterRockThrow& Throw, USoundBase* Sound)
{
	FknightThrownRockImpact Impact = Throw.GetRockImpact();
	if (Sound) Impact.EmbedSound = Sound;
	Impact.BodyRadius = 0.f;
	// Wide enough that the pillar landing beside the player must be rolled away from.
	Impact.Radius = 300.f;
	Impact.KnockbackSpeed = 0.f;
	Impact.HitParams = FknightMeleeHitParams();
	Impact.HitParams.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Impact.HitParams.BaseDamage = 12.f;
	Impact.HitParams.MotionValue = Impact.HitParams.PoiseDamage = 0.f;
	Impact.HitParams.bCanBeParried = Impact.HitParams.bParryBuildsPoise = false;
	Impact.HitParams.HitStopDuration = Impact.HitParams.ParryHitStopDuration = 0.f;
	return Impact;
}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AddPillar(const FVector& Ground)
{
	const auto* Throw = RockThrowClass.Get()->GetDefaultObject<UknightGameplayAbility_MonsterRockThrow>();
	FknightThrownRockForm Form = Throw->GetRockForm();
	Form.FormTime = .3f;
	Form.FormCameraShake = nullptr;
	Form.AimCameraShake = nullptr;
	const int32 Quality = EffectsQualityLevel();
	if (Quality < 3)
	{
		const float FormScale = Quality == 2 ? 0.70f : (Quality == 1 ? 0.45f : 0.25f);
		if (Form.SwirlPebbles > 0) Form.SwirlPebbles = FMath::Max(1, FMath::RoundToInt(Form.SwirlPebbles * FormScale));
		if (Form.SwirlDustPuffs > 0) Form.SwirlDustPuffs = FMath::Max(1, FMath::RoundToInt(Form.SwirlDustPuffs * FormScale));
		if (Form.SwirlDustStreaks > 0) Form.SwirlDustStreaks = FMath::Max(1, FMath::RoundToInt(Form.SwirlDustStreaks * FormScale));
		Form.WallTrickleCount = Quality == 2 ? FMath::Min(Form.WallTrickleCount, 2) : 0;
		if (Quality <= 1)
		{
			Form.SwirlLiftEffect = nullptr;
			Form.AimDebrisEffect = nullptr;
			Form.WallDustEffect = nullptr;
			Form.SwirlWarpMaterial = nullptr;
		}
		if (Quality == 0)
		{
			Form.CoreLightIntensity *= 0.6f;
		}
	}
	FActorSpawnParameters Params;
	Params.Owner = Boss.Get();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Air = Boss->GetActorLocation() + (Ground - Boss->GetActorLocation()).GetSafeNormal2D() * 850.f + FVector::UpVector * 1000.f;
	auto* Rock = GetWorld()->SpawnActor<AknightMonsterCrystal>(PillarClass.Get(), Air, (Ground - Air).GetSafeNormal2D().Rotation(), Params);
	if (!Rock) return;
	FVector Start, Land;
	if (!Rock->PredictThrowLanding(Ground, Throw->GetRockImpact(), Start, Land) || !Ground.Equals(Land, 40.f))
	{
		Rock->Destroy();
		return;
	}
	Rock->BeginForm(Air, nullptr, ImpactAt + 2.f, Form);
	Pillars.Add(Rock);
	PillarLocations.Add(Ground);
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse: new cover pillar at %s"), *Ground.ToCompactString());
	FNewPillar& Pending = NewPillars.AddDefaulted_GetRef();
	Pending.Rock = Rock;
	Pending.Land = Ground;
	if (UNiagaraComponent* Mark = SpawnEffect(PillarWarningEffect, Ground))
	{
		Mark->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Mark->SetDesiredAge(.22f);
		Pending.Mark = Mark;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateNewPillars(float Delta)
{
	for (int32 Index = NewPillars.Num() - 1; Index >= 0; --Index)
	{
		FNewPillar& Pending = NewPillars[Index];
		Pending.Age += Delta;
		AknightMonsterCrystal* Rock = Pending.Rock.Get();
		if (!Rock)
		{
			StopEffect(Pending.Mark);
			NewPillars.RemoveAt(Index);
			continue;
		}
		if (!Pending.bLaunched && Pending.Age >= LaunchAt)
		{
			Pending.bLaunched = true;
			const auto* Throw = RockThrowClass.Get()->GetDefaultObject<UknightGameplayAbility_MonsterRockThrow>();
			if (!Rock->LaunchCollapsePillar(Pending.Land, MakePillarImpact(*Throw, PillarRiseSound.Get())))
			{
				Rock->Destroy();
				StopEffect(Pending.Mark);
				NewPillars.RemoveAt(Index);
				continue;
			}
		}
		if (!Pending.bLaunched) continue;
		const float Alpha = FMath::Clamp((Pending.Age - LaunchAt) / (ImpactAt - LaunchAt), 0.f, 1.f);
		Rock->AdvanceCollapsePillar(Alpha);
		if (Alpha >= 1.f)
		{
			StopEffect(Pending.Mark);
			ShakeAt(Pending.Land, .5f, 3000.f);
			NewPillars.RemoveAt(Index);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LeaveGroundFire(float FromAngle, float ToAngle)
{
	// Burn a ragged band through the player's own distance from the boss, so after the sweep they cannot run
	// sideways along it; only the shade behind a pillar stays clear. A ring at fixed radii missed them entirely.
	const APawn* const Hero = Target();
	if (!Hero) return;
	const FVector Feet = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const FVector Mouth = Boss->GetMesh()->GetSocketLocation(BreathSocket);
	const float Band = FVector::Dist2D(Hero->GetActorLocation(), Feet);
	if (Band < 900.f) return;
	const float Middle = AimYaw + (FromAngle + ToAngle) * .5f;
	const auto Place = [&](float Radius, float Yaw)
	{
		const FVector Direction = FRotator(0.f, Yaw, 0.f).Vector();
		AknightMonsterCrystal* Rock = nullptr;
		if (Radius < 700.f || Radius > FVector::Dist2D(Feet, FinalBreathEnd(Feet, Direction, Rock)) - 100.f) return;
		FVector Ground;
		if (!GroundAt(Feet + Direction * Radius, Ground) || IsCoveredFrom(Mouth, Ground + FVector::UpVector * 100.f)) return;
		FGroundFire& Fire = GroundFires.AddDefaulted_GetRef();
		const float Size = FMath::FRandRange(.8f, 1.35f);
		Fire.At = Ground;
		Fire.Radius = 260.f * Size;
		Fire.Effect = SpawnEffect(GroundFireEffect, Ground, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
		if (UNiagaraComponent* const Effect = Fire.Effect.Get()) Effect->SetWorldScale3D(FVector(GroundFireEffect.Scale * Size));
	};
	for (int32 Index = 0; Index < 3; ++Index)
	{
		// Leave the odd gap so the band never reads as a drawn line.
		if (FMath::FRand() < .15f) continue;
		Place(Band + FMath::FRandRange(-550.f, 550.f), Middle + FMath::FRandRange(-5.f, 5.f));
	}
	// Ragged edges: now and then a patch just outside the band.
	if (FMath::FRand() < .3f)
	{
		Place(Band + (FMath::RandBool() ? 1.f : -1.f) * FMath::FRandRange(700.f, 1000.f), Middle + FMath::FRandRange(-5.f, 5.f));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateGroundFire(float Delta)
{
	constexpr float FireSeconds = 4.f;
	constexpr float FireFadeGraceSeconds = 1.5f;
	GroundFireCooldown = FMath::Max(GroundFireCooldown - Delta, 0.f);
	APawn* Hero = Target();
	bool bBurning = false;
	for (int32 Index = GroundFires.Num() - 1; Index >= 0; --Index)
	{
		FGroundFire& Fire = GroundFires[Index];
		Fire.Age += Delta;
		if (Fire.Age >= FireSeconds + FireFadeGraceSeconds || !Fire.Effect.IsValid())
		{
			StopEffect(Fire.Effect);
			GroundFires.RemoveAt(Index);
			continue;
		}
		if (Fire.Age >= FireSeconds)
		{
			if (!Fire.bDeactivated)
			{
				Fire.bDeactivated = true;
				if (UNiagaraComponent* Effect = Fire.Effect.Get()) Effect->Deactivate();
			}
			continue;
		}
		bBurning |= Hero && FVector::Dist2D(Hero->GetActorLocation(), Fire.At) <= Fire.Radius &&
			FMath::Abs(Hero->GetActorLocation().Z - Fire.At.Z) <= 300.f && !IsCoveredFrom(Fire.At, Hero->GetActorLocation());
	}
	if (bBurning && GroundFireCooldown <= 0.f)
	{
		GroundFireCooldown = .7f;
		// A burn (periodic effect) instead of a hit: standing in the embers hurts but never staggers, so the
		// player can still roll out of the next pass.
		UAbilitySystemComponent* const Source = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Boss.Get());
		UAbilitySystemComponent* const Victim = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Hero);
		if (Source && Victim)
		{
			const FGameplayEffectSpecHandle Burn = Source->MakeOutgoingSpec(UknightGameplayEffect_Burn::StaticClass(), 1.f, Source->MakeEffectContext());
			if (Burn.IsValid()) Source->ApplyGameplayEffectSpecToTarget(*Burn.Data.Get(), Victim);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearGroundFire()
{
	for (FGroundFire& Fire : GroundFires)
	{
		StopEffect(Fire.Effect);
	}
	GroundFires.Reset();
	GroundFireCooldown = 0.f;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ShowBreathPath()
{
	ClearBreathPath(0.f);
	UMaterialInterface* const Material = BreathPathDecal.LoadSynchronous();
	if (!bShowBreathPath || !Material || GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	const float Windup = SweepWindupSeconds(SweepNumber);
	const FVector Feet = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const FVector Mouth = Boss->GetMesh()->GetSocketLocation(BreathSocket);
	const auto Mark = [&](const FVector& At, float Yaw, float Appear, float Length)
	{
		FVector Ground;
		if (!GroundAt(At, Ground)) return;
		// Pitch -90 projects downward; local Z then runs along Yaw and local Y across it.
		UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Material, FVector(260.f, 150.f, Length),
			Ground, FRotator(-90.f, Yaw, 0.f), 0.f);
		if (!Decal) return;
		Decal->SetFadeIn(Appear, .18f);
		BreathPathDecals.Add(Decal);
	};
	// The reach in a direction ends at the first cover pillar, so the marks leave a gap in the shade behind it.
	const auto ReachAlong = [&](const FVector& Direction)
	{
		AknightMonsterCrystal* Rock = nullptr;
		return float(FVector::Dist2D(Mouth, FinalBreathEnd(Mouth, Direction, Rock)));
	};
	const APawn* const Tracked = TrackedBreathTarget.Get();
	const float FirstYaw = Tracked ? (Tracked->GetActorLocation() - Feet).Rotation().Yaw : AimYaw - HalfSweep;
	// 1. A burning line runs out along the first lane early in the inhale.
	const FVector First = FRotator(0.f, FirstYaw, 0.f).Vector();
	const float FirstReach = FMath::Min(ReachAlong(First), 4200.f);
	int32 Index = 0;
	for (float Along = 650.f; Along <= FirstReach - 150.f; Along += 520.f, ++Index)
	{
		Mark(Feet + First * Along, FirstYaw, .25f + .07f * Index, 280.f);
	}
	// The fan of marks toward the far lane read as a dotted circle on the ground; only the first lane stays.
	if (Tracked || !bShowBreathFan) return;
	// 2. Then the fan fills toward the far lane over the rest of the inhale, showing which way the flame will sweep.
	constexpr float ArcRadius = 2300.f;
	constexpr int32 ArcMarks = 20;
	const float FillStart = .75f;
	const float FillEnd = FMath::Max(Windup - .25f, FillStart + .4f);
	for (int32 I = 1; I <= ArcMarks; ++I)
	{
		const float Alpha = float(I) / ArcMarks;
		const float Yaw = AimYaw - HalfSweep + 2.f * HalfSweep * Alpha;
		const FVector Direction = FRotator(0.f, Yaw, 0.f).Vector();
		if (ReachAlong(Direction) < ArcRadius) continue;
		Mark(Feet + Direction * ArcRadius, Yaw + 90.f, FMath::Lerp(FillStart, FillEnd, Alpha), 200.f);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LeaveScorch(float Yaw, float Reach)
{
	UMaterialInterface* const Material = BreathPathDecal.LoadSynchronous();
	if (!Material || GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	ScorchDecals.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Old) { return !Old.IsValid(); });
	const FVector Feet = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const FVector Direction = FRotator(0.f, Yaw, 0.f).Vector();
	for (float Along = 700.f; Along <= Reach - 150.f; Along += 650.f)
	{
		FVector Ground;
		if (!GroundAt(Feet + Direction * Along, Ground)) continue;
		// Wider further out, as the flame fans when it hits the ground.
		const float Width = FMath::Lerp(160.f, 300.f, FMath::Clamp(Along / 6000.f, 0.f, 1.f));
		UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Material, FVector(300.f, Width, 380.f), Ground,
			FRotator(-90.f, Yaw + FMath::FRandRange(-12.f, 12.f), 0.f), 0.f);
		if (!Decal) continue;
		Decal->SetFadeIn(0.f, .1f);
		Decal->SetFadeOut(2.5f, 1.5f, true);
		ScorchDecals.Add(Decal);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearScorch()
{
	for (const TWeakObjectPtr<UDecalComponent>& Weak : ScorchDecals)
	{
		if (UDecalComponent* const Decal = Weak.Get()) Decal->DestroyComponent();
	}
	ScorchDecals.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearBreathPath(float FadeSeconds)
{
	for (const TWeakObjectPtr<UDecalComponent>& Weak : BreathPathDecals)
	{
		if (UDecalComponent* const Decal = Weak.Get())
		{
			if (FadeSeconds > 0.f) Decal->SetFadeOut(0.f, FadeSeconds, false);
			else Decal->DestroyComponent();
		}
	}
	BreathPathDecals.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopBreathWarning()
{
	if (!BreathWarningId) return;
	if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>()) Warnings->Stop(BreathWarningId);
	BreathWarningId = 0;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FeelCoverBlock(const AknightMonsterCrystal& Rock, const APawn& Hero)
{
	// Once per sweep (and at most every 0.35 s while a tracked flame stays on the pillar): the player should feel
	// the pillar take the hit for them.
	if (CoverFelt.Contains(&Hero) && CoverFeltCooldown > 0.f) return;
	CoverFelt.Add(&Hero);
	CoverFeltCooldown = .35f;
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse breath %d: %s shielded %s"), SweepNumber, *Rock.GetName(), *Hero.GetName());
	ShakeAt(Hero.GetActorLocation(), .3f, 1000.f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FeelBreathHit(const APawn& Hero)
{
	// Unmistakably different from a block: a hard jolt and the screen edge catching fire.
	ShakeAt(Hero.GetActorLocation(), 1.f, 1000.f);
	BurnEdgeLeft = .9f;
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse breath %d: burned %s"), SweepNumber, *Hero.GetName());
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartSpearPulse(float Rise)
{
	if (GetWorld()->GetNetMode() == NM_DedicatedServer || !Boss.IsValid()) return;
	if (!SpearPulse)
	{
		// Unbound and owned by the ability, so it works in any arena without placing a volume in the level.
		SpearPulse = NewObject<UPostProcessComponent>(Boss.Get(), NAME_None, RF_Transient);
		SpearPulse->bUnbound = true;
		SpearPulse->Priority = 50.f;
		SpearPulse->BlendWeight = 0.f;
		FPostProcessSettings& Look = SpearPulse->Settings;
		Look.bOverride_SceneFringeIntensity = true;
		Look.SceneFringeIntensity = 2.f;
		Look.bOverride_VignetteIntensity = true;
		Look.VignetteIntensity = .55f;
		Look.bOverride_ColorSaturation = true;
		Look.ColorSaturation = FVector4(.75f, .75f, .75f, 1.f);
		Look.bOverride_ColorGain = true;
		Look.ColorGain = FVector4(1.04f, .93f, 1.05f, 1.f);
		Look.bOverride_MotionBlurAmount = true;
		Look.MotionBlurAmount = .4f;
		SpearPulse->RegisterComponent();
	}
	SpearPulseAge = 0.f;
	SpearPulseRise = FMath::Max(Rise, .1f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpearPulse(float Delta)
{
	if (!SpearPulse || SpearPulseAge < 0.f) return;
	constexpr float FallSeconds = .3f;
	SpearPulseAge += Delta;
	// Tighten through the spit, peak on the launch, then let go quickly.
	float Weight;
	if (SpearPulseAge < SpearPulseRise)
	{
		Weight = .3f * FMath::Square(SpearPulseAge / SpearPulseRise);
	}
	else
	{
		const float Fall = (SpearPulseAge - SpearPulseRise) / FallSeconds;
		Weight = .65f * (Fall < .1f ? 1.f : FMath::Square(1.f - FMath::Min(Fall, 1.f)));
		if (Fall >= 1.f) SpearPulseAge = -1.f;
	}
	SpearPulse->BlendWeight = Weight;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopSpearPulse()
{
	if (SpearPulse) SpearPulse->DestroyComponent();
	SpearPulse = nullptr;
	SpearPulseAge = -1.f;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BeginStorm()
{
	EndStorm();
	if (GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	WindYaw = FMath::FRandRange(0.f, 360.f);
	StormLevel = 0.f;
	StormApplied = -1.f;
	if (UClass* const Class = StormClass.LoadSynchronous())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Storm = GetWorld()->SpawnActor<AActor>(Class, FTransform(Layout + FVector::UpVector * 600.f), Params);
	}
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse storm: %s"), *GetNameSafe(Storm));
	if (AKnightSandstorm* const Sand = Cast<AKnightSandstorm>(Storm))
	{
		// Dust only: the arena already has its own darkened fog, so no fog is handed to the storm.
		Sand->FogTint = StormDustTint;
		Sand->CoverageExtent = FVector(6000.f, 6000.f, 1500.f);
		Sand->DustSize = 1.8f;
		Sand->DustAmount = 1.4f;
		Sand->GustStrength = .6f;
		Sand->Intensity = 0.f;
		Sand->ApplySettings();
	}
	if (USoundBase* const Sound = StormSound.LoadSynchronous())
	{
		StormAudio = UGameplayStatics::SpawnSound2D(this, Sound, 0.f, 1.f, 0.f, nullptr, false, false);
	}
}

float UknightGameplayAbility_HeukgwanCrystalCollapse::StormTarget() const
{
	switch (Stage)
	{
	case EknightCrystalCollapseStage::Overload:
	case EknightCrystalCollapseStage::BlastWarning:
		return 1.4f;
	case EknightCrystalCollapseStage::Blast:
	case EknightCrystalCollapseStage::Collapse:
	case EknightCrystalCollapseStage::Inactive:
		return 0.f;
	default:
		// Act 1 a light wind; each pressure cycle stronger.
		return SweepNumber >= FirstCycleSweep ? .75f + .15f * (SweepNumber - FirstCycleSweep) : .45f;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateStorm(float Delta)
{
	if (!Storm && Pebbles.IsEmpty()) return;
	const float Goal = StormTarget();
	// Builds up slowly, dies fast when the blast clears the air.
	StormLevel = FMath::FInterpConstantTo(StormLevel, Goal, Delta, Goal > StormLevel ? .35f : 1.2f);
	// The wind keeps turning, so the dust swirls around the arena instead of blowing one way.
	WindYaw += Delta * (10.f + 14.f * StormLevel);
	const FVector Wind = FRotator(0.f, WindYaw, 0.f).Vector();
	if (AKnightSandstorm* const Sand = Cast<AKnightSandstorm>(Storm))
	{
		if (FMath::Abs(StormLevel - StormApplied) > .04f || FMath::Abs(FMath::FindDeltaAngleDegrees(Sand->WindDirection.Rotation().Yaw, WindYaw)) > 6.f)
		{
			Sand->Intensity = FMath::Min(StormLevel, 2.f);
			Sand->WindDirection = Wind;
			Sand->WindSpeed = 450.f + 550.f * StormLevel;
			Sand->ApplySettings();
			StormApplied = StormLevel;
			UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse storm level %.2f, %d pebbles, dust %s"), StormLevel, Pebbles.Num(),
				Sand->GetDustComponent() && Sand->GetDustComponent()->IsActive() ? TEXT("on") : TEXT("off"));
		}
	}
	if (UAudioComponent* const Audio = StormAudio.Get()) Audio->SetVolumeMultiplier(.9f * StormLevel);
	// Small rock chips ride the wind past the player.
	const APawn* const Hero = Target();
	const int32 Quality = EffectsQualityLevel();
	const float PebbleScale = Quality == 0 ? 0.20f : (Quality == 1 ? 0.35f : (Quality == 2 ? 0.65f : 1.f));
	const int32 EffectiveMaxPebbles = FMath::Max(4, FMath::RoundToInt(MaxPebbles * PebbleScale));
	const int32 Wanted = Hero ? FMath::RoundToInt(EffectiveMaxPebbles * FMath::Clamp(StormLevel / 1.4f, 0.f, 1.f)) : 0;
	while (Pebbles.Num() < Wanted && !RockWaveMeshes.IsEmpty())
	{
		FPebble& Pebble = Pebbles.AddDefaulted_GetRef();
		LaunchPebble(Pebble, Hero->GetActorLocation(), Wind);
		Pebble.Age = FMath::FRandRange(0.f, Pebble.Life);
	}
	for (int32 Index = Pebbles.Num() - 1; Index >= 0; --Index)
	{
		FPebble& Pebble = Pebbles[Index];
		UStaticMeshComponent* const Mesh = Pebble.Mesh.Get();
		Pebble.Age += Delta;
		if (!Mesh || Pebble.Age >= Pebble.Life)
		{
			if (Index >= Wanted || !Hero)
			{
				if (Mesh) Mesh->DestroyComponent();
				Pebbles.RemoveAtSwap(Index);
				continue;
			}
			LaunchPebble(Pebble, Hero->GetActorLocation(), Wind);
			continue;
		}
		Pebble.Velocity += (Wind * 900.f * StormLevel + FVector(0.f, 0.f, -250.f)) * Delta;
		Pebble.Position += Pebble.Velocity * Delta;
		Pebble.Angle += Pebble.Spin * Delta;
		Mesh->SetWorldLocationAndRotation(Pebble.Position, FQuat(Pebble.SpinAxis, Pebble.Angle));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LaunchPebble(FPebble& Pebble, const FVector& Around, const FVector& Wind)
{
	UStaticMesh* const Mesh = RockWaveMeshes[FMath::RandRange(0, RockWaveMeshes.Num() - 1)].LoadSynchronous();
	if (!Mesh || !Boss.IsValid()) return;
	UStaticMeshComponent* Component = Pebble.Mesh.Get();
	if (!Component)
	{
		Component = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Component->SetAbsolute(true, true, true);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCastShadow(false);
		Component->RegisterComponent();
		Pebble.Mesh = Component;
	}
	Component->SetStaticMesh(Mesh);
	const float Size = FMath::FRandRange(15.f, 45.f);
	Component->SetWorldScale3D(FVector(Size / FMath::Max(2.f * float(Mesh->GetBoundingBox().GetExtent().GetMax()), 1.f)));
	// Start upwind and to the side so the chip crosses the view rather than appearing on top of the player.
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Wind);
	Pebble.Position = Around - Wind * FMath::FRandRange(1200.f, 2400.f) + Across * FMath::FRandRange(-1800.f, 1800.f) +
		FVector::UpVector * FMath::FRandRange(60.f, 600.f);
	Pebble.Velocity = Wind * FMath::FRandRange(900.f, 1600.f) * (.6f + .4f * StormLevel) + FVector(0.f, 0.f, FMath::FRandRange(-80.f, 260.f));
	Pebble.SpinAxis = FMath::VRand();
	Pebble.Spin = FMath::FRandRange(6.f, 16.f);
	Pebble.Angle = 0.f;
	Pebble.Age = 0.f;
	Pebble.Life = FMath::FRandRange(1.6f, 2.6f);
	Component->SetWorldLocation(Pebble.Position);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EndStorm()
{
	if (Storm)
	{
		if (AKnightSandstorm* const Sand = Cast<AKnightSandstorm>(Storm)) Sand->SetSandstormEnabled(false);
		Storm->Destroy();
		Storm = nullptr;
	}
	if (UAudioComponent* const Audio = StormAudio.Get()) Audio->FadeOut(.8f, 0.f);
	StormAudio.Reset();
	for (FPebble& Pebble : Pebbles)
	{
		if (UStaticMeshComponent* const Mesh = Pebble.Mesh.Get()) Mesh->DestroyComponent();
	}
	Pebbles.Reset();
	StormLevel = 0.f;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartSpikeRing(float Speed)
{
	FSpikeRing& Ring = SpikeRings.AddDefaulted_GetRef();
	Ring.Center = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	Ring.Speed = Speed;
	SpawnEffect(PillarBreakEffect, Ring.Center);
	PlaySound(PillarRiseSound, Ring.Center);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpikeRings(float Delta)
{
	if (SpikeRings.IsEmpty()) return;
	CSV_SCOPED_TIMING_STAT_GLOBAL(HeukgwanGroundWave);
	const bool bHasRocks = !RockWaveMeshes.IsEmpty();
	APawn* Hero = Target();
	// Keep the tallest outcrops and dust clear of the view between the camera and the player.
	const APlayerController* PC = Hero ? Cast<APlayerController>(Hero->GetController()) : nullptr;
	const bool bHasCamera = Hero && PC && PC->PlayerCameraManager;
	const FVector Camera = bHasCamera ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	const auto BlocksView = [&](const FVector& Point)
	{
		if (!bHasCamera) return false;
		const FVector Flat(Point.X, Point.Y, 0.);
		return FVector::Dist2D(Point, Camera) < 500. ||
			FMath::PointDistToSegment(Flat, FVector(Hero->GetActorLocation().X, Hero->GetActorLocation().Y, 0.), FVector(Camera.X, Camera.Y, 0.)) < 300.;
	};
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpikeRing), false, Boss.Get());
	if (Hero) Query.AddIgnoredActor(Hero);
	for (int32 RingIndex = SpikeRings.Num() - 1; RingIndex >= 0; --RingIndex)
	{
		FSpikeRing& Ring = SpikeRings[RingIndex];
		const float PreviousBack = Ring.Age * Ring.Speed - RingWidth;
		Ring.Age += Delta;
		Ring.Radius = FMath::Min(Ring.Age * Ring.Speed, RingMaxRadius);
		// Pillars do not stop the rings: the front has to be rolled through.
		if (!Ring.bHit && Hero)
		{
			const float Distance = FVector::Dist2D(Hero->GetActorLocation(), Ring.Center);
			const float Reach = Hero->GetSimpleCollisionRadius();
			if (PreviousBack <= Distance + Reach && Ring.Radius >= Distance - Reach && FMath::Abs(Hero->GetActorLocation().Z - Ring.Center.Z) <= 400.f)
			{
				// A roll anywhere in the visible band clears this wave. Resolve a missed roll at its back edge.
				const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Hero);
				if (Ring.Age * Ring.Speed - RingWidth >= Distance - Reach || (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable)))
				{
					Ring.bHit = true;
					const EknightHitOutcome Outcome = Hit(*Hero, RingDamage, false, Ring.Center);
					if (Outcome == EknightHitOutcome::Hit)
					{
						ShakeAt(Hero->GetActorLocation(), .5f);
					}
					else if (Outcome == EknightHitOutcome::Evaded && ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Rolling))
					{
						PendingRoll = Hero;
					}
				}
			}
		}
		// Raise a band of rock along the front; each piece bursts up and crumbles at once so it never blocks the run to cover.
		while (bHasRocks && Ring.SpawnedRadius < Ring.Radius)
		{
			const float RowStart = Ring.SpawnedRadius;
			Ring.SpawnedRadius += SpikeStep;
			const FVector Toward = Hero ? (Hero->GetActorLocation() - Ring.Center).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector) : FVector::ForwardVector;
			if (Hero)
			{
				// The crack runs toward the player: the nearest point of the front carries the sound.
				if (UAudioComponent* Crack = PlaySound(SpikeCrackSound, Ring.Center + Toward * Ring.Radius))
				{
					Crack->SetPitchMultiplier(FMath::FRandRange(.75f, .95f));
				}
			}
			const int32 Quality = EffectsQualityLevel();
			const float EffectiveRockSpacing = Quality <= 1 ? 440.f : (Quality == 2 ? 410.f : RockSpacing);
			const int32 MinRocks = Quality <= 1 ? 10 : (Quality == 2 ? 11 : 12);
			const int32 MaxRocks = Quality <= 1 ? 18 : (Quality == 2 ? 20 : RockMaxPerStep);
			const int32 Count = FMath::Clamp(FMath::RoundToInt(2.f * PI * Ring.SpawnedRadius / EffectiveRockSpacing), MinRocks, MaxRocks);
			const int32 StepIndex = FMath::Max(0, FMath::RoundToInt(Ring.SpawnedRadius / SpikeStep));
			const bool bSpawnDustStep = Quality >= 2 || (StepIndex % 2 == 0);
			const int32 DustStride = Quality >= 3 ? 6 : (Quality == 0 ? 10 : 8);
			const float DustScale = Quality >= 3 ? 1.25f : (Quality == 0 ? 0.90f : 1.15f);
			const bool bSpawnDebrisStep = Quality == 0 ? false : (Quality >= 2 ? (StepIndex % 2 == 0) : (StepIndex % 3 == 0));
			const int32 DebrisStride = Quality >= 3 ? 12 : 14;
			const float Offset = FMath::FRandRange(0.f, 360.f / Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FVector Direction = FRotator(0.f, Offset + Index * 360.f / Count, 0.f).Vector();
				const float Radius = RowStart + FMath::FRandRange(0.f, SpikeStep);
				if (Radius > RingMaxRadius) continue;
				const FVector Probe = Ring.Center + Direction * Radius;
				FHitResult Ground;
				if (!GetWorld()->LineTraceSingleByObjectType(Ground, Probe + FVector::UpVector * 600.f, Probe - FVector::UpVector * 1500.f,
				        FCollisionObjectQueryParams(ECC_WorldStatic), Query) || Ground.ImpactNormal.Z < .6f)
				{
					continue;
				}
				UStaticMesh* const Mesh = RockWaveMeshes[FMath::RandRange(0, RockWaveMeshes.Num() - 1)].LoadSynchronous();
				UStaticMeshComponent* const Rock = Mesh ? AcquireRock(Mesh) : nullptr;
				if (!Rock) continue;
				FSpike& Piece = Ring.Spikes.AddDefaulted_GetRef();
				Piece.Mesh = Rock;
				Piece.Axis = (FVector::UpVector + Direction * FMath::FRandRange(.22f, .52f)).GetSafeNormal();
				Piece.Tangent = FVector::CrossProduct(Direction, FVector::UpVector).GetSafeNormal();
				Piece.Rotation = FQuat(Piece.Axis, FMath::FRandRange(0.f, 2.f * PI)) * FRotationMatrix::MakeFromZ(Piece.Axis).ToQuat();
				const FBox Bounds = Mesh->GetBoundingBox();
				const FVector Extent = Bounds.GetExtent();
				// Stand each chunk on its longest axis so slabs rise as jagged blades instead of lying flat.
				FQuat Stand = FQuat::Identity;
				float Long = float(Extent.Z);
				if (Extent.X >= Extent.Y && Extent.X > Extent.Z)
				{
					Stand = FQuat(FVector::YAxisVector, -HALF_PI);
					Long = float(Extent.X);
				}
				else if (Extent.Y > Extent.Z)
				{
					Stand = FQuat(FVector::XAxisVector, HALF_PI);
					Long = float(Extent.Y);
				}
				Piece.Rotation = Piece.Rotation * Stand;
				const float Height = BlocksView(Probe) ? FMath::FRandRange(45.f, 75.f) : FMath::FRandRange(145.f, 250.f);
				Piece.Scale = Height / FMath::Max(2.f * Long, 1.f);
				Piece.Height = 2.f * Long * Piece.Scale;
				Piece.LocalCenter = Bounds.GetCenter();
				Piece.Base = Ground.ImpactPoint;
				Piece.SpawnRadius = Radius;
				Rock->SetWorldScale3D(FVector(Piece.Scale));
				if (Index == 0)
				{
					UE_LOG(LogknightAI, Verbose, TEXT("Rock wave r=%.0f: %s extent %s scale %.2f height %.0f"), Ring.SpawnedRadius, *Mesh->GetName(),
						*Extent.ToCompactString(), Piece.Scale, Piece.Height);
				}
				// A curtain of dust rises behind the front.
				if (!BlocksView(Probe))
				{
					const FVector PassedGround = Ground.ImpactPoint - Direction * (Radius - RowStart);
					if (bSpawnDustStep && (Index % DustStride == 0)) SpawnLoose(RockWaveDustEffect, PassedGround, DustScale);
					if (bSpawnDebrisStep && (Index % DebrisStride == 0)) SpawnLoose(RockWaveDebrisEffect, PassedGround, 1.f);
				}
			}
		}
		for (int32 Index = Ring.Spikes.Num() - 1; Index >= 0; --Index)
		{
			FSpike& Piece = Ring.Spikes[Index];
			UStaticMeshComponent* Component = Piece.Mesh.Get();
			const float Progress = (Ring.Speed * Ring.Age - Piece.SpawnRadius) / RingWidth;
			if (!Component || Progress >= 1.f)
			{
				ReleaseRock(Component);
				Ring.Spikes.RemoveAtSwap(Index);
				continue;
			}
			// Each slab pitches out of its own socket. All exposed stone sinks below grade by the trailing edge.
			const float Lift = FMath::SmoothStep(0.f, .34f, Progress) * (1.f - FMath::SmoothStep(.42f, 1.f, Progress));
			const FQuat Fall(Piece.Tangent, FMath::DegreesToRadians(25.f) * Lift);
			const FQuat Rotation = Fall * Piece.Rotation;
			const FVector Middle = Piece.Base + FVector::UpVector * ((Lift - .66f) * Piece.Height);
			Component->SetWorldLocationAndRotation(Middle - Rotation.RotateVector(Piece.LocalCenter * Piece.Scale), Rotation);
		}
		UpdateShockWall(Ring);
		if (Ring.Age * Ring.Speed >= RingMaxRadius + RingWidth && Ring.Spikes.IsEmpty())
		{
			if (UProceduralMeshComponent* const Wall = Ring.Wall.Get()) Wall->DestroyComponent();
			SpikeRings.RemoveAt(RingIndex);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateShockWall(FSpikeRing& Ring) const
{
	CSV_SCOPED_TIMING_STAT_GLOBAL(HeukgwanGroundWaveSurface);
	// Fixed beds of fractured slabs. The material lifts them when the damage front reaches their world radius.
	constexpr int32 Segments = 128;
	constexpr float BedDepth = 110.f;
	constexpr int32 BedRows = 4;
	static_assert((BedRows - 2) * BedDepth >= RingWidth);
	UProceduralMeshComponent* Mesh = Ring.Wall.Get();
	const bool bCreate = !Mesh;
	if (bCreate)
	{
		if (!Boss.IsValid() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;
		Mesh = NewObject<UProceduralMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->RegisterComponent();
		Mesh->SetWorldLocationAndRotation(Ring.Center + FVector(0.f, 0.f, 5.f), FRotator::ZeroRotator);
		Mesh->SetMaterial(0, ShockWallMaterial.LoadSynchronous());
		Mesh->SetCustomPrimitiveDataFloat(1, RingWidth);
		Ring.Wall = Mesh;
	}
	const float Front = Ring.Age * Ring.Speed;
	Mesh->SetCustomPrimitiveDataFloat(0, Front);
	const int32 ActiveRow = FMath::FloorToInt(Front / BedDepth) + 1;
	const auto RowInSlot = [ActiveRow](int32 Slot) { return ActiveRow - ((ActiveRow - Slot + BedRows) % BedRows); };
	constexpr float BedJitter = .13f;
	const auto IsExposed = [Front](int32 Row)
	{
		const float Middle = (Row + .5f) * BedDepth;
		return Row >= 0 && Middle - BedJitter * BedDepth <= RingMaxRadius &&
			Front >= Middle - BedJitter * BedDepth && Front <= Middle + BedJitter * BedDepth + RingWidth;
	};
	// Buried rows are still in the reuse pool, but contribute no visible surface.
	for (int32 Slot = 0; Slot < Mesh->GetNumSections(); ++Slot)
	{
		const bool bVisible = IsExposed(RowInSlot(Slot));
		if (Mesh->IsMeshSectionVisible(Slot) != bVisible) Mesh->SetMeshSectionVisible(Slot, bVisible);
	}
	if (ActiveRow == Ring.BedRow) return;
	const int32 PreviousRow = Ring.BedRow;
	Ring.BedRow = ActiveRow;
	// Sample the floor in radial bands rather than tracing every vertex every update.
	constexpr int32 FloorSpokes = 32;
	constexpr float FloorStep = 500.f;
	const int32 Band = FMath::FloorToInt(Ring.Radius / FloorStep);
	if (Band != Ring.FloorBand)
	{
		const auto SampleFloor = [&](int32 Row, TArray<float>& Heights)
		{
			Heights.SetNumUninitialized(FloorSpokes);
			FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseBedrockFloor), false, Boss.Get());
			for (int32 I = 0; I < (Row == 0 ? 1 : FloorSpokes); ++I)
			{
				const float Angle = 2.f * PI * I / FloorSpokes;
				const FVector Ground = Ring.Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * (Row * FloorStep);
				FHitResult HitFloor;
				Heights[I] = GetWorld()->LineTraceSingleByObjectType(HitFloor, Ground + FVector::UpVector * 240.f,
					Ground - FVector::UpVector * 500.f, FCollisionObjectQueryParams(ECC_WorldStatic), Query) && HitFloor.ImpactNormal.Z > .65f
					? float(HitFloor.ImpactPoint.Z - Ring.Center.Z) : 0.f;
			}
			if (Row == 0)
			{
				const float CenterHeight = Heights[0];
				Heights.Init(CenterHeight, FloorSpokes);
			}
		};
		if (Ring.FloorBand != INDEX_NONE && Band == Ring.FloorBand + 1) Swap(Ring.InnerFloor, Ring.OuterFloor);
		else SampleFloor(Band, Ring.InnerFloor);
		SampleFloor(Band + 1, Ring.OuterFloor);
		Ring.FloorBand = Band;
	}
	const APawn* Hero = Target();
	const FVector HeroLocal = Hero ? Hero->GetActorLocation() - Ring.Center : FVector::ZeroVector;
	constexpr int32 Corners = 5;
	constexpr int32 Sides = Corners + 1; // Split one broken corner into a narrow sixth face.
	const FVector2D Outline[Corners] = {{-.48, -.31}, {.05, -.48}, {.49, -.30}, {.40, .47}, {-.38, .46}};
	TArray<FVector> Vertices, Normals;
	TArray<FVector2D> UV, Heave;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;
	const int32 VertexCount = Segments * (Sides * 9 + 3 * 8);
	Vertices.Reserve(VertexCount); Normals.Reserve(VertexCount);
	UV.Reserve(VertexCount); Heave.Reserve(VertexCount);
	Colors.Reserve(VertexCount); Tangents.Reserve(VertexCount);
	for (int32 Slot = 0; Slot < BedRows; ++Slot)
	{
		// Recycle the expired slot; the remaining slabs keep their indices and world positions.
		const int32 Row = RowInSlot(Slot);
		if (Row < 0 || (Row + .5f - BedJitter) * BedDepth > RingMaxRadius) continue;
		const bool bNewSection = Mesh->GetProcMeshSection(Slot) == nullptr;
		if (!bNewSection && Row <= PreviousRow) continue;
		Vertices.Reset(); Normals.Reset(); UV.Reset(); Heave.Reset();
		Colors.Reset(); Tangents.Reset(); Triangles.Reset();
		const float R = FMath::Max(0.f, (Row + .5f) * BedDepth);
		for (int32 I = 0; I < Segments; ++I)
		{
			FRandomStream Seed(Row * Segments + I);
			const float Sector = I + .5f * (Row & 1) + Seed.FRandRange(-.13f, .13f);
			const float Angle = 2.f * PI * Sector / Segments;
			const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
			const FVector Across(-Out.Y, Out.X, 0.);
			const float Radius = R + Seed.FRandRange(-BedJitter, BedJitter) * BedDepth;
			const FVector BaseXY = Out * Radius;
			const float Spoke = FMath::Fmod(Sector + Segments, float(Segments)) * FloorSpokes / Segments;
			const int32 Left = FMath::FloorToInt(Spoke), Right = (Left + 1) % FloorSpokes;
			const float FloorAlpha = FMath::Clamp(Radius / FloorStep - Band, 0.f, 1.f);
			const float Floor = FMath::Lerp(FMath::Lerp(Ring.InnerFloor[Left], Ring.InnerFloor[Right], FloorAlpha),
				FMath::Lerp(Ring.OuterFloor[Left], Ring.OuterFloor[Right], FloorAlpha), FMath::Frac(Spoke)) - 17.f;
			const float Clearance = Hero ? FMath::GetMappedRangeValueClamped(FVector2D(100., 330.), FVector2D(.55, 1.), FVector::Dist2D(BaseXY, HeroLocal)) : 1.f;
			const float Height = Row >= 0 && Radius <= RingMaxRadius ? Seed.FRandRange(85.f, 255.f) * Clearance : 0.f;
			const float Span = FMath::Min(2.f * PI * R / Segments, 340.f);
			const FVector Origin = BaseXY + FVector::UpVector * Floor;
			const FVector Lean = Out * Seed.FRandRange(8.f, 38.f) + Across * Seed.FRandRange(-.22f, .22f) * Span;
			const float CapWidth = Seed.FRandRange(.36f, .73f);
			const int32 Broken = Seed.RandRange(0, Corners - 1);
			const float CutIn = Seed.FRandRange(.18f, .40f);
			const float CutOut = Seed.FRandRange(.18f, .42f);
			const float Shear = Seed.FRandRange(-.30f, .30f);
			const float Dip = Seed.FRandRange(-.38f, .38f);
			const float CrownHeight = Seed.FRandRange(.78f, .91f);
			FVector Foot[Sides], Shoulder[Sides], Cap[Sides];
			FVector Shelf[Sides], Recess[Sides];
			FVector Crown = FVector::ZeroVector;
			for (int32 K = 0; K < Sides; ++K)
			{
				const int32 Corner = (Broken + FMath::Max(0, K - 1)) % Corners;
				FVector2D P = Outline[Corner];
				if (K == 0) P = FMath::Lerp(P, Outline[(Broken + Corners - 1) % Corners], CutIn);
				if (K == 1) P = FMath::Lerp(P, Outline[(Broken + 1) % Corners], CutOut);
				const FVector Offset = Across * ((P.X + Shear * P.Y) * Span) + Out * (P.Y * BedDepth);
				Foot[K] = Origin + Offset;
				const bool bChipped = K < 2;
				const float Top = CrownHeight + Dip * P.X + Seed.FRandRange(-.045f, .045f);
				const float Ledge = Top - (bChipped ? Seed.FRandRange(.24f, .39f) : Seed.FRandRange(.08f, .19f));
				Shoulder[K] = Origin + Offset * Seed.FRandRange(.85f, 1.f) + Lean * .64f + FVector::UpVector * (Height * Ledge);
				Cap[K] = Origin + Offset * (CapWidth - (bChipped ? .13f : 0.f)) + Lean + FVector::UpVector * (Height * Top);
				// A flake shears off across three adjoining faces. The cut tapers to nothing at its two ends.
				if (K >= 1 && K <= 4)
				{
					const float CutHeight = .30f + .14f * (K - 1) + Seed.FRandRange(-.08f, .08f);
					Shelf[K] = FMath::Lerp(Foot[K], Shoulder[K], CutHeight);
					const float Depth = (K == 2 || K == 3) ? Seed.FRandRange(.28f, .48f) : 0.f;
					Recess[K] = Shelf[K] - Offset * Depth + FVector::UpVector * (Height * .18f * Depth);
				}
				Crown += Cap[K] / Sides;
			}
			const FLinearColor Fault = ShockLeadColor * Seed.FRandRange(.20f, .95f);
			for (int32 K = 0; K < Sides; ++K)
			{
				const int32 Next = (K + 1) % Sides;
				const FVector Edge = (Foot[Next] - Foot[K]).GetSafeNormal();
				const FVector FaceNormal = FVector::CrossProduct(Shoulder[K] - Foot[K], Edge).GetSafeNormal();
				const int32 A = Vertices.Num();
				const FVector FaceV = FVector::CrossProduct(FaceNormal, Edge);
				const auto Add = [&](const FVector& P, const FVector& N, const FVector& TexU, const FVector& TexV, const FLinearColor& Color)
				{
					Vertices.Add(P);
					Normals.Add(N);
					Tangents.Add(FProcMeshTangent(TexU, false));
					UV.Add(FVector2D(FVector::DotProduct(P, TexU), FVector::DotProduct(P, TexV)) / 115.f);
					Heave.Add(FVector2D(Radius, P.Z - Floor));
					Colors.Add(Color);
				};
				Add(Foot[K], FaceNormal, Edge, FaceV, Fault);
				Add(Foot[Next], FaceNormal, Edge, FaceV, Fault);
				Add(Shoulder[K], FaceNormal, Edge, FaceV, FLinearColor::Black);
				Add(Shoulder[Next], FaceNormal, Edge, FaceV, FLinearColor::Black);
				const FVector LipEdge = (Cap[Next] - Cap[K]).GetSafeNormal();
				const FVector LipNormal = FVector::CrossProduct(Cap[K] - Shoulder[K], LipEdge).GetSafeNormal();
				const FVector CapNormal = FVector::CrossProduct(Crown - Cap[K], Cap[Next] - Cap[K]).GetSafeNormal();
				const FVector CapV = FVector::CrossProduct(CapNormal, LipEdge);
				const FLinearColor FreshCut(0.f, 0.f, K == 0 ? .93f : .47f);
				Add(Cap[K], LipNormal, Edge, FaceV, FreshCut);
				Add(Cap[Next], LipNormal, Edge, FaceV, FreshCut);
				Add(Cap[K], CapNormal, LipEdge, CapV, FreshCut);
				Add(Cap[Next], CapNormal, LipEdge, CapV, FreshCut);
				Add(Crown, CapNormal, LipEdge, CapV, FLinearColor::Black);
				if (bNewSection) Triangles.Append({A+2,A+3,A+4, A+4,A+3,A+5, A+6,A+7,A+8});
				if (K >= 1 && K <= 3)
				{
					const FVector CutEdge = (Shelf[Next] - Shelf[K]).GetSafeNormal();
					const FVector CutNormal = FVector::CrossProduct(Recess[K] + Recess[Next] - Shelf[K] - Shelf[Next], CutEdge).GetSafeNormal();
					const FVector CutV = FVector::CrossProduct(CutNormal, CutEdge);
					const FVector ScarNormal = FVector::CrossProduct(Shoulder[K] - Recess[K], Recess[Next] - Recess[K]).GetSafeNormal();
					Add(Shelf[K], FaceNormal, Edge, FaceV, FLinearColor::Black);
					Add(Shelf[Next], FaceNormal, Edge, FaceV, FLinearColor::Black);
					Add(Shelf[K], CutNormal, CutEdge, CutV, FreshCut);
					Add(Shelf[Next], CutNormal, CutEdge, CutV, FreshCut);
					// Green marks the inside lip of the fracture for the passing violet pulse.
					Add(Recess[K], CutNormal, CutEdge, CutV, FLinearColor::Green);
					Add(Recess[Next], CutNormal, CutEdge, CutV, FLinearColor::Green);
					Add(Recess[K], ScarNormal, Edge, FaceV, FLinearColor::Black);
					Add(Recess[Next], ScarNormal, Edge, FaceV, FLinearColor::Black);
					if (bNewSection) Triangles.Append({A,A+1,A+9, A+9,A+1,A+10, A+11,A+12,A+13, A+13,A+12,A+14, A+15,A+16,A+2, A+2,A+16,A+3});
				}
				else if (bNewSection) Triangles.Append({A,A+1,A+2, A+2,A+1,A+3});
			}
		}
		if (bNewSection)
		{
			Mesh->SetMaterial(Slot, Mesh->GetMaterial(0));
			Mesh->CreateMeshSection_LinearColor(Slot, Vertices, Triangles, Normals, UV, Heave, {}, {}, Colors, Tangents, false, false);
			if (!IsExposed(Row)) Mesh->SetMeshSectionVisible(Slot, false);
		}
		else Mesh->UpdateMeshSection_LinearColor(Slot, Vertices, Normals, UV, Heave, {}, {}, Colors, Tangents, false);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearSpikeRings()
{
	PendingRoll.Reset();
	CoverDebrisTarget.Reset();
	CoverDebris.Clear();
	for (FSpikeRing& Ring : SpikeRings)
	{
		for (FSpike& Spike : Ring.Spikes)
		{
			ReleaseRock(Spike.Mesh.Get());
		}
		if (UProceduralMeshComponent* const Wall = Ring.Wall.Get()) Wall->DestroyComponent();
	}
	SpikeRings.Reset();
	for (UStaticMeshComponent* Rock : RockPool)
	{
		if (Rock) Rock->DestroyComponent();
	}
	RockPool.Reset();
	FreeRocks.Reset();
}

UStaticMeshComponent* UknightGameplayAbility_HeukgwanCrystalCollapse::AcquireRock(UStaticMesh* Mesh)
{
	if (!Boss.IsValid()) return nullptr;
	// Waves spawn a few hundred pieces in a couple of seconds: reuse hidden ones instead of creating new components.
	UStaticMeshComponent* Rock = nullptr;
	while (!FreeRocks.IsEmpty())
	{
		UStaticMeshComponent* Candidate = FreeRocks.Pop(EAllowShrinking::No).Get();
		if (Candidate && !Candidate->IsVisible())
		{
			Rock = Candidate;
			break;
		}
	}
	if (!Rock)
	{
		Rock = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Rock->SetAbsolute(true, true, true);
		Rock->SetMobility(EComponentMobility::Movable);
		Rock->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Rock->SetGenerateOverlapEvents(false);
		Rock->SetCanEverAffectNavigation(false);
		Rock->SetCastShadow(false);
		// Detached chunks share the cliff surface. Only the procedural beds use shader-driven lift.
		Rock->SetMaterial(0, ShockWallMaterial.LoadSynchronous());
		Rock->SetCustomPrimitiveDataFloat(1, 0.f);
		Rock->RegisterComponent();
		RockPool.Add(Rock);
	}
	Rock->SetStaticMesh(Mesh);
	Rock->SetVisibility(true);
	return Rock;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ReleaseRock(UStaticMeshComponent* Rock)
{
	if (Rock && Rock->IsVisible())
	{
		Rock->SetVisibility(false);
		FreeRocks.Add(Rock);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnLoose(const FknightCollapseEffect& Effect, const FVector& At, float Scale) const
{
	// Short-lived ground puffs: pooled and left to finish on their own.
	if (UNiagaraSystem* const System = Effect.System.LoadSynchronous())
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, At, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
			FVector(Effect.Scale * Scale), true, true, ENCPoolMethod::AutoRelease);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EnsureCover(int32 MinimumPillars)
{
	int32 Standing = NewPillars.Num();
	for (const auto& Weak : Pillars)
	{
		const AknightMonsterCrystal* Rock = Weak.Get();
		if (Rock && Rock->IsCover() && Rock->GetCollapseBlocksLeft() > 0) ++Standing;
	}
	const APawn* Hero = Target();
	if (!Hero || Standing >= MinimumPillars) return;
	// New cover rises between the centre and the player, to either side, so reaching it is a short run outward.
	const FVector Toward = (Hero->GetActorLocation() - Layout).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	for (float Angle : {35.f, -35.f, 70.f, -70.f, 0.f, 110.f, -110.f})
	{
		if (Standing >= MinimumPillars) break;
		FVector Ground;
		if (!GroundAt(Layout + Toward.RotateAngleAxis(Angle, FVector::UpVector) * 2400.f, Ground) ||
		    PillarLocations.ContainsByPredicate([&](const FVector& P) { return FVector::Dist2D(P, Ground) < 900.; }))
		{
			continue;
		}
		const int32 Before = NewPillars.Num();
		AddPillar(Ground);
		Standing += NewPillars.Num() - Before;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BeginMood()
{
	GetWorld()->GetTimerManager().ClearTimer(MoodTimer);
	// A restore still in progress keeps the original values it captured.
	if (!MoodLights.IsEmpty() || !MoodSkies.IsEmpty() || !MoodFogs.IsEmpty()) return;
	const UWorld* World = GetWorld();
	for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
	{
		// Static lights are baked and cannot be dimmed at runtime.
		if (It->GetWorld() == World && It->Mobility != EComponentMobility::Static) MoodLights.Add({*It, It->Intensity});
	}
	for (TObjectIterator<USkyLightComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && It->Mobility != EComponentMobility::Static) MoodSkies.Add({*It, It->Intensity});
	}
	for (TObjectIterator<UExponentialHeightFogComponent> It; It; ++It)
	{
		if (It->GetWorld() == World) MoodFogs.Add({*It, It->FogInscatteringLuminance, It->FogDensity});
	}
	MoodAlpha = 0.f;
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse mood: %d sun, %d sky light, %d fog"), MoodLights.Num(), MoodSkies.Num(), MoodFogs.Num());
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ApplyMood(float Alpha)
{
	for (const FMoodLight& Entry : MoodLights)
	{
		if (ULightComponent* Light = Entry.Light.Get()) Light->SetIntensity(Entry.Intensity * FMath::Lerp(1.f, .3f, Alpha));
	}
	for (const FMoodSky& Entry : MoodSkies)
	{
		if (USkyLightComponent* Sky = Entry.Sky.Get()) Sky->SetIntensity(Entry.Intensity * FMath::Lerp(1.f, .35f, Alpha));
	}
	for (const FMoodFog& Entry : MoodFogs)
	{
		if (UExponentialHeightFogComponent* Fog = Entry.Fog.Get())
		{
			// The haze and the far sky turn a dark blood red at the original brightness.
			const FLinearColor Blood = FLinearColor(.35f, .04f, .1f) * FMath::Max(Entry.Inscattering.GetMax(), .1f);
			Fog->SetFogInscatteringColor(FMath::Lerp(Entry.Inscattering, Blood, Alpha * .85f));
			Fog->SetFogDensity(Entry.Density * FMath::Lerp(1.f, 1.25f, Alpha));
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateMood(float Delta)
{
	// Three steps darker: act 1, from the second pressure cycle, then the finale.
	const bool bFinale = Stage == EknightCrystalCollapseStage::Overload || Stage == EknightCrystalCollapseStage::BlastWarning ||
		Stage == EknightCrystalCollapseStage::Blast;
	const float Target = bFinale ? 1.f : SweepNumber >= 3 ? .75f : .55f;
	MoodAlpha = FMath::FInterpConstantTo(MoodAlpha, Target, Delta, .6f);
	ApplyMood(MoodAlpha);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RestoreMoodStep()
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	const float Delta = float(Now - MoodLastTime);
	MoodLastTime = Now;
	// The sky clears over a few seconds after the blast, as the boss collapses.
	MoodAlpha = FMath::Max(MoodAlpha - Delta / 2.5f, 0.f);
	ApplyMood(MoodAlpha);
	if (MoodAlpha <= 0.f)
	{
		GetWorld()->GetTimerManager().ClearTimer(MoodTimer);
		MoodLights.Reset();
		MoodSkies.Reset();
		MoodFogs.Reset();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RumbleBreath(float Delta)
{
	RumbleCooldown -= Delta;
	APawn* Hero = Target();
	if (RumbleCooldown > 0.f || !Hero) return;
	RumbleCooldown = .3f;
	const auto* PC = Cast<APlayerController>(Hero->GetController());
	auto* Camera = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
	if (!Camera) return;
	const float Miss = FMath::Abs(FMath::FindDeltaAngleDegrees(BreathYaw, (Hero->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw));
	const float Closeness = FMath::Clamp(1.f - Miss / 35.f, 0.f, 1.f);
	Camera->PlayHeavyImpactShake(.2f + .6f * Closeness);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::CrystallizeFallenBody()
{
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	UMaterialInterface* Mineral = CrystallizeOverlay.LoadSynchronous();
	if (!Mesh || !Mineral) return;
	auto* Surface = UMaterialInstanceDynamic::Create(Mineral, Mesh);
	Surface->SetScalarParameterValue(TEXT("FallStart"), GetWorld()->GetTimeSeconds());
	SetBodyOverlay(Surface);

	static const FName ShoulderBone(TEXT("upperarm_R"));
	UStaticMesh* Plates = ShoulderCrystalMesh.LoadSynchronous();
	if (!Plates || !Mesh->DoesSocketExist(ShoulderBone)) return;
	auto* Layer = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
	Layer->SetStaticMesh(Plates);
	Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Layer->SetGenerateOverlapEvents(false);
	Layer->SetCanEverAffectNavigation(false);
	Layer->SetupAttachment(Mesh, ShoulderBone);
	auto* Lamina = UMaterialInstanceDynamic::Create(Mineral, Layer);
	Lamina->SetScalarParameterValue(TEXT("FallStart"), GetWorld()->GetTimeSeconds());
	Lamina->SetScalarParameterValue(TEXT("RaisedPlate"), 1.f);
	Layer->SetMaterial(0, Lamina);
	Layer->RegisterComponent();
	ShoulderCrystal = Layer;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SetBodyOverlay(UMaterialInterface* Overlay)
{
	USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh || !Overlay) return;
	if (!bOverlaySet)
	{
		PreviousOverlay = Mesh->GetOverlayMaterial();
		OverlayMesh = Mesh;
		bOverlaySet = true;
	}
	Mesh->SetOverlayMaterial(Overlay);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RestoreBodyOverlay()
{
	if (ShoulderCrystal.IsValid()) ShoulderCrystal->DestroyComponent();
	ShoulderCrystal.Reset();
	if (!bOverlaySet) return;
	// The ability releases Boss before the execution phase begins.
	if (USkeletalMeshComponent* Mesh = OverlayMesh.Get()) Mesh->SetOverlayMaterial(PreviousOverlay);
	OverlayMesh.Reset();
	PreviousOverlay = nullptr;
	bOverlaySet = false;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ShakeAt(const FVector& At, float Strength, float Radius) const
{
	const APawn* Hero = Target();
	const auto* PC = Hero ? Cast<APlayerController>(Hero->GetController()) : nullptr;
	auto* Camera = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
	if (!Camera) return;
	const float Falloff = FMath::Clamp(1.f - float(FVector::Dist(At, Hero->GetActorLocation())) / FMath::Max(Radius, 1.f), .25f, 1.f);
	Camera->PlayHeavyImpactShake(Strength * Falloff);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartSilence()
{
	// Everything drops away for half a second so the blast lands on silence.
	if (bSilenced) return;
	if (!SilenceMix)
	{
		SilenceMix = NewObject<USoundMix>(this, TEXT("CollapseSilence"));
		SilenceMix->FadeInTime = 0.f;
		SilenceMix->FadeOutTime = 0.f;
	}
	for (const TSoftObjectPtr<USoundClass>& Class : SilencedClasses)
	{
		if (USoundClass* SoundClass = Class.LoadSynchronous())
		{
			UGameplayStatics::SetSoundMixClassOverride(this, SilenceMix, SoundClass, .05f, 1.f, .12f, true);
		}
	}
	UGameplayStatics::PushSoundMixModifier(this, SilenceMix);
	bSilenced = true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EndSilence()
{
	if (!bSilenced || !SilenceMix) return;
	for (const TSoftObjectPtr<USoundClass>& Class : SilencedClasses)
	{
		if (USoundClass* SoundClass = Class.Get())
		{
			UGameplayStatics::ClearSoundMixClassOverride(this, SilenceMix, SoundClass, 0.f);
		}
	}
	UGameplayStatics::PopSoundMixModifier(this, SilenceMix);
	bSilenced = false;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearAbsorbShards()
{
	for (auto& Shard : AbsorbShards)
	{
		if (Shard.Value.IsValid()) Shard.Value->DestroyComponent();
	}
	AbsorbShards.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FormPillars()
{
	const auto* Throw = RockThrowClass.Get()->GetDefaultObject<UknightGameplayAbility_MonsterRockThrow>();
	FknightThrownRockForm Form = Throw->GetRockForm();
	Form.FormTime = .55f;
	Form.FormCameraShake = nullptr;
	Form.AimCameraShake = nullptr;
	const int32 Quality = EffectsQualityLevel();
	const float FormScale = Quality <= 1 ? 0.35f : (Quality == 2 ? 0.50f : 0.65f);
	Form.SwirlPebbles = FMath::RoundToInt(Form.SwirlPebbles * FormScale);
	Form.SwirlDustPuffs = FMath::RoundToInt(Form.SwirlDustPuffs * FormScale);
	Form.SwirlDustStreaks = FMath::RoundToInt(Form.SwirlDustStreaks * FormScale);
	Form.WallTrickleCount = Quality <= 1 ? 0 : FMath::Min(Form.WallTrickleCount, Quality == 2 ? 2 : 3);
	Form.SwirlLiftEffect = nullptr;
	if (Quality <= 1)
	{
		Form.AimDebrisEffect = nullptr;
		Form.WallDustEffect = nullptr;
		Form.SwirlWarpMaterial = nullptr;
	}
	Layout = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const APawn* Hero = Target();
	const FVector Forward = Hero ? (Hero->GetActorLocation() - Layout).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector)
		: Boss->GetActorForwardVector();
	FActorSpawnParameters Params;
	Params.Owner = Boss.Get();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PillarLocations.Reset();
	for (int32 I = 0; I < PillarCount; ++I)
	{
		// The first pillar lands beside the player: the marks give a second to roll clear of the impact.
		const bool bNearPlayer = I == 0 && Hero;
		for (float Offset : {0.f, 14.f, -14.f, 26.f, -26.f, 45.f, -45.f, 90.f})
		{
			const FVector Dir = Forward.RotateAngleAxis(I * 72.f + Offset, FVector::UpVector);
			FVector Ground;
			const FVector Desired = bNearPlayer ? Hero->GetActorLocation() + FVector::CrossProduct(FVector::UpVector, Dir) * 420.f
				: Layout + Dir * 2600.f;
			if (!GroundAt(Desired, Ground) || FVector::Dist2D(Layout, Ground) < (bNearPlayer ? 1500. : 2250.) ||
			    PillarLocations.ContainsByPredicate([&](const FVector& P) { return FVector::Dist2D(P, Ground) < 2000.; }))
			{
				continue;
			}
			const FVector Air = Layout + Dir * 850.f + FVector::UpVector * 1000.f;
			auto* Rock = GetWorld()->SpawnActor<AknightMonsterCrystal>(PillarClass.Get(), Air, Dir.Rotation(), Params);
			if (!Rock) break;
			FVector Start, Land;
			if (!Rock->PredictThrowLanding(Ground, Throw->GetRockImpact(), Start, Land) || !Ground.Equals(Land, 40.f))
			{
				Rock->Destroy();
				continue;
			}
			FknightThrownRockForm PillarForm = Form;
			if (Quality <= 1 || I > 0)
			{
				PillarForm.WallDustEffect = nullptr;
			}
			if (Quality <= 1 && I > 0)
			{
				PillarForm.CoreLightIntensity = 0.f;
			}
			Rock->BeginForm(Air, nullptr, ImpactAt + 2.f, PillarForm);
			Pillars.Add(Rock);
			PillarLocations.Add(Ground);
			break;
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LaunchPillars()
{
	const auto* Throw = RockThrowClass.Get()->GetDefaultObject<UknightGameplayAbility_MonsterRockThrow>();
	const FknightThrownRockImpact Impact = MakePillarImpact(*Throw, PillarRiseSound.Get());
	for (int32 I = 0; I < Pillars.Num(); ++I)
	{
		if (auto* Rock = Pillars[I].Get(); Rock && !Rock->LaunchCollapsePillar(PillarLocations[I], Impact))
		{
			Rock->Destroy();
		}
	}
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::BlinkGroundAt(const FVector& Desired, FVector& Out) const
{
	FVector Ground;
	if (!GroundAt(Desired, Ground))
	{
		return false;
	}
	const FVector Offset(0.f, 0.f, Boss->GetSimpleCollisionHalfHeight() + 20.f);
	FVector Mid = Ground + Offset;
	const FRotator Facing = (Layout - Ground).GetSafeNormal2D().Rotation();
	if (!GetWorld()->FindTeleportSpot(Boss.Get(), Mid, Facing) || FVector::DistSquared2D(Mid, Ground) > FMath::Square(120.f))
	{
		return false;
	}
	Out = Mid - Offset;
	return true;
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::IsFirstBreathLandingClear(const FVector& Ground, float PillarClearance) const
{
	// The body turns through the attack. Reserve room for either wing at every yaw, including beside low pillars.
	for (const auto& Weak : GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->GetCrystals())
	{
		const auto* Rock = Weak.Get();
		if (!Rock || !Rock->IsCover()) continue;
		const FBox Box = Rock->GetRootComponent()->GetBounds().GetBox();
		if (Box.ComputeSquaredDistanceToPoint(FVector(Ground.X, Ground.Y, Box.GetCenter().Z)) < FMath::Square(PillarClearance))
		{
			return false;
		}
	}
	// Also reject cliff faces and blocking volumes in the space occupied by the raised wings.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseWingClearance), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	const FVector Extent(PillarClearance, PillarClearance, 650.f);
	return !GetWorld()->OverlapBlockingTestByChannel(Ground + FVector::UpVector * 950.f, FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeBox(Extent), Query);
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::HasBreathSight(const APawn& Player) const
{
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseBreathSight), false, Boss.Get());
	Query.AddIgnoredActor(&Player);
	const FVector Eye = Boss->GetPawnViewLocation();
	const FVector At = Player.GetActorLocation();
	// Crystals deliberately ignore Visibility for the regular AI. Their physical edges can still hide a player from this breath.
	return !GetWorld()->LineTraceTestByChannel(Eye, At, ECC_Visibility, Query) &&
		!GetWorld()->LineTraceTestByObjectType(Eye, At, FCollisionObjectQueryParams(ECC_Destructible), Query);
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::WarnBlink(bool bToCenter)
{
	bCenterBlink = bToCenter;
	APawn* Hero = Target();
	if (!Hero)
	{
		return false;
	}
	if (bToCenter)
	{
		// The player or arena collision may occupy the exact center. Announce the closest fitting point.
		bool bFound = BlinkGroundAt(Center, BlinkDestination);
		for (float Radius : {180.f, 360.f, 540.f, 720.f})
		{
			if (bFound)
			{
				break;
			}
			for (int32 I = 0; I < 8; ++I)
			{
				const FVector Direction = FRotator(0, I * 45.f, 0).Vector();
				if (BlinkGroundAt(Center + Direction * Radius, BlinkDestination))
				{
					bFound = true;
					break;
				}
			}
		}
		if (!bFound)
		{
			BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
		}
	}
	else if (SweepNumber == 1)
	{
		// Search around the player, nearest usable ring first, so clearing the wings does not send the breath across the arena.
		const FVector At = Hero->GetActorLocation();
		const FVector Away = (At - Layout).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
		const auto FindOnRing = [&](const FVector& Origin, float Radius, float Clearance)
		{
			for (int32 I = 0; I < 32; ++I)
			{
				const float Angle = ((I + 1) / 2) * (I % 2 ? 11.25f : -11.25f);
				const FVector Probe = Origin + Away.RotateAngleAxis(Angle, FVector::UpVector) * Radius;
				FVector Ground;
				if (BlinkGroundAt(Probe, Ground) && FVector::Dist2D(Ground, Boss->GetActorLocation()) >= 1200.f &&
				    IsFirstBreathLandingClear(Ground, Clearance))
				{
					BlinkDestination = Ground;
					return true;
				}
			}
			return false;
		};
		// Breathe from 30-40 m so the flame reaches the player; only then fall back to farther open ground.
		bool bFound = false;
		for (float Clearance : {FirstBreathWingClearance, FirstBreathNearClearance})
		{
			for (float Radius : {3000.f, 3500.f, 4000.f})
			{
				if (bFound || (bFound = FindOnRing(At, Radius, Clearance))) break;
			}
		}
		for (float Radius : {5000.f, 6000.f, 7200.f})
		{
			if (bFound || (bFound = FindOnRing(At, Radius, FirstBreathNearClearance))) break;
		}
		// Near an arena edge the player-centered rings can miss the remaining open ground.
		for (float Radius : {3600.f, 4800.f, 6000.f, 7200.f})
		{
			if (bFound || (bFound = FindOnRing(Layout, Radius, FirstBreathNearClearance))) break;
		}
		if (!bFound)
		{
			BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
		}
	}
	else
	{
		const FVector At = Hero->GetActorLocation();
		const FVector Previous = (Boss->GetActorLocation() - Layout).GetSafeNormal2D();
		float Best = -MAX_flt;
		// Pressure cycle: land where the player's current cover no longer shields them, and raise a fresh pillar
		// within a short run when no standing one would. Two spears fly during the warning and the inhale.
		FVector Hide;
		if (SweepNumber >= FirstCycleSweep && FindExposingBlink(*Hero, BlinkDestination, Hide))
		{
			Best = 0.f;
			UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse cycle %d: exposing blink at %s, %s"), SweepNumber - FirstCycleSweep + 1,
				*BlinkDestination.ToCompactString(), Hide.IsZero() ? TEXT("cover in reach") : TEXT("raising new cover"));
			// A retried announcement keeps the pillar and spears it already started.
			if (BlinkRetries == 0)
			{
				if (!Hide.IsZero()) AddPillar(Hide);
				// One spear lands about 1.2 s after the arrival, before the flame, and it comes from the boss, which also
				// shows where it went. A second would need the full impact gap and land in the flame.
				StartSpearVolley(1, SpearMinImpactGap, false, false);
			}
		}
		for (const auto& Weak : Pillars)
		{
			const auto* Rock = Weak.Get();
			if (Best == 0.f || !Rock || !Rock->IsCover())
			{
				continue;
			}
			const FVector Anchor = Rock->GetActorLocation();
			const FVector Axis = (Anchor - At).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
			for (float Angle : {0.f, 30.f, -30.f, 60.f, -60.f})
			{
				const FVector Dir = Axis.RotateAngleAxis(Angle, FVector::UpVector);
				FVector Ground;
				if (!BlinkGroundAt(Anchor + Dir * 2000.f, Ground))
				{
					continue;
				}
				const float Alignment = FVector::DotProduct((Ground - Layout).GetSafeNormal2D(), Previous);
				if (SweepNumber > 1 && Alignment > .4f)
				{
					continue;
				}
				const float Score = -FVector::Dist2D(Anchor, At) - FMath::Abs(Angle) * 5.f - (SweepNumber > 1 ? Alignment * 800.f : 0.f);
				if (Score > Best)
				{
					Best = Score;
					BlinkDestination = Ground;
				}
			}
		}
		if (Best == -MAX_flt)
		{
			// Without a standing pillar the player can still play out the sweep and roll the blast.
			bool bFound = false;
			for (float Angle : {180.f, 150.f, -150.f, 120.f, -120.f, 90.f, -90.f})
			{
				const FVector Direction =
				    Previous.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector).RotateAngleAxis(Angle, FVector::UpVector);
				if (BlinkGroundAt(Layout + Direction * 2600.f, BlinkDestination))
				{
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
			}
		}
	}
	SetStage(EknightCrystalCollapseStage::BlinkWarning);
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Blink()
{
	const FRotator Facing = ((bCenterBlink && Target() ? Target()->GetActorLocation() : Layout) - BlinkDestination).GetSafeNormal2D().Rotation();
	const FVector FromFeet = Boss->GetActorLocation() - FVector(0.f, 0.f, Boss->GetSimpleCollisionHalfHeight());
	const bool bMoves = FVector::DistSquared2D(FromFeet, BlinkDestination) > 4.f;
	const bool bFirst = !bCenterBlink && SweepNumber == 1;
	if (bMoves && ((bFirst && !IsFirstBreathLandingClear(BlinkDestination, FirstBreathNearClearance)) ||
	    !UknightGameplayAbility_MonsterBlinkBack::BlinkToGround(*Boss, BlinkDestination, Facing)))
	{
		if (++BlinkRetries <= 2 && WarnBlink(bCenterBlink))
		{
			return;
		}
		UE_LOG(LogknightAI, Warning, TEXT("Crystal collapse: repeated obstruction; telegraphing the attack from the current position."));
		BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
		SetStage(EknightCrystalCollapseStage::BlinkWarning);
		return;
	}
	BlinkRetries = 0;
	for (TWeakObjectPtr<UNiagaraComponent>& Mark : BlinkMarks)
	{
		StopEffect(Mark);
	}
	BlinkMarks.Reset();
	if (bMoves)
	{
		if (bCenterBlink && !BlinkSoul.IsValid()) SpawnBlinkTrail(FromFeet, BlinkDestination);
		// The soul lands at chest height, where it reached the end of its flight.
		SpawnSoulSmoke(BlinkArriveEffect, BlinkDestination + FVector::UpVector * SweepDestinationCore.Height);
		ShakeAt(BlinkDestination, .6f, 6000.f);
		PlaySoundAttached(BlinkArriveSound, Boss->GetMesh(), TEXT("spine_02"));
	}
	if (bCenterBlink)
	{
		SetStage(EknightCrystalCollapseStage::Overload);
		return;
	}
	// Hover and inhale at near-authored speed so the firing pose lands on spray onset.
	PlayFlightClip(InhaleTrackStart, (BreathTrackStart - InhaleTrackStart) / SweepWindupSeconds(SweepNumber));
	CurrentSweepSeconds = SweepDuration(SweepNumber);
	bReturnSweep = SweepNumber == LastCycleSweep;
	HalfSweep = OpeningHalfSweep;
	bTurning = false;
	TrackedBreathTarget.Reset();
	APawn* Player = Target();
	if (bFirst && Player && !CoverFor(*Player) && HasBreathSight(*Player))
	{
		TrackedBreathTarget = Player;
	}
	AimYaw = Facing.Yaw;
	if (!bFirst)
	{
		const FVector Pivot = Boss->GetActorLocation();
		if (Player) AimYaw = (Player->GetActorLocation() - Pivot).Rotation().Yaw;
		// Keep the player at the centre of the fan. Start on the more open side if a wall is close.
		const FVector Probe(Pivot.X, Pivot.Y, Pivot.Z - Boss->GetSimpleCollisionHalfHeight() + 170.f);
		const float Distance = Player ? FVector::Dist2D(Pivot, Player->GetActorLocation()) : 4000.f;
		const auto OpenDistance = [&](float Offset)
		{
			FHitResult Wall;
			const FVector To = Probe + FRotator(0, AimYaw + Offset, 0).Vector() * Distance;
			return GetWorld()->LineTraceSingleByObjectType(Wall, Probe, To, FCollisionObjectQueryParams(ECC_WorldStatic),
				FCollisionQueryParams(SCENE_QUERY_STAT(CollapseStartLane), false, Boss.Get())) ? Wall.Distance : Distance;
		};
		HalfSweep = OpenDistance(-FollowHalfSweep) >= OpenDistance(FollowHalfSweep) ? FollowHalfSweep : -FollowHalfSweep;
	}
	LastFireAngle = -HalfSweep;
	BreathYaw = TrackedBreathTarget.IsValid() ? (Player->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw : AimYaw - HalfSweep;
	// Arrive glaring at the player; BreathReady turns to the first lane at the end of the inhale.
	const float ArrivalYaw = bFirst && Player ? (Player->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw : BreathYaw;
	StopBreathWarning();
	if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
	{
		// An unblockable marker on the head until the flame: on screen it brackets the boss, off screen the HUD
		// points to it from the screen edge, so a flank blink is never lost.
		FknightAttackWarningSettings Marker;
		Marker.bEnabled = true;
		Marker.Socket = BreathSocket;
		Marker.EmberScale = 1.5f;
		BreathWarningId = Warnings->Start(Boss->GetMesh(), Marker, SweepWindupSeconds(SweepNumber));
	}
	if (UAudioComponent* Roar = PlaySoundAttached(BlinkRoarSound, Boss->GetMesh(), BreathSocket))
	{
		Roar->SetVolumeMultiplier(1.3f);
		Roar->SetPitchMultiplier(1.1f);
	}
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse breath %d at %s: %s"), SweepNumber,
		*Boss->GetActorLocation().ToCompactString(), TrackedBreathTarget.IsValid() ? TEXT("tracking") : TEXT("sweep"));
	Contacts.Reset();
	Blocked.Reset();
	CoverFelt.Reset();
	LastScorchYaw = 1000.f;
	Boss->SetActorRotation(FRotator(0, ArrivalYaw, 0));
	SetStage(EknightCrystalCollapseStage::BreathReady);
	ShowBreathPath();
}

AknightMonsterCrystal* UknightGameplayAbility_HeukgwanCrystalCollapse::CoverFor(const APawn& Player) const
{
	TArray<AknightMonsterCrystal*> Between;
	const FVector From = Boss->GetActorLocation();
	GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->FindCoveringCrystals(From, Player.GetActorLocation(), Between);
	AknightMonsterCrystal* First = nullptr;
	for (auto* Rock : Between)
	{
		if (Rock->GetOwner() == Boss.Get() && Rock->GetCollapseBlocksLeft() > 0 &&
		    (!First || FVector::DistSquared2D(From, Rock->GetActorLocation()) < FVector::DistSquared2D(From, First->GetActorLocation())))
		{
			First = Rock;
		}
	}
	return First;
}

EknightHitOutcome UknightGameplayAbility_HeukgwanCrystalCollapse::Hit(APawn& Player, float Damage, bool bParry, const FVector& From) const
{
	FknightMeleeHitParams Params;
	Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Params.BaseDamage = Damage;
	Params.MotionValue = 0.f;
	Params.PoiseDamage = 0.f;
	Params.bCanBeParried = bParry;
	Params.bParryBuildsPoise = false;
	Params.HitStopDuration = Params.ParryHitStopDuration = 0.f;
	const FVector At = Player.GetActorLocation();
	FHitResult Contact(&Player, Cast<UPrimitiveComponent>(Player.GetRootComponent()), At, (From - At).GetSafeNormal());
	Contact.TraceStart = From;
	Contact.TraceEnd = At;
	const auto Result = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Contact, Params, this);
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse %s: %s"), *UEnum::GetValueAsString(Stage), *UEnum::GetValueAsString(Result));
	return Result;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Sweep(float Before)
{
	RumbleBreath(Age - Before);
	const float OldAngle = SweepAngle(Before, CurrentSweepSeconds, bReturnSweep, HalfSweep);
	const float Angle = SweepAngle(Age, CurrentSweepSeconds, bReturnSweep, HalfSweep);
	const APawn* Tracked = TrackedBreathTarget.Get();
	BreathYaw = Tracked ? (Tracked->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw : AimYaw + Angle;
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	float SurfaceReach = 0.f;
	const float DamageReach = SprayBreath(Age - Before, SurfaceReach);
	const FVector Origin = SweepNumber >= FirstCycleSweep ? Boss->GetActorLocation() : Boss->GetMesh()->GetSocketLocation(BreathSocket);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Hero || Contacts.Contains(Hero) || FVector::Dist2D(Origin, Hero->GetActorLocation()) > DamageReach)
		{
			continue;
		}
		const float Yaw = FMath::FindDeltaAngleDegrees(Tracked ? BreathYaw : AimYaw, (Hero->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw);
		// The return pass sweeps back, so test the band between this frame's angles in either order.
		if (Tracked ? FMath::Abs(Yaw) > 6.f : (Yaw < FMath::Min(OldAngle, Angle) - 6.f || Yaw > FMath::Max(OldAngle, Angle) + 6.f))
		{
			continue;
		}
		if (auto* Rock = CoverFor(*Hero))
		{
			if (!Tracked) Contacts.Add(Hero);
			FeelCoverBlock(*Rock, *Hero);
		}
		else if (FVector::Dist2D(Origin, Hero->GetActorLocation()) <= SurfaceReach + Hero->GetSimpleCollisionRadius() && (!Tracked || HasBreathSight(*Hero)))
		{
			Contacts.Add(Hero);
			// A roll through the flame (evasion frames) keeps the plain pass; only real damage burns the screen edge.
			if (Hit(*Hero, 18.f, false, Boss->GetActorLocation()) == EknightHitOutcome::Hit) FeelBreathHit(*Hero);
		}
	}
	// Burn scars along the full length of the flame, every few degrees of the sweep.
	if (bLeaveScorch && DamageReach > 0.f && (LastScorchYaw > 900.f || FMath::Abs(FMath::FindDeltaAngleDegrees(LastScorchYaw, BreathYaw)) >= 8.f))
	{
		LeaveScorch(BreathYaw, FMath::Min(SurfaceReach, DamageReach));
		LastScorchYaw = BreathYaw;
	}
	if (!Tracked && SweepNumber >= FirstCycleSweep && FMath::Abs(Angle - LastFireAngle) >= 12.f)
	{
		LeaveGroundFire(LastFireAngle, Angle);
		LastFireAngle = Angle;
	}
	if (Age < CurrentSweepSeconds)
	{
		return;
	}
	// Keep the second block solid for every player until this sweep has finished.
	for (auto& Rock : Blocked)
	{
		if (Rock.IsValid())
		{
			Rock->BlockCollapseSweep();
			if (Rock.IsValid() && Rock->GetCollapseBlocksLeft() == 0)
			{
				BreakPillar(*Rock);
			}
		}
	}
	SetStage(EknightCrystalCollapseStage::SweepRecovery);
}

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::Chest() const
{
	const auto* Mesh = Boss->GetMesh();
	static const FName Socket(TEXT("chest"));
	return Mesh->DoesSocketExist(Socket) ? Mesh->GetSocketLocation(Socket) : Boss->GetActorLocation();
}

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::SpearPoint(const FCollapseSpear& Shot, float Alpha)
{
	const FVector UpLeg = FMath::Lerp(Shot.Start, Shot.Bend, Alpha);
	const FVector Crest = FMath::Lerp(Shot.Bend, Shot.Turn, Alpha);
	const FVector AttackLeg = FMath::Lerp(Shot.Turn, Shot.End, Alpha);
	return FMath::Lerp(FMath::Lerp(UpLeg, Crest, Alpha), FMath::Lerp(Crest, AttackLeg, Alpha), Alpha);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartSpearVolley(int32 Count, float Spacing, bool bChained, bool bSetStage)
{
	if (!Target())
	{
		FinishPattern();
		return;
	}
	SpearsToLaunch = Count;
	SpearsLaunched = 0;
	SpearSpacing = bChained ? Spacing : FMath::Max(Spacing, SpearMinImpactGap);
	bSpearChained = bChained;
	NextSpearIn = 0.f;
	if (bSetStage) SetStage(EknightCrystalCollapseStage::SpearWarning);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SpawnSpear()
{
	APawn* Hero = Target();
	if (!Hero)
	{
		SpearsToLaunch = 0;
		return;
	}
	FCollapseSpear& Shot = Spears.AddDefaulted_GetRef();
	Shot.Number = ++SpearNumber;
	Shot.Formation = bSpearChained || SpearsLaunched == 0 ? SpearFormationSeconds : FollowupSpearFormation;
	++SpearsLaunched;
	Shot.Start = Shot.Position = Chest();
	Shot.End = Hero->GetActorLocation();
	TurnToward(Shot.End);
	UpdateSpearPath(Shot);
	if (UStaticMesh* Mesh = CrystalLanceMesh.LoadSynchronous())
	{
		UStaticMeshComponent* Tip = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Tip->SetStaticMesh(Mesh);
		Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Tip->SetGenerateOverlapEvents(false);
		Tip->SetCanEverAffectNavigation(false);
		Tip->SetCastShadow(false);
		Shot.Tip = Tip;
		PoseSpearTip(Shot, FVector::UpVector, .15f);
		Tip->RegisterComponent();
	}
	// Spit the spear: replay the head dip so it lowest point lands on the launch. Only for spear volleys (the
	// blink and blast keep their own motion) and only on the first of a rapid volley, so 0.5 s spears do not
	// restart the motion each time. Rewinding into the hover also keeps the boss airborne through the volley.
	const bool bSpearStage = Stage == EknightCrystalCollapseStage::SpearWarning || Stage == EknightCrystalCollapseStage::Spear;
	if (bSpearStage)
	{
		PlayFlightClip(FMath::Max(SpearSpitTrack - Shot.Formation * SpearSpitRate, 0.f), SpearSpitRate);
		StartSpearPulse(Shot.Formation);
	}
	static const FName ChestSocket(TEXT("chest"));
	Shot.Effect = SpawnEffectAttached(SpearWarningEffect, ChestSocket);
	PlaySoundAttached(SpearWarningSound, Boss->GetMesh(), ChestSocket);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LaunchSpear(FCollapseSpear& Shot)
{
	StopEffect(Shot.Effect);
	Shot.Start = Shot.Position = Chest() + FVector::UpVector * (SpearLength - SpearRadius);
	UpdateSpearPath(Shot);
	Shot.Phase = FCollapseSpear::EPhase::Flying;
	Shot.Age = 0.f;
	if (Shot.Tip.IsValid()) Shot.Sound = PlaySoundAttached(SpearFlySound, Shot.Tip.Get());
	UE_LOG(LogknightAI, Verbose, TEXT("Collapse spear %d: launch."), Shot.Number);
	TurnToward(Shot.End);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpears(float Delta)
{
	const bool bBossReeling = Stage == EknightCrystalCollapseStage::Reflected || Stage == EknightCrystalCollapseStage::Stagger;
	// Launching pauses while the boss reels from a reflected spear; spears already in the air keep flying.
	if (SpearsToLaunch > 0 && !bBossReeling && !(bSpearChained && !Spears.IsEmpty()))
	{
		NextSpearIn -= Delta;
		if (NextSpearIn <= 0.f)
		{
			--SpearsToLaunch;
			SpawnSpear();
			// Every spear flies the same fixed beat, so spacing the launches spaces the impacts. The first spear
			// grows longer than the follow-ups; wait out that difference so the second does not catch up with it.
			NextSpearIn += SpearSpacing;
			if (!bSpearChained && !Spears.IsEmpty()) NextSpearIn += Spears.Last().Formation - FollowupSpearFormation;
		}
	}
	// Index loop: parrying a spear can change the stage but never adds or removes spears here.
	for (int32 Index = Spears.Num() - 1; Index >= 0; --Index)
	{
		if (!UpdateSpear(Spears[Index], Delta))
		{
			Spears.RemoveAt(Index);
		}
	}
	if (Stage == EknightCrystalCollapseStage::SpearWarning &&
	    Spears.ContainsByPredicate([](const FCollapseSpear& Shot) { return Shot.Phase != FCollapseSpear::EPhase::Forming; }))
	{
		SetStage(EknightCrystalCollapseStage::Spear);
	}
	else if (Stage == EknightCrystalCollapseStage::Spear && !HasSpearsLeft())
	{
		SetStage(EknightCrystalCollapseStage::SpearRecovery);
	}
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpear(FCollapseSpear& Shot, float Delta)
{
	using EPhase = FCollapseSpear::EPhase;
	const float Before = Shot.Age;
	Shot.Age += Delta;
	const FVector Previous = Shot.Position;
	// Where the tip points; defaults to the direction of travel.
	FVector Facing = FVector::ZeroVector;
	switch (Shot.Phase)
	{
	case EPhase::Forming:
	{
		Shot.Start = Shot.Position = Chest();
		if (const APawn* Hero = Target()) Shot.End = Hero->GetActorLocation();
		PoseSpearTip(Shot, FVector::UpVector, FMath::Lerp(.15f, 1.f, FMath::Min(Shot.Age / Shot.Formation, 1.f)));
		if (Shot.Age >= Shot.Formation)
		{
			// Keep the frame's overshoot so every spear's beat starts on time, even at a low frame rate.
			const float Overshoot = Shot.Age - Shot.Formation;
			LaunchSpear(Shot);
			Shot.Age = Overshoot;
		}
		return true;
	}
	case EPhase::Flying:
	{
		// Track the approach point until the flash. The final dive keeps that aim.
		const APawn* const Hero = Target();
		const FVector HeroAt = Hero ? Hero->GetActorLocation() : Shot.End - Shot.HoldOffset;
		Shot.End = HeroAt + Shot.HoldOffset;
		constexpr float RushStart = SpearApproachSeconds + SpearAimSeconds;
		float Alpha = 0.f;
		if (Shot.Age < SpearApproachSeconds)
		{
			const float Travel = Shot.Age / SpearApproachSeconds;
			Alpha = 1.f - FMath::Pow(1.f - Travel, 1.5f);
			Shot.Position = SpearPoint(Shot, Alpha);
		}
		else if (Shot.Age < RushStart)
		{
			if (Before < SpearApproachSeconds) Shot.RushFrom = Shot.End;
			Shot.Position = Shot.RushFrom;
			Facing = HeroAt - Shot.Position;
		}
		else
		{
			if (Before < RushStart)
			{
				// The parry cue: a red-white flash and a high crystal ring, always SpearRushSeconds before the hit.
				if (Before < SpearApproachSeconds) Shot.RushFrom = Shot.End;
				Shot.RushTarget = HeroAt;
				// One cue only: the warning starts on the rush, so its glint is the flash and its ring closes on the hit.
				if (Shot.Tip.IsValid())
				{
					FknightAttackWarningSettings Marker;
					Marker.bEnabled = Marker.bParryable = true;
					Marker.Offset = FVector::UpVector * 45.f;
					Marker.EmberScale = .72f;
					if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
					{
						Shot.MarkerId = Warnings->Start(Shot.Tip.Get(), Marker, SpearRushSeconds - (Shot.Age - RushStart));
					}
				}
				UE_LOG(LogknightAI, Verbose, TEXT("Collapse spear %d: flash, rush %.0fcm in %.2fs."), Shot.Number, FVector::Distance(Previous, HeroAt), SpearRushSeconds);
				FlashSpear(Shot);
			}
			// Commit the line on the flash. Keep the parry beat, with most of the travel in its last half.
			Alpha = FMath::Min((Shot.Age - RushStart) / SpearRushSeconds, 1.f);
			Shot.Position = FMath::Lerp(Shot.RushFrom, Shot.RushTarget, Alpha * (.18f + .82f * Alpha));
		}
		FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpear), false, Boss.Get());
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_Destructible);
		if (Shot.Age >= RushStart) Objects.AddObjectTypesToQuery(ECC_Pawn);
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, Previous, Shot.Position, FQuat::Identity, Objects, FCollisionShape::MakeSphere(SpearRadius), Query);
		for (const FHitResult& Contact : Hits)
		{
			if (auto* Player = Cast<APawn>(Contact.GetActor()); Player && Player->IsPlayerControlled())
			{
				// Only the gameplay capsule can receive this strike; sensors and equipped meshes can overlap sooner.
				const ACharacter* Character = Cast<ACharacter>(Player);
				if (Character && Contact.GetComponent() != Character->GetCapsuleComponent()) continue;
				const EknightHitOutcome Outcome = Hit(*Player, SpearDamage, true, Previous);
				UE_LOG(LogknightAI, Verbose, TEXT("Collapse spear %d: reached the player %.2fs after the flash (outcome %d)."), Shot.Number,
					Shot.Age - RushStart, int32(Outcome));
				if (Outcome == EknightHitOutcome::Parried)
				{
					ParrySpear(Shot, Contact.ImpactPoint, Previous);
					return true;
				}
				if (Outcome == EknightHitOutcome::Evaded)
				{
					// Rolled through: keep the current speed and fly on past the player.
					const FVector Step = Shot.Position - Previous;
					Shot.Velocity = Step.GetSafeNormal() * FMath::Max(float(Step.Size()) / FMath::Max(Delta, UE_KINDA_SMALL_NUMBER), SpearPassSpeed);
					Shot.Phase = EPhase::Passing;
					Shot.Age = 0.f;
					break;
				}
				SpawnEffect(SpearImpactEffect, Contact.ImpactPoint);
				PlaySound(SpearImpactSound, Contact.ImpactPoint);
				ShakeAt(Contact.Location, .5f, 600.f);
				FinishSpear(Shot);
				return false;
			}
			const auto* Component = Contact.GetComponent();
			if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
			{
				Shot.Velocity = (Shot.Position - Previous).GetSafeNormal();
				EmbedSpear(Shot, Contact.ImpactPoint, Contact.ImpactNormal);
				return true;
			}
		}
		if (Shot.Phase == EPhase::Flying && Shot.Age >= RushStart && Alpha >= 1.f)
		{
			// Reached the player's last position without contact: carry on along the same line.
			Shot.Velocity = (Shot.Position - Previous).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector) * SpearPassSpeed;
			Shot.Phase = EPhase::Passing;
			Shot.Age = 0.f;
		}
		break;
	}
	case EPhase::Passing:
	{
		Shot.Position += Shot.Velocity * Delta;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpearPass), false, Boss.Get());
		FCollisionObjectQueryParams Surfaces(ECC_WorldStatic);
		Surfaces.AddObjectTypesToQuery(ECC_WorldDynamic);
		Surfaces.AddObjectTypesToQuery(ECC_Destructible);
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, Previous, Shot.Position, FQuat::Identity, Surfaces, FCollisionShape::MakeSphere(SpearRadius), Query);
		for (const FHitResult& Contact : Hits)
		{
			const auto* Component = Contact.GetComponent();
			if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
			{
				Shot.Velocity = Shot.Velocity.GetSafeNormal();
				EmbedSpear(Shot, Contact.ImpactPoint, Contact.ImpactNormal);
				return true;
			}
		}
		if (Shot.Age >= SpearPassSeconds)
		{
			ShatterSpear(Shot.Position, Shot.Velocity.GetSafeNormal());
			SpawnEffect(SpearImpactEffect, Shot.Position);
			FinishSpear(Shot);
			return false;
		}
		break;
	}
	case EPhase::Embedded:
		if (Shot.Age >= SpearEmbedSeconds)
		{
			// Presentation only: a rolled spear never damages the player when it bursts.
			ShatterSpear(Shot.Position, Shot.Velocity);
			SpawnEffect(SpearImpactEffect, Shot.Position);
			PlaySound(SpearReflectSound, Shot.Position);
			FinishSpear(Shot);
			return false;
		}
		return true;
	case EPhase::Returning:
	{
		const float Life = FMath::Clamp(Shot.Age / ReturnSeconds, 0.f, 1.f);
		Shot.Position = SpearPosition = FMath::Lerp(Shot.Start, Chest(), Life);
		if (Shot.Effect.IsValid())
		{
			Shot.Effect->SetWorldLocationAndRotation(Shot.Position, (Chest() - Shot.Start).Rotation());
		}
		if (Life >= 1.f)
		{
			SpearReturned(Shot);
			return false;
		}
		return true;
	}
	}
	if (Facing.IsNearlyZero()) Facing = Shot.Position - Previous;
	PoseSpearTip(Shot, Facing, 1.f);
	if (Shot.Effect.IsValid())
	{
		Shot.Effect->SetWorldLocationAndRotation(Shot.Position, Facing.Rotation());
	}
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ParrySpear(FCollapseSpear& Shot, const FVector& Contact, const FVector& Previous)
{
	// Use the final segment of the curved flight, including its descent around cover.
	FVector Direction = (Previous - Shot.Position).GetSafeNormal();
	if (Direction.IsNearlyZero()) Direction = (Shot.Bend - Previous).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	FinishSpear(Shot);
	ShatterSpear(Contact, Direction);
	SpawnEffect(SpearReflectEffect, Contact);
	PlaySound(SpearReflectSound, Contact);
	ShakeAt(Contact, .6f, 600.f);
	// Only a shard of energy returns to the chest. The shaft breaks at the actual parry contact.
	Shot.Effect = SpawnEffect(SpearEffect, Contact, (Chest() - Contact).Rotation());
	if (Shot.Effect.IsValid()) Shot.Effect->SetWorldScale3D(FVector(SpearEffect.Scale * .45f));
	Shot.Start = Shot.Position = SpearPosition = Contact;
	Shot.Phase = FCollapseSpear::EPhase::Returning;
	Shot.Age = 0.f;
	if (Stage == EknightCrystalCollapseStage::Spear || Stage == EknightCrystalCollapseStage::SpearWarning)
	{
		SetStage(EknightCrystalCollapseStage::Reflected);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SpearReturned(FCollapseSpear& Shot)
{
	SpawnEffect(SpearImpactEffect, Shot.Position);
	PlaySound(SpearImpactSound, Shot.Position);
	FinishSpear(Shot);
	// A spear reflected while the boss breathes or blinks only bursts on the chest; the stagger belongs to a spear volley.
	if (Stage != EknightCrystalCollapseStage::Reflected && Stage != EknightCrystalCollapseStage::Stagger)
	{
		return;
	}
	Playing = StaggerMontage.LoadSynchronous();
	Boss->PlayAnimMontage(Playing, StaggerRate);
	if (Stage == EknightCrystalCollapseStage::Reflected)
	{
		SetStage(EknightCrystalCollapseStage::Stagger);
	}
	else
	{
		// A second reflected spear restarts the stagger instead of stacking another one.
		Age = 0.f;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EmbedSpear(FCollapseSpear& Shot, const FVector& At, const FVector& Normal)
{
	// Lodge the tip slightly into the surface; the pieces later burst back out along the mirrored flight line.
	const FVector Flight = Shot.Velocity.GetSafeNormal(UE_SMALL_NUMBER, -Normal);
	Shot.Position = At + Flight * (SpearRadius * .5f);
	Shot.Velocity = Flight.MirrorByVector(Normal).GetSafeNormal(UE_SMALL_NUMBER, Normal);
	Shot.Phase = FCollapseSpear::EPhase::Embedded;
	Shot.Age = 0.f;
	PoseSpearTip(Shot, Flight, 1.f);
	StopEffect(Shot.Effect);
	StopSound(Shot.Sound);
	PlaySound(SpearImpactSound, At);
	if (Normal.Z >= Boss->GetCharacterMovement()->GetWalkableFloorZ())
	{
		SpawnLoose(RockWaveDebrisEffect, At + Normal * SpearRadius, 1.f);
		constexpr float ShakeRadius = 900.f;
		const APawn* Hero = Target();
		const APlayerController* PC = Hero ? Cast<APlayerController>(Hero->GetController()) : nullptr;
		if (PC && PC->PlayerCameraManager)
		{
			const float Strength = .55f * (1.f - FVector::Dist(At, Hero->GetActorLocation()) / ShakeRadius);
			if (Strength > 0.f)
			{
				PC->PlayerCameraManager->StartCameraShake(SpearGroundShake.LoadSynchronous(), Strength);
			}
		}
	}
	else
	{
		ShakeAt(At, .4f, 1500.f);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FinishSpear(FCollapseSpear& Shot)
{
	if (Shot.MarkerId)
	{
		if (auto* Warnings = UWorld::GetSubsystem<UknightAttackWarningSubsystem>(GetWorld())) Warnings->Stop(Shot.MarkerId);
		Shot.MarkerId = 0;
	}
	if (UStaticMeshComponent* Tip = Shot.Tip.Get()) Tip->DestroyComponent();
	Shot.Tip.Reset();
	StopEffect(Shot.Effect);
	StopSound(Shot.Sound);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearSpears()
{
	for (FCollapseSpear& Shot : Spears)
	{
		FinishSpear(Shot);
	}
	Spears.Reset();
	SpearsToLaunch = 0;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpearPath(FCollapseSpear& Shot) const
{
	// Shot.End comes in as the player's position and leaves as the hold point.
	const FVector HeroAt = Shot.End;
	const FVector ToBoss = (Shot.Start - HeroAt).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpearPath), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	const FCollisionShape Shape = FCollisionShape::MakeSphere(SpearRadius);
	// Approach from alternating sides, then over the top. The hold point must see the player, so swing it
	// around the player until the last straight line is clear of cover.
	const int32 Lane = Shot.Number % 3;
	const float LaneYaw = Lane == 0 ? 0.f : (Lane == 1 ? 55.f : -55.f);
	const float LaneLift = Lane == 0 ? 1.45f : 1.18f;
	Shot.HoldOffset = (ToBoss.RotateAngleAxis(LaneYaw, FVector::UpVector) + FVector::UpVector * LaneLift).GetSafeNormal() * SpearCommitDistance;
	// When the boss stands close, a hold point toward it would sit on its chest and the spear would barely fly.
	constexpr float MinHoldFromBoss = 700.f;
	for (float Swing : {0.f, 30.f, -30.f, 60.f, -60.f, 95.f, -95.f, 140.f, -140.f})
	{
		const FVector Direction = (ToBoss.RotateAngleAxis(LaneYaw + Swing, FVector::UpVector) + FVector::UpVector * LaneLift).GetSafeNormal();
		if (FVector::Dist(HeroAt + Direction * SpearCommitDistance, Shot.Start) < MinHoldFromBoss) continue;
		if (!GetWorld()->SweepTestByChannel(HeroAt + Direction * SpearCommitDistance, HeroAt, FQuat::Identity, ECC_Pawn, Shape, Query))
		{
			Shot.HoldOffset = Direction * SpearCommitDistance;
			break;
		}
	}
	// Pick the elevated aim point at launch. If the natural side lane is off-screen,
	// intersect an upper-screen sightline with the same height and check the dive is clear.
	const APawn* Hero = Target();
	const APlayerController* PC = Hero ? Cast<APlayerController>(Hero->GetController()) : nullptr;
	int32 Width = 0, Height = 0;
	if (PC) PC->GetViewportSize(Width, Height);
	if (Width > 0 && Height > 0)
	{
		FVector2D Screen;
		const bool bVisible = PC->ProjectWorldLocationToScreen(HeroAt + Shot.HoldOffset, Screen)
			&& Screen.X > Width * .1f && Screen.X < Width * .9f && Screen.Y > Height * .1f && Screen.Y < Height * .85f;
		if (!bVisible)
		{
			FVector Eye, Ray;
			const float ScreenX = Lane == 0 ? .5f : (Lane == 1 ? .66f : .34f);
			if (PC->DeprojectScreenPositionToWorld(Width * ScreenX, Height * .2f, Eye, Ray) && Ray.Z > .05)
			{
				const double Along = (HeroAt.Z + Shot.HoldOffset.Z - Eye.Z) / Ray.Z;
				const FVector Aim = Eye + Ray * Along;
				if (Along > 0. && FVector::Dist2D(Aim, HeroAt) <= 4500. && FVector::Dist(Aim, Shot.Start) >= MinHoldFromBoss
					&& !GetWorld()->SweepTestByChannel(Aim, HeroAt, FQuat::Identity, ECC_Pawn, Shape, Query))
				{
					Shot.HoldOffset = Aim - HeroAt;
				}
			}
		}
	}
	Shot.End = HeroAt + Shot.HoldOffset;
	// A vertical departure and an inward tangent at the crest turn the shaft into the dive.
	const float Lift = FMath::Clamp(float(FVector::Dist2D(Shot.Start, Shot.End)) * .46f, 550.f, 1250.f);
	constexpr int32 Steps = 24;
	for (float Scale : {1.f, .72f, .48f, 1.3f})
	{
		Shot.Bend = Shot.Start + FVector::UpVector * (Lift * Scale);
		Shot.Turn = Shot.End + Shot.HoldOffset.GetSafeNormal() * (Lift * Scale);
		bool bBlocked = false;
		FVector From = Shot.Start;
		for (int32 I = 1; I <= Steps && !bBlocked; ++I)
		{
			const FVector To = SpearPoint(Shot, float(I) / Steps);
			bBlocked = GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Pawn, Shape, Query);
			From = To;
		}
		if (!bBlocked) return;
	}
	// If every route is obstructed, the live sweep embeds the spear in the first obstacle.
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FlashSpear(const FCollapseSpear& Shot)
{
	const FVector At = Shot.Position;
	// The warning marker adds its own glint here; this is the red burst under it.
	// NS_Hit_Fire_Once uses SoftTofu scalability (0.3/0.6/1.0/1.0), so compensate at Q0/Q1
	// so the critical parry timing flash never washes out during Low settings.
	const int32 Quality = EffectsQualityLevel();
	if (Quality >= 2)
	{
		SpawnEffect(SpearFlashEffect, At);
	}
	else if (Quality == 1)
	{
		FknightCollapseEffect Boosted = SpearFlashEffect;
		Boosted.Scale *= 1.22f;
		if (UNiagaraComponent* Flash = SpawnEffect(Boosted, At))
		{
			Flash->SetAllowScalability(false);
		}
	}
	else
	{
		FknightCollapseEffect Primary = SpearFlashEffect;
		Primary.Scale *= 1.45f;
		if (UNiagaraComponent* FlashA = SpawnEffect(Primary, At))
		{
			FlashA->SetAllowScalability(false);
		}
		FknightCollapseEffect Mirror = SpearFlashEffect;
		Mirror.Scale *= 1.35f;
		if (UNiagaraComponent* FlashB = SpawnEffect(Mirror, At, FRotator(0.f, 180.f, 0.f)))
		{
			FlashB->SetAllowScalability(false);
		}
	}
	// A high crystal ring on the parry beat, so the timing can be heard as well as seen.
	if (UAudioComponent* Cue = PlaySound(SpearReflectSound, At))
	{
		Cue->SetPitchMultiplier(1.9f);
		Cue->SetVolumeMultiplier(.8f);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PoseSpearTip(const FCollapseSpear& Shot, const FVector& Direction, float Growth) const
{
	UStaticMeshComponent* Tip = Shot.Tip.Get();
	if (!Tip || Direction.IsNearlyZero()) return;
	const FVector Axis = Direction.GetSafeNormal();
	const FBox Bounds = Tip->GetStaticMesh()->GetBoundingBox();
	const FVector Extent = Bounds.GetExtent();
	const double WidthScale = 47. / FMath::Max(1., FMath::Max(Extent.X, Extent.Y));
	const double LengthScale = SpearLength / FMath::Max(1., Extent.Z * 2.);
	const FVector Scale = FVector(WidthScale, WidthScale, LengthScale) * Growth;
	// The forming mesh grows out of the chest. In flight its chipped point rides the leading face of the swept sphere.
	const double Lead = Shot.Phase == FCollapseSpear::EPhase::Forming ? SpearLength : SpearRadius;
	const FQuat Rotation = FRotationMatrix::MakeFromZ(Axis).ToQuat();
	const FVector LocalTip(0., 0., Bounds.Max.Z);
	const FVector Origin = Shot.Position + Axis * (Lead * Growth) - Rotation.RotateVector(LocalTip * Scale);
	Tip->SetWorldTransform(FTransform(Rotation, Origin, Scale));
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ShatterSpear(const FVector& At, const FVector& Direction)
{
	// The pieces are adjacent cuts of the projectile. Only the first mesh carries its point.
	const FVector FanAxis = FRotationMatrix::MakeFromX(Direction).GetUnitAxis(EAxis::Z);
	const int32 Quality = EffectsQualityLevel();
	const int32 MaxShards = Quality >= 3 ? SpearShardMeshes.Num() : (Quality == 2 ? 4 : (Quality == 1 ? 3 : 2));
	const int32 ShardLimit = FMath::Min(SpearShardMeshes.Num(), MaxShards);
	for (int32 Index = 0; Index < ShardLimit; ++Index)
	{
		UStaticMesh* Mesh = SpearShardMeshes[Index].LoadSynchronous();
		if (!Mesh) continue;
		// Tip travels farthest; shaft and heel pairs peel away on either side.
		const float Fan = ((Index + 1) / 2) * (Index % 2 ? -21.f : 21.f);
		const FVector Out = Direction.RotateAngleAxis(Fan, FanAxis);
		const float Speed = 940.f - 55.f * Index;
		auto* Piece = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Piece->SetStaticMesh(Mesh);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		FRotator Pose = Out.Rotation();
		Pose.Roll = 38.f - 18.f * Index;
		Piece->SetWorldTransform(FTransform(Pose, At, FVector(.62f, .74f, 1.6f)));
		Piece->RegisterComponent();
		FSpearFragment& Fragment = SpearFragments.AddDefaulted_GetRef();
		Fragment.Mesh = Piece;
		Fragment.Velocity = Out * Speed;
		Fragment.Spin = (Index % 2 ? -1.f : 1.f) * (150.f + 30.f * Index);
		Fragment.bCanBounce = Quality >= 2 && Index >= 3;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearSpearFragments()
{
	for (auto& Piece : SpearFragments)
	{
		if (Piece.Mesh.IsValid()) Piece.Mesh->DestroyComponent();
	}
	SpearFragments.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpearFragments(float Delta)
{
	if (SpearFragments.IsEmpty()) return;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseFragment), false, Boss.Get());
	FCollisionObjectQueryParams Surfaces(ECC_WorldStatic);
	Surfaces.AddObjectTypesToQuery(ECC_Destructible);
	const float MaxRestAge = EffectsQualityLevel() <= 1 ? .35f : .9f;
	for (int32 Index = SpearFragments.Num() - 1; Index >= 0; --Index)
	{
		FSpearFragment& Piece = SpearFragments[Index];
		UStaticMeshComponent* Mesh = Piece.Mesh.Get();
		Piece.Age += Delta;
		if (!Mesh || Piece.Age >= 3.f || Piece.RestAge >= MaxRestAge)
		{
			if (Mesh) Mesh->DestroyComponent();
			SpearFragments.RemoveAtSwap(Index);
			continue;
		}
		if (Piece.bLanded)
		{
			Piece.RestAge += Delta;
			continue;
		}
		const FVector From = Mesh->GetComponentLocation();
		const FVector Gravity(0., 0., -1500.);
		const FVector To = From + Piece.Velocity * Delta + Gravity * (.5f * Delta * Delta);
		Piece.Velocity += Gravity * Delta;
		const float Thickness = Mesh->GetStaticMesh()->GetBounds().BoxExtent.Z * Mesh->GetComponentScale().Z;
		FHitResult Hit;
		if (GetWorld()->SweepSingleByObjectType(Hit, From, To, FQuat::Identity,
			Surfaces, FCollisionShape::MakeSphere(Thickness), Query))
		{
			const FVector Normal = Hit.ImpactNormal;
			Mesh->SetWorldLocation(Hit.ImpactPoint + Normal * (Thickness + .2f));
			if (Piece.bCanBounce || Normal.Z < .5f)
			{
				Piece.Velocity = Piece.Velocity.MirrorByVector(Normal) * .22f;
				Piece.bCanBounce = false;
				continue;
			}
			Mesh->SetWorldRotation(FRotationMatrix::MakeFromZX(Normal, Mesh->GetForwardVector()).ToQuat());
			Piece.bLanded = true;
			continue;
		}
		Mesh->SetWorldLocation(To);
		Mesh->AddLocalRotation(FRotator(Piece.Spin * Delta, 0.f, Piece.Spin * .45f * Delta));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AfterSpear()
{
	const bool bLastCycle = SweepNumber >= LastCycleSweep;
	++SweepNumber;
	if (!WarnBlink(bLastCycle))
	{
		FinishPattern();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FGroundDebris::SetTravel(float Travel) const
{
	for (auto Lane : {Gravel, Dust})
		if (Lane.IsValid()) Lane->SetCustomPrimitiveDataFloat(0, Travel);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FGroundDebris::Clear()
{
	if (Gravel.IsValid()) Gravel->DestroyComponent();
	if (Dust.IsValid()) Dust->DestroyComponent();
	Gravel.Reset();
	Dust.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PlaceGroundDebris(FGroundDebris& Debris, const FVector& Start,
	const FVector& End, float Flight, FVector2D Scale) const
{
	const FVector Span = End - Start;
	const FVector Direction = Span.GetSafeNormal2D();
	const FVector Mid = (Start + End) * .5;
	FVector Ground;
	const FVector Bend = GroundAt(Mid, Ground) ? FVector::UpVector * (4. * (Ground.Z - Mid.Z)) : FVector::ZeroVector;
	// The two baked particle meshes share a 2400 cm axis and a world-space travel direction.
	const auto MakeLane = [&](UStaticMesh* Mesh)
	{
		auto* Lane = NewObject<USplineMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Lane->SetMobility(EComponentMobility::Movable);
		Lane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Lane->SetGenerateOverlapEvents(false);
		Lane->SetCanEverAffectNavigation(false);
		Lane->SetCastShadow(false);
		Lane->SetStaticMesh(Mesh);
		Lane->SetBoundaryMin(0.f, false);
		Lane->SetBoundaryMax(2400.f, false);
		Lane->SetStartScale(Scale, false);
		Lane->SetEndScale(Scale, false);
		Lane->SetStartAndEnd({}, Span + Bend, Span, Span - Bend, false);
		Lane->SetWorldLocation(Start);
		Lane->SetCustomPrimitiveDataFloat(0, -2.f);
		Lane->SetCustomPrimitiveDataFloat(1, Flight);
		Lane->SetCustomPrimitiveDataFloat(2, Direction.X);
		Lane->SetCustomPrimitiveDataFloat(3, Direction.Y);
		Lane->RegisterComponent();
		return Lane;
	};
	Debris.Gravel = MakeLane(PressureGravelMesh.Get());
	if (EffectsQualityLevel() >= 1)
	{
		Debris.Dust = MakeLane(PressureDustMesh.Get());
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartCoverDebris(const APawn& Hero)
{
	FVector Feet;
	const auto* Movement = Hero.GetMovementComponent();
	if (!Movement || !GroundAt(Hero.GetActorLocation(), Feet) || CoverFor(Hero)) return;
	const float TimeToBlast = BlinkArrivalSeconds + BlastChargeSeconds - Age +
		(Stage == EknightCrystalCollapseStage::Overload ? OverloadSeconds : 0.f);
	const double RunBudget = Movement->GetMaxSpeed() * TimeToBlast;
	double BestDistance = RunBudget;
	FVector Toe = Feet;
	for (const auto& Weak : Pillars)
	{
		auto* Rock = Weak.Get();
		if (!Rock || !Rock->IsCover() || Rock->GetCollapseBlocksLeft() <= 0) continue;
		const FVector Base = Rock->GetActorLocation();
		const double Distance = FVector::Dist2D(Base, Feet);
		if (Distance >= BestDistance) continue;
		// Budget the run to the sheltered side, not just to the face the player can see.
		const FVector Away = (Base - Boss->GetActorLocation()).GetSafeNormal2D();
		const FVector Behind = Base + Away * (Rock->GetCoverRadius() + Hero.GetSimpleCollisionRadius());
		FVector Shelter, GroundToe;
		double PathLength = 0.;
		if (!GroundAt(Behind, Shelter) || UNavigationSystemV1::GetPathLength(GetWorld(), Feet, Shelter, PathLength) != ENavigationQueryResult::Success ||
			PathLength > RunBudget) continue;
		const FVector Toward = (Base - Feet).GetSafeNormal2D();
		if (!GroundAt(Base - Toward * Rock->GetCoverRadius(), GroundToe)) continue;
		// Do not draw the short cue through intervening walls or another pillar.
		FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseCoverDebris), false, &Hero);
		Query.AddIgnoredActor(Rock);
		const FVector Lift = FVector::UpVector * Hero.GetSimpleCollisionHalfHeight();
		if (GetWorld()->LineTraceTestByChannel(Feet + Lift, GroundToe + Lift, ECC_Pawn, Query)) continue;
		BestDistance = Distance;
		CoverDebrisTarget = Rock;
		Toe = GroundToe;
	}
	if (CoverDebrisTarget.IsValid() && PressureGravelMesh.Get() && PressureDustMesh.Get())
	{
		PlaceGroundDebris(CoverDebris, Feet, Toe, DebrisFlight, FVector2D(.28, .65));
		CoverDebrisAge = 0.f;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateCoverDebris(float Delta)
{
	if (APawn* Hero = PendingRoll.Get())
	{
		const auto* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Hero);
		if (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Rolling)) return;
		PendingRoll.Reset();
		if (Stage == EknightCrystalCollapseStage::Overload || Stage == EknightCrystalCollapseStage::BlastWarning)
			StartCoverDebris(*Hero);
	}
	if (!CoverDebris.Gravel.IsValid()) return;
	CoverDebrisAge += Delta;
	if (CoverDebrisAge >= CoverDebrisSeconds || !CoverDebrisTarget.IsValid() || !CoverDebrisTarget->IsCover() ||
		CoverDebrisTarget->GetCollapseBlocksLeft() <= 0)
	{
		CoverDebris.Clear();
		CoverDebrisTarget.Reset();
		return;
	}
	CoverDebris.SetTravel((CoverDebrisAge / CoverDebrisSeconds) * (1.f + DebrisFade / DebrisFlight));
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StartOverloadGround()
{
	auto* WaveMaterial = bUsePressureFront ? nullptr : OverloadWaveMaterial.LoadSynchronous();
	auto* Gravel = bUsePressureFront ? PressureGravelMesh.LoadSynchronous() : nullptr;
	auto* Dust = bUsePressureFront ? PressureDustMesh.LoadSynchronous() : nullptr;
	auto* VeinMaterial = (bUsePressureFront ? PressureFaultMaterial : OverloadVeinMaterial).LoadSynchronous();
	auto* ConduitMesh = OverloadConduitMesh.LoadSynchronous();
	if (!ensure((bUsePressureFront ? (Gravel && Dust) : !!WaveMaterial) && VeinMaterial && ConduitMesh)) return;

	auto* Conduit = NewObject<UStaticMeshComponent>(Boss.Get());
	Conduit->SetStaticMesh(ConduitMesh);
	Conduit->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Conduit->SetCanEverAffectNavigation(false);
	Conduit->SetCastShadow(false);
	Conduit->RegisterComponent();
	OverloadConduit = Conduit;

	for (int32 Index = 0; Index < Pillars.Num(); ++Index)
	{
		auto* Rock = Pillars[Index].Get();
		if (!Rock || !Rock->IsCover()) continue;
		auto* Surface = Cast<UStaticMeshComponent>(Rock->GetRootComponent());
		if (!Surface) continue;
		const FVector Base = PillarLocations[Index];
		const FVector Direction = (Base - BlinkDestination).GetSafeNormal2D();
		const float Distance = FVector::Dist2D(BlinkDestination, Base);
		auto& State = OverloadPillars.Emplace_GetRef();
		State.Rock = Rock;
		State.Surface = Surface;
		State.ContactTime = BlastChargeSeconds * (Index + 1) / (Pillars.Num() + 1);
		// Use the near face at ground level, including differently tilted embedded rocks.
		const FVector Toe = Base + FVector::UpVector * 20.f;
		FHitResult Contact;
		const bool bHit = Surface->LineTraceComponent(Contact, Toe - Direction * Distance, Toe,
			FCollisionQueryParams(SCENE_QUERY_STAT(OverloadPillarFoot), true));
		const float Reach = bHit ? FVector::Dist2D(BlinkDestination, Contact.ImpactPoint) : Distance - Rock->GetCoverRadius();
		if (bUsePressureFront)
		{
			const FVector End = bHit ? Contact.ImpactPoint - FVector::UpVector * 20. : Base - Direction * Rock->GetCoverRadius();
			PlaceGroundDebris(State.Debris, BlinkDestination, End, FMath::Min(.72f, State.ContactTime), FVector2D(1., 1.));
		}
		else
		{
			auto* Decal = UGameplayStatics::SpawnDecalAtLocation(this, WaveMaterial,
				FVector(250.f + FMath::Abs(Base.Z - BlinkDestination.Z), Distance * .68f, Distance * .68f), (Base + BlinkDestination) * .5, FRotator(-90, 0, 0));
			if (!Decal) continue;
			Decal->SetFadeScreenSize(0.f);
			State.Wave = Decal;
			auto* Ripple = Decal->CreateDynamicMaterialInstance();
			Ripple->SetVectorParameterValue(TEXT("Source"), FLinearColor(BlinkDestination));
			Ripple->SetVectorParameterValue(TEXT("Heading"), FLinearColor(Direction));
			Ripple->SetScalarParameterValue(TEXT("Reach"), FMath::Max(1.f, Reach));
			State.Ripple = Ripple;
		}
		auto* Veins = UMaterialInstanceDynamic::Create(VeinMaterial, Rock);
		State.PreviousOverlay.Reset(Surface->GetOverlayMaterial());
		Veins->SetVectorParameterValue(TEXT("Foot"), FLinearColor(Base));
		if (bUsePressureFront)
			Veins->SetVectorParameterValue(TEXT("CrossSlope"), FLinearColor(FVector(-Direction.Y, Direction.X, 0.)));
		Veins->SetScalarParameterValue(TEXT("Height"), FMath::Max(1., Surface->Bounds.Origin.Z + Surface->Bounds.BoxExtent.Z - Base.Z));
		Surface->SetOverlayMaterial(Veins);
		State.Veins = Veins;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateOverloadGround(float ChargeAge)
{
	if (auto* Conduit = OverloadConduit.Get())
	{
		const FVector Chest = Boss->GetMesh()->GetSocketLocation(TEXT("chest"));
		const FVector Span = Chest - BlinkDestination;
		Conduit->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Span).ToQuat(), BlinkDestination, FVector(1., 1., Span.Length() / 100.)));
		const float Feed = bUsePressureFront
			? FMath::Lerp(1.85f, .48f, FMath::SmoothStep(.06f, .25f, ChargeAge))
			: FMath::Clamp(ChargeAge / .18f, 0.f, 1.f);
		Conduit->SetCustomPrimitiveDataFloat(0, Feed);
	}
	for (auto& State : OverloadPillars)
	{
		const bool bLive = State.Rock.IsValid() && State.Rock->IsCover();
		const float Flight = FMath::Min(.72f, State.ContactTime);
		const float Travel = (ChargeAge - State.ContactTime) / Flight + 1.f;
		State.Debris.SetTravel(bLive ? Travel : -2.f);
		if (auto* Wave = State.Ripple.Get())
			Wave->SetScalarParameterValue(TEXT("Travel"), bLive ? Travel : -1.f);
		if (auto* Veins = State.Veins.Get())
		{
			const float ClimbTime = FMath::Min(bUsePressureFront ? .42f : .60f, BlastChargeSeconds - State.ContactTime - .05f);
			Veins->SetScalarParameterValue(TEXT("Rise"), bLive ? FMath::Clamp((ChargeAge - State.ContactTime) / ClimbTime, 0.f, 1.f) : 0.f);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopOverloadGround()
{
	if (auto* Conduit = OverloadConduit.Get()) Conduit->DestroyComponent();
	OverloadConduit.Reset();
	for (auto& State : OverloadPillars)
	{
		if (auto* Wave = State.Wave.Get()) Wave->DestroyComponent();
		State.Debris.Clear();
		auto* Surface = State.Surface.Get();
		if (Surface)
		if (Surface && Surface->GetOverlayMaterial() == State.Veins.Get())
			Surface->SetOverlayMaterial(State.PreviousOverlay.Get());
	}
	OverloadPillars.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BeginBlast()
{
	// Sound returns on the blast itself.
	EndSilence();
	SetStage(EknightCrystalCollapseStage::Blast);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (Player && !CoverFor(*Player))
		{
			Hit(*Player, 24.f, false, Boss->GetActorLocation());
		}
	}
	// The overload consumes the pillars that sheltered the player.
	for (auto& Rock : Pillars)
	{
		if (Rock.IsValid() && Rock->IsCover())
		{
			BreakPillar(*Rock);
			Rock->Crumble();
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FinishPattern()
{
	if (Boss.IsValid() && Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		SetStage(EknightCrystalCollapseStage::Collapse);
		Boss->FinishFinalUltimate();
	}
	K2_EndAbility();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Step()
{
	if (!Boss.IsValid() || !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTime) * Boss->CustomTimeDilation;
	LastTime = Now;
	if (Delta <= 0.f)
	{
		return;
	}
	UpdateSpearFragments(Delta);
	UpdateSpears(Delta);
	UpdateSpearPulse(Delta);
	UpdateStorm(Delta);
	UpdateTurn(Delta);
	UpdateFallingCrystals(Delta);
	UpdateNewPillars(Delta);
	UpdateGroundFire(Delta);
	UpdateSpikeRings(Delta);
	UpdateCoverDebris(Delta);
	CoverFeltCooldown = FMath::Max(CoverFeltCooldown - Delta, 0.f);
	if (BurnEdgeLeft > 0.f)
	{
		BurnEdgeLeft = FMath::Max(BurnEdgeLeft - Delta, 0.f);
		const float Burn = BurnEdgeLeft / .9f;
		AknightPlayerCameraManager::ForEachLocalCamera(this, [Burn](AknightPlayerCameraManager& Camera)
		{
			Camera.HoldStatusEdge(FLinearColor(1.f, .32f, .05f), Burn * Burn);
		});
	}
	UpdateMood(Delta);
	const float Before = Age;
	Age += Delta;
	if (Stage == EknightCrystalCollapseStage::BreathReady || Stage == EknightCrystalCollapseStage::Overload)
	{
		UpdateBlinkArrival();
	}
	switch (Stage)
	{
	case EknightCrystalCollapseStage::Absorb:
	{
		const float Gather = FMath::Clamp(Age / GatherSeconds, 0.f, 1.f);
		const FVector End = Chest();
		for (const auto& Shard : AbsorbShards)
		{
			if (Shard.Value.IsValid())
			{
				Shard.Value->SetWorldLocation(FMath::Lerp(Shard.Key, End, FMath::SmoothStep(0.f, 1.f, Gather))
					+ FVector::UpVector * (350.f * FMath::Sin(PI * Gather)));
			}
		}
		if (Before < GatherSeconds && Age >= GatherSeconds)
		{
			ClearAbsorbShards();
			Charge = SpawnEffectAttached(BlastChargeEffect, TEXT("chest"));
			// The wings burst open as the last crystal is swallowed.
			ShakeAt(Chest(), .7f, 6000.f);
		}
		if (Age >= AbsorbSeconds - UE_KINDA_SMALL_NUMBER)
		{
			StopEffect(Charge);
			FormPillars();
			SetStage(EknightCrystalCollapseStage::PillarWarning);
		}
		break;
	}
	case EknightCrystalCollapseStage::PillarWarning:
	{
		if (Before < LaunchAt && Age >= LaunchAt) LaunchPillars();
		const float Alpha = Age >= ImpactAt - UE_KINDA_SMALL_NUMBER ? 1.f : FMath::Clamp((Age - LaunchAt) / (ImpactAt - LaunchAt), 0.f, 1.f);
		for (auto& Rock : Pillars)
		{
			if (Rock.IsValid()) Rock->AdvanceCollapsePillar(Alpha);
		}
		if (Alpha >= 1.f)
		{
			// Five pillars slam down at once; the one beside the player hits hardest.
			float Nearest = MAX_flt;
			FVector Closest = Layout;
			if (const APawn* Hero = Target())
			{
				for (const FVector& Point : PillarLocations)
				{
					const float Distance = float(FVector::Dist(Point, Hero->GetActorLocation()));
					if (Distance < Nearest)
					{
						Nearest = Distance;
						Closest = Point;
					}
				}
			}
			ShakeAt(Closest, .9f, 3500.f);
			SetStage(EknightCrystalCollapseStage::Rise);
		}
		break;
	}
	case EknightCrystalCollapseStage::Rise:
		if (Age >= AfterImpactSeconds - UE_KINDA_SMALL_NUMBER)
		{
			SweepNumber = 1;
			if (!WarnBlink(false))
			{
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::BlinkWarning:
		UpdateBlinkDeparture();
		if (Age >= BlinkWarningSeconds - (bCenterBlink ? UE_KINDA_SMALL_NUMBER : 0.f))
		{
			Blink();
		}
		break;
	case EknightCrystalCollapseStage::BreathReady:
		if (const APawn* Tracked = TrackedBreathTarget.Get())
		{
			BreathYaw = (Tracked->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw;
			Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
		}
		else if (const APawn* Hero = Target(); SweepNumber == 1 && Hero)
		{
			const float Glare = (Hero->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw;
			const float TurnStart = SweepWindupSeconds(SweepNumber) - BreathTurnLead;
			const float Turn = FMath::SmoothStep(0.f, 1.f, (Age - TurnStart) / BreathTurnSeconds);
			const float FirstLane = AimYaw - HalfSweep;
			Boss->SetActorRotation(FRotator(0, Glare + FMath::FindDeltaAngleDegrees(Glare, FirstLane) * Turn, 0));
		}
		if (Before < BlinkArrivalSeconds && Age >= BlinkArrivalSeconds)
		{
			Charge = SpawnEffectAttached(bRageBreath ? BreathChargeRageEffect : BreathChargeEffect, BreathSocket);
			ChargeAudio = PlaySoundAttached(BreathChargeSound, Boss->GetMesh(), BreathSocket);
		}
		if (UNiagaraComponent* Glow = Charge.Get())
		{
			// The mouth glow swells through the inhale so the coming breath reads from across the arena.
			const float Fill = FMath::Clamp((Age - BlinkArrivalSeconds) / (SweepWindupSeconds(SweepNumber) - BlinkArrivalSeconds), 0.f, 1.f);
			Glow->SetWorldScale3D(FVector(FMath::Lerp(1.f, 2.6f, Fill * Fill)));
			// The charge rises in pitch and swells with the glow.
			if (UAudioComponent* Audio = ChargeAudio.Get())
			{
				Audio->SetPitchMultiplier(FMath::Lerp(.85f, 1.45f, Fill));
				Audio->SetVolumeMultiplier(FMath::Lerp(.8f, 1.4f, Fill));
			}
		}
		if (Age >= SweepWindupSeconds(SweepNumber))
		{
			StopBreathWarning();
			// The flame now draws the path itself; let the marks burn out under it.
			ClearBreathPath(.6f);
			if (!TrackedBreathTarget.IsValid()) Boss->SetActorRotation(FRotator(0, AimYaw - HalfSweep, 0));
			SetStage(EknightCrystalCollapseStage::Sweep);
		}
		break;
	case EknightCrystalCollapseStage::Sweep:
		Sweep(Before);
		break;
	case EknightCrystalCollapseStage::SweepRecovery:
		if (Age >= SweepRecoverySeconds)
		{
			// The spear and overload reuse the remaining flight motion at its authored speed.
			if (UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance(); Anim && Playing && Anim->Montage_IsPlaying(Playing))
			{
				Anim->Montage_SetPlayRate(Playing, 1.f);
			}
			// Act 1 follows its sweep with single spears; each pressure cycle ends with a rapid volley.
			if (SweepNumber < FirstCycleSweep)
			{
				StartSpearVolley(SingleSpears, SingleSpearGap, true);
			}
			else
			{
				StartSpearVolley(RapidSpears, RapidSpearSpacing / CycleSpeed(SweepNumber), false);
			}
		}
		break;
	// SpearWarning and Spear advance in UpdateSpears: spears fly independently of the stage clock.
	case EknightCrystalCollapseStage::SpearRecovery:
		if (Age >= SpearRecoverySeconds)
		{
			AfterSpear();
		}
		break;
	case EknightCrystalCollapseStage::Reflected:
		// The returning spear moves the stage on when it reaches the chest; this only guards against a lost spear.
		if (Age >= ReturnSeconds + .3f)
		{
			SetStage(EknightCrystalCollapseStage::Stagger);
		}
		break;
	case EknightCrystalCollapseStage::Stagger:
		if (Age >= StaggerSeconds)
		{
			if (HasSpearsLeft())
			{
				SetStage(EknightCrystalCollapseStage::Spear);
			}
			else
			{
				AfterSpear();
			}
		}
		break;
	case EknightCrystalCollapseStage::Overload:
		if (Before < SlamPlayAt && Age >= SlamPlayAt)
		{
			// Rear up and slam: the forefeet strike the ground exactly as the first ring leaves.
			PlayMontageClip(SlamMontage.LoadSynchronous(), SlamTrackStart, SlamRate);
		}
		if (Before < OverloadSlamAt && Age >= OverloadSlamAt)
		{
			StopEffect(Charge);
			StartSpikeRing(RingSpeed);
			// The rock wave itself draws the ring; the slam point only bursts with dust and crumbling rock.
			SpawnLoose(RockWaveDustEffect, SpikeRings.Last().Center, 3.f);
			SpawnLoose(RockWaveDebrisEffect, SpikeRings.Last().Center, 2.5f);
			PlaySound(SlamSound, SpikeRings.Last().Center);
			ShakeAt(SpikeRings.Last().Center, 1.3f, 8000.f);
		}
		if (Age >= OverloadSeconds)
		{
			SetStage(EknightCrystalCollapseStage::BlastWarning);
		}
		break;
	case EknightCrystalCollapseStage::BlastWarning:
	{
		// Accumulating float deltas can otherwise defer an exact beat until the next timer tick.
		const float PreviousBeat = Before + UE_KINDA_SMALL_NUMBER;
		const float CurrentBeat = Age + UE_KINDA_SMALL_NUMBER;
		if (PreviousBeat < BlinkArrivalSeconds && CurrentBeat >= BlinkArrivalSeconds)
		{
			Charge = SpawnEffectAttached(BlastChargeEffect, TEXT("chest"));
			PlaySound(BlastRiseSound, Center);
			if (bUseGroundOverload) StartOverloadGround();
		}
		if (OverloadConduit.IsValid())
		{
			UpdateOverloadGround(CurrentBeat - BlinkArrivalSeconds);
		}
		else
		{
			// The legacy presentation lights the whole pillar at its original cue.
			for (int32 Index = 0; Index < Pillars.Num(); ++Index)
			{
				const float CueTime = BlinkArrivalSeconds + BlastChargeSeconds * (Index + 1) / (Pillars.Num() + 1);
				if (PreviousBeat < CueTime && CurrentBeat >= CueTime && Pillars[Index].IsValid() && Pillars[Index]->IsCover())
				{
					Pillars[Index]->LightCollapsePillar();
				}
			}
		}
		if (CurrentBeat >= BlinkArrivalSeconds + BlastChargeSeconds - .5f)
		{
			StartSilence();
		}
		if (CurrentBeat >= BlinkArrivalSeconds + BlastChargeSeconds)
		{
			BeginBlast();
		}
		break;
	}
	case EknightCrystalCollapseStage::Blast:
		if (Age >= .35f)
		{
			FinishPattern();
		}
		break;
	default:
		break;
	}
#if ENABLE_DRAW_DEBUG
	if (Boss.IsValid() && knightMonsterDebug::ShouldDrawAttacks())
	{
		if (Stage == EknightCrystalCollapseStage::BlinkWarning)
		{
			DrawDebugSphere(GetWorld(), BlinkDestination, 140.f, 20, FColor::Purple, false, 0.f);
		}
		if (Stage == EknightCrystalCollapseStage::PillarWarning)
		{
			for (const FVector& Point : PillarLocations)
			{
				DrawDebugSphere(GetWorld(), Point, 150.f, 16, FColor::Cyan, false, 0.f);
			}
		}
		if (Stage == EknightCrystalCollapseStage::Sweep)
		{
			DrawDebugLine(GetWorld(), Chest(), Chest() + FRotator(0, BreathYaw, 0).Vector() * 6000.f, FColor::Purple, false, 0.f, 0, 8.f);
		}
		for (const FCollapseSpear& Shot : Spears)
		{
			DrawDebugSphere(GetWorld(), Shot.Position, SpearRadius, 12, FColor::Purple, false, 0.f);
		}
	}
#endif
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo Activation, bool bReplicateEnd, bool bCancelled)
{
	if (!IsEndAbilityValid(Handle, Info))
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(Clock);
	}
	StopPresentation();
	if (bCancelled && bBlasted) RestoreBodyOverlay();
	if (Boss.IsValid() && Playing)
	{
		Boss->StopAnimMontage(Playing);
	}
	for (auto& Rock : Pillars)
	{
		if (Rock.IsValid())
		{
			Rock->Destroy();
		}
	}
	for (auto& Rock : Absorbed)
	{
		if (Rock.IsValid())
		{
			Rock->SetCollapseAbsorbed(false);
		}
	}
	Pillars.Reset();
	Absorbed.Reset();
	Blocked.Reset();
	Contacts.Reset();
	Playing = nullptr;
	Boss.Reset();
	TrackedBreathTarget.Reset();
	SetStage(EknightCrystalCollapseStage::Inactive);
	Super::EndAbility(Handle, Info, Activation, bReplicateEnd, bCancelled);
	if (bBlasted && !EndingEffects.IsEmpty())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(EndingCleanupTimer, this, &ThisClass::FadeEndingEffects, 2.0f, false);
		}
	}
}
