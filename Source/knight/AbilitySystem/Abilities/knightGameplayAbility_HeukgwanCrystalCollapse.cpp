#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Raid/knightRaidGameMode.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Components/AudioComponent.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/AssetManager.h"
#include "Components/SkeletalMeshComponent.h"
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
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include "knight.h"

namespace
{
constexpr int32 PillarCount = 5;
// Act 1: absorb while crystals rain down, then the pillars land (one near the player) and the first sweep follows at once.
constexpr float AbsorbSeconds = 2.f;
constexpr float GatherSeconds = 1.6f;
constexpr float LaunchAt = .35f;
constexpr float ImpactAt = 1.f;
constexpr float AfterImpactSeconds = .3f;
// L_Raid03: the first flight montage reaches 1,890 cm from the capsule axis with its wings open.
constexpr float FirstBreathWingClearance = 2200.f;
// When no clear ground is near the player, a closer landing may brush a pillar with a wingtip instead of breathing from across the arena.
constexpr float FirstBreathNearClearance = 1200.f;
constexpr float HalfSweep = 100.f;
constexpr float FirstSweepSeconds = 2.2f;
constexpr float CycleSweepSeconds = 2.f;
// The last pressure cycle sweeps there and back; each pass is this long before the cycle speed-up.
constexpr float ReturnSweepPassSeconds = 1.6f;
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

float SweepAngle(float Time, float Duration, bool bReturn)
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
constexpr float BlinkWarningSeconds = 1.f;
constexpr float BlinkArrivalSeconds = .2f;
// Act 3: a slam spreads two spike rings (roll them), then the big blast charges while spears and crystals still fly.
constexpr float BlastChargeSeconds = 4.f;
constexpr float OverloadSlamAt = 3.f;
constexpr float SecondRingDelay = .6f;
constexpr float OverloadSeconds = OverloadSlamAt + SecondRingDelay + .6f;
constexpr float SlamTrackStart = .7f;
constexpr float SlamTrackImpact = 2.9f;
constexpr float SlamRate = 1.2f;
constexpr float SlamPlayAt = OverloadSlamAt - (SlamTrackImpact - SlamTrackStart) / SlamRate;
constexpr float RingSpeed = 3000.f;
constexpr float SecondRingSpeed = 3600.f;
constexpr float RingMaxRadius = 6500.f;
constexpr float RingDamage = 16.f;
constexpr float SpikeStep = 400.f;
constexpr float SpikeLife = .35f;
constexpr float BlastTrackStart = 8.4f;
constexpr float BlastRate = 1.2f;
constexpr float FirstSweepInhaleSeconds = 1.5f;
constexpr float CycleInhaleSeconds = 1.4f;

float SweepWindupSeconds(int32 SweepNumber)
{
	return BlinkArrivalSeconds + (SweepNumber < FirstCycleSweep ? FirstSweepInhaleSeconds : CycleInhaleSeconds / CycleSpeed(SweepNumber));
}

// Flight clips cut from the BlinkBack montage track (its authored rate is 1.25): crouch and take off, hover,
// inhale, then breathe downward from 3.0. Clips play at or near authored speed instead of being stretched.
constexpr float TakeoffTrackEnd = 1.4f;
constexpr float InhaleTrackStart = 1.4f;
constexpr float BreathTrackStart = 3.f;
constexpr float BreathTrackLength = 1.6f;
constexpr float MinSweepFlightRate = .8f;
// Roar keeps only the rise and the wing-spread call; absorb reaches its wing burst as the gathering ends.
constexpr float RoarStartAt = 1.4f;
constexpr float RoarRate = 1.2f;
constexpr float AbsorbRate = 1.25f;
constexpr float StaggerRate = 1.5f;
constexpr float TurnSpeed = 270.f;
constexpr float SweepRecoverySeconds = .4f;
constexpr float SpearRadius = 45.f;
constexpr float SpearLength = 480.f;
// A volley's first spear (and every spear of a chained volley) grows longer so the player can read it.
constexpr float SpearFormationSeconds = .6f;
constexpr float FollowupSpearFormation = .3f;
constexpr float SpearRecoverySeconds = .18f;
// Flight: approach to the brake point, a slow parry beat with the marker, then a fixed-speed rush.
constexpr float SpearApproachSeconds = .6f;
constexpr float SpearBrakeSeconds = .50f;
constexpr float SpearBrakeCreep = .03f;
constexpr float SpearRushSpeed = 9000.f;
// A rolled spear keeps flying until it lodges in the ground or a wall, then shatters (presentation only).
constexpr float SpearPassSpeed = 6000.f;
constexpr float SpearPassSeconds = 1.5f;
constexpr float SpearEmbedSeconds = .3f;
constexpr float SpearDamage = 14.f;
constexpr float ReturnSeconds = .4f;
constexpr float StaggerSeconds = 1.2f;
// Act 1 follows its sweep with three single spears; each pressure cycle ends with three in quick succession.
constexpr int32 SingleSpears = 3;
constexpr float SingleSpearGap = .3f;
constexpr int32 RapidSpears = 3;
constexpr float RapidSpearSpacing = .4f;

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
	RoarMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Roar.AM_Heukgwan_Roar"));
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
	CrystallizeOverlay = FSoftObjectPath(TEXT("/Game/External/___FlameThrowerDragonBreath/_GenericSource/Material/MI/MI_Vfx_Overlay_IceCrystal_Character_Limit.MI_Vfx_Overlay_IceCrystal_Character_Limit"));
	SpikeMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/M_Heukgwan_Crystal.M_Heukgwan_Crystal"));
	// The destination usually sits behind a pillar; shards gather at the height Heukgwan appears so the mark clears the cover.
	BlinkWarningEffects.Add(MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltCharge")), 1.f, {}, {}, 650.f));
	BlinkWarningEffects.Add(MakeEffect(CrystalFlower, 1.f, {TEXT("Fog")}));
	SweepDestinationCore = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockForm")), 1.4f, {}, {}, 650.f);
	SweepDestinationSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Contaminated_Pulse"));
	BlinkDepartEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")));
	BlinkArriveEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkSmoke")));
	BlinkTrailEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkTrail")));
	BlinkFlameMesh = AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/BlinkFlame/"), TEXT("SM_Heukgwan_BlinkFlame"));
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
	SpearTipMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Mesh/SM_Janyeol_BackSpike.SM_Janyeol_BackSpike"));
	for (int32 Index = 1; Index <= 5; ++Index)
	{
		const FString Name = FString::Printf(TEXT("SM_Heukgwan_SpearShard%02d"), Index);
		SpearShardMeshes.Emplace(AssetIn(TEXT("/Game/Knight/Creatures/Heukgwan/VFX/SpearFracture/"), *Name));
	}
	SpearTipMaterial = FSoftObjectPath(TEXT("/Game/UndergroundTunnel/Materials/MI_Emissive_White01a.MI_Emissive_White01a"));
	SpearImpactEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Dark/NS_Hit_Dark_Once.NS_Hit_Dark_Once")));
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
	BreathSound = AssetIn(HeukgwanSound, TEXT("SC_Heukgwan_Breath_Shot"));
	PillarCrackSound = AssetIn(HeukgwanSound, TEXT("S_Heukgwan_Crystal_Deflect"));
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
	TArray<const FknightCollapseEffect*> All = {&AbsorbCrystalEffect, &PillarWarningEffect, &SweepDestinationCore, &BlinkDepartEffect, &BlinkArriveEffect, &BlinkTrailEffect,
		&BreathChargeEffect, &BreathChargeRageEffect, &BreathSprayEffect, &BreathSprayRageEffect, &PillarCrackEffect, &PillarBreakEffect,
		&SpearWarningEffect, &SpearEffect, &SpearImpactEffect, &SpearReflectEffect, &BlastChargeEffect, &BlastEffect, &CollapseEffect};
	for (const FknightCollapseEffect& Effect : BlinkWarningEffects)
	{
		All.Add(&Effect);
	}
	for (const FknightCollapseEffect* Effect : All)
	{
		if (!Effect->System.IsNull()) Paths.AddUnique(Effect->System.ToSoftObjectPath());
	}
	for (const TSoftObjectPtr<USoundBase>* Sound : {&AbsorbLoopSound, &PillarWarningSound, &PillarRiseSound, &BlinkWarningSound, &SweepDestinationSound, &BlinkArriveSound,
		     &BreathChargeSound, &BreathSound, &PillarCrackSound, &PillarBreakSound, &SpearWarningSound, &SpearFlySound, &SpearImpactSound,
		     &SpearReflectSound, &BlastRiseSound, &BlastSound, &CollapseSound})
	{
		if (!Sound->IsNull()) Paths.AddUnique(Sound->ToSoftObjectPath());
	}
	for (const FSoftObjectPath& Asset : {PillarClass.ToSoftObjectPath(), RockThrowClass.ToSoftObjectPath(), RoarMontage.ToSoftObjectPath(), AbsorbMontage.ToSoftObjectPath(), BlinkMontage.ToSoftObjectPath(),
		     StaggerMontage.ToSoftObjectPath(), SlamMontage.ToSoftObjectPath(), BlastMontage.ToSoftObjectPath(), FinalBreathMesh.ToSoftObjectPath(), GroundFlameMesh.ToSoftObjectPath(), BlinkFlameMesh.ToSoftObjectPath(), SpearTipMesh.ToSoftObjectPath(), SpearTipMaterial.ToSoftObjectPath(), CollapseAfterglowCard.ToSoftObjectPath()})
	{
		if (!Asset.IsNull()) Paths.AddUnique(Asset);
	}
	for (const auto& Shard : SpearShardMeshes)
	{
		if (!Shard.IsNull()) Paths.AddUnique(Shard.ToSoftObjectPath());
	}
	if (!RockContactMesh.IsNull()) Paths.AddUnique(RockContactMesh.ToSoftObjectPath());
	if (!FirstSweepGroundMesh.IsNull()) Paths.AddUnique(FirstSweepGroundMesh.ToSoftObjectPath());
	if (!FirstSweepAirMesh.IsNull()) Paths.AddUnique(FirstSweepAirMesh.ToSoftObjectPath());
	if (!FirstSweepFlameMaterial.IsNull()) Paths.AddUnique(FirstSweepFlameMaterial.ToSoftObjectPath());
	if (!FirstBreathSystem.IsNull()) Paths.AddUnique(FirstBreathSystem.ToSoftObjectPath());
	if (!FaceRecoilSystem.IsNull()) Paths.AddUnique(FaceRecoilSystem.ToSoftObjectPath());
	if (bUseFlameSprayer && !FlameSprayerSystem.IsNull()) Paths.AddUnique(FlameSprayerSystem.ToSoftObjectPath());
	if (bUseGroundOverload)
	{
		if (bUsePressureFront)
		{
			Paths.Add(PressureGravelMesh.ToSoftObjectPath());
			Paths.Add(PressureDustMesh.ToSoftObjectPath());
			Paths.Add(PressureFaultMaterial.ToSoftObjectPath());
		}
		else
		{
			Paths.Add(OverloadWaveMaterial.ToSoftObjectPath());
			Paths.Add(OverloadVeinMaterial.ToSoftObjectPath());
		}
		Paths.Add(OverloadConduitMesh.ToSoftObjectPath());
	}
	if (!Paths.IsEmpty())
	{
		Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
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
	else if (Phase == EknightFinalUltimatePhase::Executing || Phase == EknightFinalUltimatePhase::Finished ||
	         Phase == EknightFinalUltimatePhase::Disabled)
	{
		// The execution animates the crystallized body again; any other exit clears it.
		ReleaseCollapsedPose();
		RestoreBodyOverlay();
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
		Effects.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& Old) { return !Old.IsValid(); });
		Effects.Add(Component);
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
	if (Component) Effects.Add(Component);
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
		if (const APawn* Hero = Target())
		{
			// Crystals rain on the player while the boss gathers, so the opening already asks for movement.
			for (int32 Index = 0; Index < 4; ++Index)
			{
				DropCrystal(Hero->GetActorLocation(), .2f + .3f * Index);
			}
		}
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
		for (const FknightCollapseEffect& Effect : BlinkWarningEffects)
		{
			BlinkMarks.Add(SpawnEffect(Effect, BlinkDestination));
		}
		if (!bCenterBlink)
		{
			const FVector Left = Mesh->GetSocketLocation(TEXT("wing_wrist_L"));
			const FVector Right = Mesh->GetSocketLocation(TEXT("wing_wrist_R"));
			BlinkCueOrigin = FVector::DistSquared2D(Left, BlinkDestination) <= FVector::DistSquared2D(Right, BlinkDestination) ? Left : Right;
			if (FVector::DistSquared2D(Feet, BlinkDestination) > 4.f)
			{
				if (UStaticMesh* Art = BlinkFlameMesh.LoadSynchronous())
				{
					auto* Flame = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
					Flame->SetMobility(EComponentMobility::Movable);
					Flame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Flame->SetGenerateOverlapEvents(false);
					Flame->SetCanEverAffectNavigation(false);
					Flame->SetCastShadow(false);
					Flame->SetStaticMesh(Art);
					Flame->SetWorldLocation(BlinkCueOrigin);
					Flame->RegisterComponent();
					BlinkFlame = Flame;
					UpdateBlinkFlame();
				}
			}
			if (UNiagaraComponent* Core = SpawnEffect(SweepDestinationCore, BlinkDestination))
			{
				// Hold the fully formed crystal while the surrounding shards converge.
				Core->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
				Core->SetDesiredAge(.4f);
				BlinkMarks.Add(Core);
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
		PlaySoundAttached(BreathSound, Mesh, BreathSocket);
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
	{
		// Rise and gather the overload in the air; the authored release lands on the blast.
		PlayMontageClip(BlastMontage.LoadSynchronous(), BlastTrackStart, BlastRate);
		// Spears and falling crystals keep the player busy on the way to cover; all land a second before the blast.
		StartSpearVolley(RapidSpears, RapidSpearSpacing, false, false);
		if (const APawn* Hero = Target())
		{
			for (int32 Index = 0; Index < 3; ++Index)
			{
				DropCrystal(Hero->GetActorLocation(), 1.f + .6f * Index);
			}
		}
		break;
	}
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
		// Crystal spreads over the falling body; once it lies still the pose sets until the execution.
		SetBodyOverlay(CrystallizeOverlay.LoadSynchronous());
		ShakeAt(Feet, .8f, 6000.f);
		GetWorld()->GetTimerManager().SetTimer(FreezeTimer, this, &ThisClass::FreezeCollapsedPose, 3.4f, false);
		PlaySoundAttached(CollapseSound, Mesh, ChestSocket);
		break;
	default:
		break;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateBlinkFlame()
{
	UStaticMeshComponent* Flame = BlinkFlame.Get();
	if (!Flame) return;

	const double Phase = FMath::Clamp(Age / BlinkWarningSeconds, 0.f, 1.f);
	const double Travel = Phase * Phase * (2. - Phase);
	const FVector Span = BlinkDestination + FVector::UpVector * SweepDestinationCore.Height - BlinkCueOrigin;
	const double Reach = Span.Size2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Span.GetSafeNormal2D()) * FMath::Min(Reach * .075, 420.);
	const FVector Lift = FVector::UpVector * FMath::Min(Reach * .06, 250.);
	const FVector At = BlinkCueOrigin + Span * Travel + Side * FMath::Sin(2. * PI * Travel) + Lift * FMath::Sin(PI * Travel);
	const auto Tangent = [&](double T)
	{
		return Span + 2. * PI * Side * FMath::Cos(2. * PI * T) + PI * Lift * FMath::Cos(PI * T);
	};

	// Keep the flame readable end-on. Its screen heading follows the world path, including when the player turns.
	FVector Eye;
	FRotator ViewRotation;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	PC->GetPlayerViewPoint(Eye, ViewRotation);
	const FVector View = (At - Eye).GetSafeNormal(UE_SMALL_NUMBER, ViewRotation.Vector());
	const FVector Heading = FVector::VectorPlaneProject(Tangent(Travel), View).GetSafeNormal(UE_SMALL_NUMBER, ViewRotation.Quaternion().GetRightVector());
	FVector Across = FVector::CrossProduct(View, Heading).GetSafeNormal();
	if (Across.Z < 0.) Across *= -1.;
	Flame->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromXY(Heading, Across).ToQuat());
	// The wake lags behind the front. The material reveals the short third strand only through the bend.
	const FVector Previous = FVector::VectorPlaneProject(Tangent(FMath::Max(0., Travel - .12)), View).GetSafeNormal();
	Flame->SetCustomPrimitiveDataFloat(0, Phase);
	Flame->SetCustomPrimitiveDataFloat(1, FMath::Clamp(3. * FVector::DotProduct(Previous, -Across), -1., 1.));
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopBlinkFlame()
{
	if (BlinkFlame.IsValid()) BlinkFlame->DestroyComponent();
	BlinkFlame.Reset();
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
	const FVector End = FinalBreathEnd(Mouth, Forward, Rock);
	const float Reach = FVector::Dist2D(Mouth, End);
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
	const float DamageReach = Age < AirFlameTravel + Delta ? -1.f : Landing + GroundRushDistance(Age - Delta) + 40.f;
	if (FlameSprayer.IsValid())
	{
		// 피해가 들어가는 불 앞부분(착지 뒤 바닥을 타고 밀려가는 지점)을 향해 뿜어, 보이는 불과 피해 범위를 맞춘다.
		// 쓸기 중에는 흑관이 플레이어 쪽으로 돌아서 입 방향과 거의 같다.
		const float SprayFront = FMath::Min(Reach, Landing + GroundRushDistance(Age) + 40.f);
		const bool bReachedCover = Rock && SprayFront >= Reach - 2.f;
		UpdateFlameSprayer(FloorPoint(Mouth + Forward * SprayFront), bReachedCover ? Rock : nullptr, End);
		return DamageReach;
	}
	if (BreathVolume.IsValid())
	{
		if (const APawn* Hero = Player ? Player : Target()) UpdateBreathVolume(Mouth, Forward, *Hero);
		return DamageReach;
	}
	const FVector Ignite = FloorPoint(Mouth + Forward * Landing);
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
	const FVector Tip = FloorPoint(Mouth + Forward * Front);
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
	StopOverloadGround();
	StopBlinkFlame();
	StopFinalBreath();
	ClearSpears();
	ClearFallingCrystals();
	ClearGroundFire();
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
	if (!bBlasted)
	{
		RestoreBodyOverlay();
		for (TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
		{
			StopEffect(Effect);
		}
		for (TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
		{
			StopSound(Sound);
		}
	}
	Effects.Reset();
	Sounds.Reset();
	BlinkMarks.Reset();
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
	ReleaseCollapsedPose();
	SetBodyOverlay(BodyGlowOverlay.LoadSynchronous());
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
	}
	if (Stage == EknightCrystalCollapseStage::BlinkWarning) StopBlinkFlame();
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
	const FVector Feet = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
	const FVector Mouth = Boss->GetMesh()->GetSocketLocation(BreathSocket);
	const FVector Direction = FRotator(0.f, AimYaw + (FromAngle + ToAngle) * .5f, 0.f).Vector();
	for (float Radius : {1700.f, 2700.f})
	{
		FVector Ground;
		if (!GroundAt(Feet + Direction * Radius, Ground) || IsCoveredFrom(Mouth, Ground + FVector::UpVector * 100.f)) continue;
		FGroundFire& Fire = GroundFires.AddDefaulted_GetRef();
		Fire.At = Ground;
		Fire.Effect = SpawnEffect(GroundFireEffect, Ground, Direction.Rotation());
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateGroundFire(float Delta)
{
	constexpr float FireSeconds = 4.f;
	constexpr float FireRadius = 260.f;
	GroundFireCooldown = FMath::Max(GroundFireCooldown - Delta, 0.f);
	APawn* Hero = Target();
	bool bBurning = false;
	for (int32 Index = GroundFires.Num() - 1; Index >= 0; --Index)
	{
		FGroundFire& Fire = GroundFires[Index];
		Fire.Age += Delta;
		if (Fire.Age >= FireSeconds)
		{
			// Let the flames die down instead of cutting them.
			if (UNiagaraComponent* Effect = Fire.Effect.Get()) Effect->Deactivate();
			GroundFires.RemoveAt(Index);
			continue;
		}
		bBurning |= Hero && FVector::Dist2D(Hero->GetActorLocation(), Fire.At) <= FireRadius &&
			FMath::Abs(Hero->GetActorLocation().Z - Fire.At.Z) <= 300.f;
	}
	if (bBurning && GroundFireCooldown <= 0.f)
	{
		GroundFireCooldown = .7f;
		Hit(*Hero, 6.f, false, Hero->GetActorLocation() - FVector::UpVector * 80.f);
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
	UStaticMesh* Mesh = SpearTipMesh.LoadSynchronous();
	APawn* Hero = Target();
	// No spike rises at or in front of the camera: one bursting there would blind the player as the ring passes.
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
		const float Before = Ring.Radius;
		Ring.Age += Delta;
		Ring.Radius = FMath::Min(Ring.Age * Ring.Speed, RingMaxRadius);
		// Pillars do not stop the rings: the front has to be rolled through.
		if (!Ring.bHit && Hero)
		{
			const float Distance = FVector::Dist2D(Hero->GetActorLocation(), Ring.Center);
			const float Reach = Hero->GetSimpleCollisionRadius();
			if (Before <= Distance + Reach && Ring.Radius >= Distance - Reach && FMath::Abs(Hero->GetActorLocation().Z - Ring.Center.Z) <= 400.f)
			{
				Ring.bHit = true;
				Hit(*Hero, RingDamage, false, Ring.Center);
				ShakeAt(Hero->GetActorLocation(), .5f);
			}
		}
		// Raise a band of spikes along the front; each bursts up and breaks away at once so it never blocks the run to cover.
		while (Mesh && Ring.SpawnedRadius + SpikeStep <= Ring.Radius)
		{
			Ring.SpawnedRadius += SpikeStep;
			if (Hero)
			{
				// The crack runs toward the player: the nearest point of the front carries the sound.
				const FVector Toward = (Hero->GetActorLocation() - Ring.Center).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
				if (UAudioComponent* Crack = PlaySound(SpikeCrackSound, Ring.Center + Toward * Ring.SpawnedRadius))
				{
					Crack->SetPitchMultiplier(FMath::FRandRange(.85f, 1.15f));
				}
			}
			const int32 Count = FMath::Clamp(FMath::RoundToInt(2.f * PI * Ring.SpawnedRadius / 380.f), 10, 40);
			const float Offset = FMath::FRandRange(0.f, 360.f / Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FVector Direction = FRotator(0.f, Offset + Index * 360.f / Count, 0.f).Vector();
				const FVector Probe = Ring.Center + Direction * Ring.SpawnedRadius;
				if (BlocksView(Probe)) continue;
				FHitResult Ground;
				if (!GetWorld()->LineTraceSingleByObjectType(Ground, Probe + FVector::UpVector * 600.f, Probe - FVector::UpVector * 1500.f,
				        FCollisionObjectQueryParams(ECC_WorldStatic), Query) || Ground.ImpactNormal.Z < .6f)
				{
					continue;
				}
				auto* Spike = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
				Spike->SetStaticMesh(Mesh);
				Spike->SetMaterial(0, SpikeMaterial.LoadSynchronous());
				Spike->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Spike->SetGenerateOverlapEvents(false);
				Spike->SetCanEverAffectNavigation(false);
				Spike->SetCastShadow(false);
				// Lean slightly outward, like crystals thrust up by the passing shock.
				const FVector Axis = (FVector::UpVector + Direction * .35f).GetSafeNormal();
				Spike->SetWorldLocationAndRotation(Ground.ImpactPoint, FRotationMatrix::MakeFromZ(Axis).ToQuat());
				Spike->SetWorldScale3D(FVector(.01f));
				Spike->RegisterComponent();
				Ring.Spikes.Add({Spike, 0.f});
			}
		}
		const FBox Bounds = Mesh ? Mesh->GetBoundingBox() : FBox(FVector::ZeroVector, FVector::OneVector);
		const FVector Extent = Bounds.GetExtent();
		const double Width = 55. / FMath::Max(1., FMath::Max(Extent.X, Extent.Y));
		const double Length = 210. / FMath::Max(1., Extent.Z * 2.);
		for (int32 Index = Ring.Spikes.Num() - 1; Index >= 0; --Index)
		{
			FSpike& Spike = Ring.Spikes[Index];
			Spike.Age += Delta;
			UStaticMeshComponent* Component = Spike.Mesh.Get();
			if (!Component || Spike.Age >= SpikeLife)
			{
				if (Component) Component->DestroyComponent();
				Ring.Spikes.RemoveAtSwap(Index);
				continue;
			}
			// Snap up in a tenth of a second, then sink while it breaks.
			const float Grow = Spike.Age < .1f ? Spike.Age / .1f : 1.f - .6f * (Spike.Age - .1f) / (SpikeLife - .1f);
			Component->SetWorldScale3D(FVector(Width, Width, Length * Grow));
		}
		if (Ring.Radius >= RingMaxRadius && Ring.Spikes.IsEmpty())
		{
			SpikeRings.RemoveAt(RingIndex);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ClearSpikeRings()
{
	for (FSpikeRing& Ring : SpikeRings)
	{
		for (FSpike& Spike : Ring.Spikes)
		{
			if (UStaticMeshComponent* Component = Spike.Mesh.Get()) Component->DestroyComponent();
		}
	}
	SpikeRings.Reset();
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

void UknightGameplayAbility_HeukgwanCrystalCollapse::SetBodyOverlay(UMaterialInterface* Overlay)
{
	USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh || !Overlay) return;
	if (!bOverlaySet)
	{
		PreviousOverlay = Mesh->GetOverlayMaterial();
		bOverlaySet = true;
	}
	Mesh->SetOverlayMaterial(Overlay);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RestoreBodyOverlay()
{
	if (!bOverlaySet) return;
	if (USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr) Mesh->SetOverlayMaterial(PreviousOverlay);
	PreviousOverlay = nullptr;
	bOverlaySet = false;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FreezeCollapsedPose()
{
	// The fallen boss stays set in crystal until the execution begins.
	if (USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr) Mesh->bPauseAnims = true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ReleaseCollapsedPose()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FreezeTimer);
	if (USkeletalMeshComponent* Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr) Mesh->bPauseAnims = false;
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
			Rock->BeginForm(Air, nullptr, ImpactAt + 2.f, Form);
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
				StartSpearVolley(2, (BlinkWarningSeconds + CycleInhaleSeconds) * .45f / CycleSpeed(SweepNumber), false, false);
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
		SpawnEffect(BlinkDepartEffect, FromFeet, Facing);
		if (bCenterBlink) SpawnBlinkTrail(FromFeet, BlinkDestination);
		SpawnEffect(BlinkArriveEffect, BlinkDestination + FVector(0.f, 0.f, BlinkArriveHeight), Facing);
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
	LastFireAngle = -HalfSweep;
	bTurning = false;
	TrackedBreathTarget.Reset();
	APawn* Player = Target();
	if (bFirst && Player && !CoverFor(*Player) && HasBreathSight(*Player))
	{
		TrackedBreathTarget = Player;
	}
	AimYaw = Facing.Yaw;
	BreathYaw = TrackedBreathTarget.IsValid() ? (Player->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw : AimYaw - HalfSweep;
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse breath %d at %s: %s"), SweepNumber,
		*Boss->GetActorLocation().ToCompactString(), TrackedBreathTarget.IsValid() ? TEXT("tracking") : TEXT("sweep"));
	Contacts.Reset();
	Blocked.Reset();
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	SetStage(EknightCrystalCollapseStage::BreathReady);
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
	const float OldAngle = SweepAngle(Before, CurrentSweepSeconds, bReturnSweep);
	const float Angle = SweepAngle(Age, CurrentSweepSeconds, bReturnSweep);
	const APawn* Tracked = TrackedBreathTarget.Get();
	BreathYaw = Tracked ? (Tracked->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw : AimYaw + Angle;
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	float SurfaceReach = 0.f;
	const float DamageReach = SprayBreath(Age - Before, SurfaceReach);
	const FVector Mouth = Boss->GetMesh()->GetSocketLocation(BreathSocket);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Hero || Contacts.Contains(Hero) || FVector::Dist2D(Mouth, Hero->GetActorLocation()) > DamageReach)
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
			if (!Blocked.Contains(Rock))
			{
				SpawnEffect(PillarCrackEffect, Rock->GetActorLocation());
				PlaySound(PillarCrackSound, Rock->GetActorLocation());
			}
			Blocked.Add(Rock);
			if (!Tracked) Contacts.Add(Hero);
		}
		else if (FVector::Dist2D(Mouth, Hero->GetActorLocation()) <= SurfaceReach + Hero->GetSimpleCollisionRadius() && (!Tracked || HasBreathSight(*Hero)))
		{
			Contacts.Add(Hero);
			Hit(*Hero, 18.f, false, Boss->GetActorLocation());
		}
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
	return FMath::Lerp(FMath::Lerp(Shot.Start, Shot.Bend, Alpha), FMath::Lerp(Shot.Bend, Shot.End, Alpha), Alpha);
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
	SpearSpacing = Spacing;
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
	if (UStaticMesh* Mesh = SpearTipMesh.LoadSynchronous())
	{
		UStaticMeshComponent* Tip = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Tip->SetStaticMesh(Mesh);
		Tip->SetMaterial(0, SpearTipMaterial.LoadSynchronous());
		Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Tip->SetGenerateOverlapEvents(false);
		Tip->SetCanEverAffectNavigation(false);
		Tip->SetCastShadow(false);
		Shot.Tip = Tip;
		PoseSpearTip(Shot, Shot.Bend - Shot.Start, .15f);
		Tip->RegisterComponent();
	}
	static const FName ChestSocket(TEXT("chest"));
	Shot.Effect = SpawnEffectAttached(SpearWarningEffect, ChestSocket);
	PlaySoundAttached(SpearWarningSound, Boss->GetMesh(), ChestSocket);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::LaunchSpear(FCollapseSpear& Shot)
{
	StopEffect(Shot.Effect);
	Shot.Start = Shot.Position = Chest();
	UpdateSpearPath(Shot);
	Shot.RushStartAlpha = Shot.BrakeAlpha + SpearBrakeCreep;
	Shot.RushTime = -1.f;
	Shot.Phase = FCollapseSpear::EPhase::Flying;
	Shot.Age = 0.f;
	Shot.Effect = SpawnEffect(SpearEffect, Shot.Position, (Shot.Bend - Shot.Start).Rotation());
	if (Shot.Effect.IsValid()) Shot.Sound = PlaySoundAttached(SpearFlySound, Shot.Effect.Get());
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
			NextSpearIn = SpearSpacing;
			SpawnSpear();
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
	switch (Shot.Phase)
	{
	case EPhase::Forming:
	{
		Shot.Start = Shot.Position = Chest();
		if (const APawn* Hero = Target()) Shot.End = Hero->GetActorLocation();
		PoseSpearTip(Shot, Shot.Bend - Shot.Start, FMath::Lerp(.15f, 1.f, FMath::Min(Shot.Age / Shot.Formation, 1.f)));
		if (Shot.Age >= Shot.Formation) LaunchSpear(Shot);
		return true;
	}
	case EPhase::Flying:
	{
		// Homing: the curve keeps ending on the player, so walking away or hiding behind cover does not help.
		if (const APawn* Hero = Target()) Shot.End = Hero->GetActorLocation();
		constexpr float BrakeStart = SpearApproachSeconds;
		constexpr float RushStart = SpearApproachSeconds + SpearBrakeSeconds;
		float Alpha;
		if (Shot.Age < BrakeStart)
		{
			Alpha = Shot.BrakeAlpha * (1.f - FMath::Square(1.f - Shot.Age / BrakeStart));
		}
		else if (Shot.Age < RushStart)
		{
			Alpha = Shot.BrakeAlpha + SpearBrakeCreep * (Shot.Age - BrakeStart) / SpearBrakeSeconds;
			if (Before < BrakeStart && Shot.Tip.IsValid())
			{
				FknightAttackWarningSettings Marker;
				Marker.bEnabled = Marker.bParryable = true;
				Marker.Offset = FVector::UpVector * 45.f;
				if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
				{
					Shot.MarkerId = Warnings->Start(Shot.Tip.Get(), Marker, RushStart - Shot.Age);
				}
				// A high crystal ring on the parry beat, so the timing can be heard as well as seen.
				if (UAudioComponent* Cue = PlaySound(SpearReflectSound, Shot.Position))
				{
					Cue->SetPitchMultiplier(1.9f);
					Cue->SetVolumeMultiplier(.7f);
				}
			}
		}
		else
		{
			if (Shot.MarkerId)
			{
				if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>()) Warnings->Stop(Shot.MarkerId);
				Shot.MarkerId = 0;
			}
			if (Shot.RushTime < 0.f)
			{
				// The rush covers the rest of the curve at a fixed speed, so the parry beat is the same at any range.
				float Remaining = 0.f;
				FVector From = SpearPoint(Shot, Shot.RushStartAlpha);
				for (int32 Step = 1; Step <= 8; ++Step)
				{
					const FVector To = SpearPoint(Shot, FMath::Lerp(Shot.RushStartAlpha, 1.f, Step / 8.f));
					Remaining += FVector::Distance(From, To);
					From = To;
				}
				Shot.RushTime = FMath::Clamp(Remaining / SpearRushSpeed, .2f, .45f);
			}
			Alpha = Shot.RushStartAlpha + (1.f - Shot.RushStartAlpha) * FMath::Min((Shot.Age - RushStart) / Shot.RushTime, 1.f);
		}
		Shot.Position = SpearPoint(Shot, Alpha);
		FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpear), false, Boss.Get());
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_Destructible);
		Objects.AddObjectTypesToQuery(ECC_Pawn);
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, Previous, Shot.Position, FQuat::Identity, Objects, FCollisionShape::MakeSphere(SpearRadius), Query);
		for (const FHitResult& Contact : Hits)
		{
			if (auto* Player = Cast<APawn>(Contact.GetActor()); Player && Player->IsPlayerControlled())
			{
				const EknightHitOutcome Outcome = Hit(*Player, SpearDamage, true, Previous);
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
				SpawnEffect(SpearImpactEffect, Contact.Location);
				PlaySound(SpearImpactSound, Contact.Location);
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
		if (Shot.Phase == EPhase::Flying && Alpha >= 1.f)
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
	PoseSpearTip(Shot, Shot.Position - Previous, 1.f);
	if (Shot.Effect.IsValid())
	{
		Shot.Effect->SetWorldLocationAndRotation(Shot.Position, (Shot.Position - Previous).Rotation());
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
	ShakeAt(At, .4f, 1500.f);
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
	const FVector Side = FVector::CrossProduct(FVector::UpVector, (Shot.End - Shot.Start).GetSafeNormal2D());
	// Approach from alternating sides, then over the top. Increase the bow on the same side if the nearest route clips cover.
	const int32 Lane = Shot.Number % 3;
	const FVector Bow = Lane == 0 ? FVector::UpVector : (Lane == 1 ? Side : -Side);
	const float Offset = FMath::Clamp(float(FVector::Dist2D(Shot.Start, Shot.End)) * .48f, 650.f, 2200.f);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpearPath), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	const FCollisionShape Shape = FCollisionShape::MakeSphere(SpearRadius);
	constexpr int32 Steps = 28;
	for (float Scale : {1.f, 1.5f, 2.2f, 3.2f})
	{
		Shot.Bend = (Shot.Start + Shot.End) * .5f + Bow * (Offset * Scale);
		float Distances[Steps + 1] = {};
		FVector From = Shot.Start;
		bool bBlocked = false;
		for (int32 I = 1; I <= Steps; ++I)
		{
			const FVector To = SpearPoint(Shot, float(I) / Steps);
			Distances[I] = Distances[I - 1] + FVector::Distance(From, To);
			if (GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Pawn, Shape, Query))
			{
				bBlocked = true;
				break;
			}
			From = To;
		}
		Shot.BrakeAlpha = .5f;
		if (bBlocked) continue;
		// Brake once at least half the arc has been travelled and the final line past cover is clear.
		for (int32 I = 1; I <= Steps; ++I)
		{
			if (Distances[I] < Distances[Steps] * .5f) continue;
			const float Alpha = float(I) / Steps;
			Shot.BrakeAlpha = Alpha;
			if (!GetWorld()->SweepTestByChannel(SpearPoint(Shot, Alpha), Shot.End, FQuat::Identity, ECC_Pawn, Shape, Query))
			{
				break;
			}
		}
		if (Shot.BrakeAlpha < .9f) break;
	}
	Shot.BrakeAlpha = FMath::Min(Shot.BrakeAlpha, .9f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PoseSpearTip(const FCollapseSpear& Shot, const FVector& Direction, float Growth) const
{
	UStaticMeshComponent* Tip = Shot.Tip.Get();
	if (!Tip || Direction.IsNearlyZero()) return;
	const FVector Axis = Direction.GetSafeNormal();
	const FBox Bounds = Tip->GetStaticMesh()->GetBoundingBox();
	const FVector Extent = Bounds.GetExtent();
	const double WidthScale = 70. / FMath::Max(1., FMath::Max(Extent.X, Extent.Y));
	const double LengthScale = SpearLength / FMath::Max(1., Extent.Z * 2.);
	const FVector Scale = FVector(WidthScale, WidthScale, LengthScale) * Growth;
	// Grow outwards from the chest. As it leaves the boss the shaft trails the swept sphere.
	const double Travel = FVector::Distance(Shot.Start, Shot.Position);
	const double Lead = FMath::Lerp(SpearLength, SpearRadius, FMath::Min(Travel / (4. * SpearLength), 1.));
	const FQuat Rotation = FRotationMatrix::MakeFromZ(Axis).ToQuat();
	const FVector LocalTip(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z);
	const FVector Origin = Shot.Position + Axis * (Lead * Growth) - Rotation.RotateVector(LocalTip * Scale);
	Tip->SetWorldTransform(FTransform(Rotation, Origin, Scale));
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ShatterSpear(const FVector& At, const FVector& Direction)
{
	// The pieces are adjacent cuts of the projectile. Only the first mesh carries its point.
	const FVector FanAxis = FRotationMatrix::MakeFromX(Direction).GetUnitAxis(EAxis::Z);
	for (int32 Index = 0; Index < SpearShardMeshes.Num(); ++Index)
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
		Fragment.bCanBounce = Index >= 3;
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
	for (int32 Index = SpearFragments.Num() - 1; Index >= 0; --Index)
	{
		FSpearFragment& Piece = SpearFragments[Index];
		UStaticMeshComponent* Mesh = Piece.Mesh.Get();
		Piece.Age += Delta;
		if (!Mesh || Piece.Age >= 3.f || Piece.RestAge >= .9f)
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
			const FVector Span = End - BlinkDestination;
			FVector Mid = (End + BlinkDestination) * .5;
			FVector Ground;
			const FVector Bend = GroundAt(Mid, Ground) ? FVector::UpVector * (4. * (Ground.Z - Mid.Z)) : FVector::ZeroVector;
			// Authored particle lanes span 2400 cm along local X. Their vertex animation only moves debris.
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
				Lane->SetStartAndEnd({}, Span + Bend, Span, Span - Bend, false);
				Lane->SetWorldLocation(BlinkDestination);
				Lane->SetCustomPrimitiveDataFloat(0, -2.f);
				Lane->SetCustomPrimitiveDataFloat(1, FMath::Min(.72f, State.ContactTime));
				Lane->SetCustomPrimitiveDataFloat(2, Direction.X);
				Lane->SetCustomPrimitiveDataFloat(3, Direction.Y);
				Lane->RegisterComponent();
				return Lane;
			};
			State.Gravel = MakeLane(Gravel);
			State.Dust = MakeLane(Dust);
			// Keep the earlier breath scar subdued while the fault opens, without editing the rock's own MID.
			if (Rock->GetCollapseBlocksLeft() == 1)
			{
				for (int32 Slot = 0; Slot < Surface->GetNumMaterials(); ++Slot)
				{
					if (auto* Worn = Cast<UMaterialInstanceDynamic>(Surface->GetMaterial(Slot)))
					{
						auto* Muted = UMaterialInstanceDynamic::Create(Worn->Parent, Rock);
						Muted->CopyParameterOverrides(Worn);
						Muted->SetScalarParameterValue(TEXT("Contamination"), .04f);
						Muted->SetScalarParameterValue(TEXT("Drain"), .02f);
						State.WornSurfaces.Emplace(Slot, TStrongObjectPtr<UMaterialInterface>(Worn));
						Surface->SetMaterial(Slot, Muted);
					}
				}
			}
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
		for (auto Lane : {State.Gravel, State.Dust})
			if (Lane.IsValid()) Lane->SetCustomPrimitiveDataFloat(0, bLive ? Travel : -2.f);
		if (auto* Wave = State.Ripple.Get())
			Wave->SetScalarParameterValue(TEXT("Travel"), bLive ? Travel : -1.f);
		if (auto* Veins = State.Veins.Get())
		{
			const float ClimbTime = FMath::Min(bUsePressureFront ? .15f : .60f, BlastChargeSeconds - State.ContactTime - .05f);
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
		if (State.Gravel.IsValid()) State.Gravel->DestroyComponent();
		if (State.Dust.IsValid()) State.Dust->DestroyComponent();
		auto* Surface = State.Surface.Get();
		if (Surface)
			for (const auto& Worn : State.WornSurfaces) Surface->SetMaterial(Worn.Key, Worn.Value.Get());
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
	UpdateTurn(Delta);
	UpdateFallingCrystals(Delta);
	UpdateNewPillars(Delta);
	UpdateGroundFire(Delta);
	UpdateSpikeRings(Delta);
	UpdateMood(Delta);
	const float Before = Age;
	Age += Delta;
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
		UpdateBlinkFlame();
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
			SpawnEffect(SlamGroundEffect, SpikeRings.Last().Center);
			PlaySound(SlamSound, SpikeRings.Last().Center);
			SpawnEffect(SlamWaveEffect, SpikeRings.Last().Center);
			ShakeAt(SpikeRings.Last().Center, 1.3f, 8000.f);
		}
		if (Before < OverloadSlamAt + SecondRingDelay && Age >= OverloadSlamAt + SecondRingDelay)
		{
			StartSpikeRing(SecondRingSpeed);
			SpawnEffect(SlamWaveEffect, SpikeRings.Last().Center);
			ShakeAt(SpikeRings.Last().Center, .8f, 8000.f);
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
}
