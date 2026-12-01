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
#include "Components/DecalComponent.h"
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
#include "TimerManager.h"
#include "knight.h"

namespace
{
constexpr int32 PillarCount = 5;
constexpr float AbsorbSeconds = 2.6f;
constexpr float GatherSeconds = 2.f;
constexpr float LaunchAt = .8f;
constexpr float ImpactAt = 1.6f;
constexpr float AfterImpactSeconds = 2.4f;
// L_Raid03: the first flight montage reaches 1,890 cm from the capsule axis with its wings open.
constexpr float FirstBreathWingClearance = 2200.f;
constexpr float HalfSweep = 100.f;
constexpr float SweepSeconds = 2.6f;
constexpr float AirFlameTravel = .10f;
constexpr float GroundRushStart = AirFlameTravel + .05f;

float SweepAngle(float Time)
{
	// Hold the first lane until the flame has reached the outer arena.
	return FMath::Lerp(-HalfSweep, HalfSweep, FMath::Clamp((Time - .32f) / (SweepSeconds - .32f), 0.f, 1.f));
}

float GroundRushDistance(float Time)
{
	return 500000.f * FMath::Square(FMath::Max(Time - GroundRushStart, 0.f));
}
constexpr float BlinkWarningSeconds = 1.8f;
constexpr float BlinkArrivalSeconds = .2f;
constexpr float BlastChargeSeconds = 2.4f;
constexpr float FirstSweepInhaleSeconds = 2.2f;
constexpr float SecondSweepInhaleSeconds = 6.0f;
constexpr float SweepFlightPlayRate = 1.6f / SweepSeconds;

float SweepWindupSeconds(int32 SweepNumber)
{
	return BlinkArrivalSeconds + (SweepNumber == 2 ? SecondSweepInhaleSeconds : FirstSweepInhaleSeconds);
}
constexpr float SweepRecoverySeconds = .6f;
constexpr float SpearRadius = 45.f;
constexpr float SpearLength = 210.f;
constexpr float SpearFormationSeconds = 1.4f;
constexpr float FollowupSpearFormation = .55f;
constexpr float SpearRecoverySeconds = .18f;
constexpr float SpearBrakeSeconds = .50f;
constexpr float SpearAccelerationSeconds = .12f;
constexpr float ReturnSeconds = .4f;
constexpr int32 SpearCount = 3;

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

	// 지금은 기존 흑관 에셋과 새 범위 공격 팩을 빌려 쓴다. 전용 에셋이 생기면 값만 바꾼다.
	const FSoftObjectPath CrystalFlower(TEXT("/Game/External/__AoeVFX/NS/NS_AOE_CrystalFlower.NS_AOE_CrystalFlower"));
	AbsorbCrystalEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockRelease")));
	// Hold the ground marker at the intended impact point until the thrown rock lands.
	PillarWarningEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")), 1.3f);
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
	SpearEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_Fireball_Rage")), .55f);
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
		     StaggerMontage.ToSoftObjectPath(), FinalBreathMesh.ToSoftObjectPath(), GroundFlameMesh.ToSoftObjectPath(), BlinkFlameMesh.ToSoftObjectPath(), SpearTipMesh.ToSoftObjectPath(), SpearTipMaterial.ToSoftObjectPath(), CollapseAfterglowCard.ToSoftObjectPath()})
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
			Monster->PlayAnimMontage(Roar, Roar->GetPlayLength() / 1.4f);
		}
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
		if (UAnimInstance* Anim = Mesh->GetAnimInstance(); SweepNumber == 2 && Anim && Playing && Anim->Montage_IsPlaying(Playing))
		{
			Anim->Montage_SetPlayRate(Playing, SweepFlightPlayRate);
		}
		StopEffect(Charge);
		SprayCountdown = 0.f;
		PlaySoundAttached(BreathSound, Mesh, BreathSocket);
		break;
	}
	case EknightCrystalCollapseStage::SpearWarning:
		Charge = SpawnEffectAttached(SpearWarningEffect, ChestSocket);
		PlaySoundAttached(SpearWarningSound, Mesh, ChestSocket);
		break;
	case EknightCrystalCollapseStage::Spear:
		StopEffect(Charge);
		Spear = SpawnEffect(SpearEffect, SpearPosition, (SpearBend - SpearStart).Rotation());
		Loop = PlaySoundAttached(SpearFlySound, Spear.Get());
		break;
	case EknightCrystalCollapseStage::Reflected:
		ShatterSpear();
		SpawnEffect(SpearReflectEffect, SpearPosition);
		PlaySound(SpearReflectSound, SpearPosition);
		break;
	case EknightCrystalCollapseStage::Blast:
		StopEffect(Charge);
		bBlasted = true;
		SpawnEffect(BlastEffect, Feet);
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
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ImpactSpear(const FVector& At)
{
	StopSpearMarker();
	RemoveSpearTip();
	StopEffect(Spear);
	StopSound(Loop);
	SpawnEffect(SpearImpactEffect, At);
	PlaySound(SpearImpactSound, At);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopPresentation()
{
	StopBreathVolume();
	StopFlameSprayer(false);
	StopOverloadGround();
	StopBlinkFlame();
	StopFinalBreath();
	StopSpearMarker();
	ClearSpearFragments();
	ClearAbsorbShards();
	for (auto& Mark : LandingMarks) StopEffect(Mark);
	LandingMarks.Reset();
	RemoveSpearTip();
	// After the blast the remaining smoke and sound belong to the ending; any other exit (raid lost, boss removed) cuts everything.
	StopEffect(Charge);
	StopEffect(Spear);
	for (TWeakObjectPtr<UNiagaraComponent>& Mark : BlinkMarks)
	{
		StopEffect(Mark);
	}
	StopSound(Loop);
	if (!bBlasted)
	{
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
	if (Playing && Boss->PlayAnimMontage(Playing, Playing->GetPlayLength() / AbsorbSeconds) > 0.f)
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
		for (float Offset : {0.f, 14.f, -14.f, 26.f, -26.f})
		{
			const FVector Dir = Forward.RotateAngleAxis(I * 72.f + Offset, FVector::UpVector);
			FVector Ground;
			if (!GroundAt(Layout + Dir * 2600.f, Ground) || FVector::Dist2D(Layout, Ground) < 2250. ||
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
	FknightThrownRockImpact Impact = Throw->GetRockImpact();
	if (USoundBase* Sound = PillarRiseSound.Get()) Impact.EmbedSound = Sound;
	Impact.BodyRadius = 0.f;
	Impact.Radius = 150.f;
	Impact.KnockbackSpeed = 0.f;
	Impact.HitParams = FknightMeleeHitParams();
	Impact.HitParams.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Impact.HitParams.BaseDamage = 12.f;
	Impact.HitParams.MotionValue = Impact.HitParams.PoiseDamage = 0.f;
	Impact.HitParams.bCanBeParried = Impact.HitParams.bParryBuildsPoise = false;
	Impact.HitParams.HitStopDuration = Impact.HitParams.ParryHitStopDuration = 0.f;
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

bool UknightGameplayAbility_HeukgwanCrystalCollapse::IsFirstBreathLandingClear(const FVector& Ground) const
{
	// The body turns through the attack. Reserve room for either wing at every yaw, including beside low pillars.
	for (const auto& Weak : GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->GetCrystals())
	{
		const auto* Rock = Weak.Get();
		if (!Rock || !Rock->IsCover()) continue;
		const FBox Box = Rock->GetRootComponent()->GetBounds().GetBox();
		if (Box.ComputeSquaredDistanceToPoint(FVector(Ground.X, Ground.Y, Box.GetCenter().Z)) < FMath::Square(FirstBreathWingClearance))
		{
			return false;
		}
	}
	// Also reject cliff faces and blocking volumes in the space occupied by the raised wings.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseWingClearance), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	const FVector Extent(FirstBreathWingClearance, FirstBreathWingClearance, 650.f);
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
		const auto FindOnRing = [&](const FVector& Origin, float Radius)
		{
			for (int32 I = 0; I < 32; ++I)
			{
				const float Angle = ((I + 1) / 2) * (I % 2 ? 11.25f : -11.25f);
				const FVector Probe = Origin + Away.RotateAngleAxis(Angle, FVector::UpVector) * Radius;
				FVector Ground;
				if (BlinkGroundAt(Probe, Ground) && FVector::Dist2D(Ground, Boss->GetActorLocation()) >= 1200.f &&
				    IsFirstBreathLandingClear(Ground))
				{
					BlinkDestination = Ground;
					return true;
				}
			}
			return false;
		};
		bool bFound = false;
		for (float Radius : {3000.f, 3600.f, 4200.f, 5000.f, 6000.f, 7200.f})
		{
			if ((bFound = FindOnRing(At, Radius))) break;
		}
		// Near an arena edge the player-centered rings can miss the remaining open ground.
		for (float Radius : {3600.f, 4800.f, 6000.f, 7200.f})
		{
			if (bFound || (bFound = FindOnRing(Layout, Radius))) break;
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
		for (const auto& Weak : Pillars)
		{
			const auto* Rock = Weak.Get();
			if (!Rock || !Rock->IsCover())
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
	if (bMoves && ((bFirst && !IsFirstBreathLandingClear(BlinkDestination)) ||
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
		PlaySoundAttached(BlinkArriveSound, Boss->GetMesh(), TEXT("spine_02"));
	}
	if (bCenterBlink)
	{
		SetStage(EknightCrystalCollapseStage::BlastWarning);
		return;
	}
	// The BlinkBack montage contains three normal-attack damage notifies. Reuse its flight
	// motion and slot; only this ability owns hit windows and cover consumption during the finale.
	UAnimMontage* Montage = BlinkMontage.LoadSynchronous();
	UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
	if (Anim && Montage && !Montage->SlotAnimTracks.IsEmpty())
	{
		const FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[0];
		if (const FAnimSegment* Segment = Slot.AnimTrack.GetSegmentAtTime(3.f))
		{
			// Stretch the same inhaling pose sequence. Both breaths reach the authored firing pose at spray onset.
			const float WindupTrackLength = SweepWindupSeconds(1) * SweepFlightPlayRate;
			const float WindupRate = WindupTrackLength / SweepWindupSeconds(SweepNumber);
			Playing = Anim->PlaySlotAnimationAsDynamicMontage(Segment->GetAnimReference(), Slot.SlotName, .15f, .2f, WindupRate, 1, -1.f,
			    FMath::Max(0.f, Segment->ConvertTrackPosToAnimPos(3.f) - WindupTrackLength));
		}
	}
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
	const float OldAngle = SweepAngle(Before);
	const float Angle = SweepAngle(Age);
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
		if (Tracked ? FMath::Abs(Yaw) > 6.f : (Yaw < OldAngle - 6.f || Yaw > Angle + 6.f))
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
	if (Age < SweepSeconds)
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

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::SpearPoint(float Alpha) const
{
	return FMath::Lerp(FMath::Lerp(SpearStart, SpearBend, Alpha), FMath::Lerp(SpearBend, SpearEnd, Alpha), Alpha);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PrepareSpear()
{
	APawn* Hero = Target();
	if (!Hero)
	{
		FinishPattern();
		return;
	}
	++SpearNumber;
	SpearEnd = Hero->GetActorLocation();
	Boss->SetActorRotation((SpearEnd - Boss->GetActorLocation()).GetSafeNormal2D().Rotation());
	UpdateSpearPath();
	if (UStaticMesh* Mesh = SpearTipMesh.LoadSynchronous())
	{
		UStaticMeshComponent* Tip = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Tip->SetStaticMesh(Mesh);
		Tip->SetMaterial(0, SpearTipMaterial.LoadSynchronous());
		Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Tip->SetGenerateOverlapEvents(false);
		Tip->SetCanEverAffectNavigation(false);
		Tip->SetCastShadow(false);
		SpearTip = Tip;
		PoseSpearTip(SpearBend - SpearStart, .15f);
		Tip->RegisterComponent();
	}
	SetStage(EknightCrystalCollapseStage::SpearWarning);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateSpearPath()
{
	// The warning tracks the animated chest, but its target stays where the player was at warning entry.
	SpearStart = Chest();
	SpearPosition = SpearStart;
	const FVector Side = FVector::CrossProduct(FVector::UpVector, (SpearEnd - SpearStart).GetSafeNormal2D());
	// Approach from opposite sides, then over the top. Increase the bow on the same side if the nearest route clips cover.
	const FVector Bow = SpearNumber == 3 ? FVector::UpVector : (SpearNumber == 1 ? Side : -Side);
	const float Offset = FMath::Clamp(float(FVector::Dist2D(SpearStart, SpearEnd)) * .48f, 650.f, 2200.f);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpearPath), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	const FCollisionShape Shape = FCollisionShape::MakeSphere(SpearRadius);
	constexpr int32 Steps = 28;
	for (float Scale : {1.f, 1.5f, 2.2f, 3.2f})
	{
		SpearBend = (SpearStart + SpearEnd) * .5f + Bow * (Offset * Scale);
		float Distances[Steps + 1] = {};
		FVector From = SpearStart;
		bool bBlocked = false;
		for (int32 I = 1; I <= Steps; ++I)
		{
			const FVector To = SpearPoint(float(I) / Steps);
			Distances[I] = Distances[I - 1] + FVector::Distance(From, To);
			if (GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Pawn, Shape, Query))
			{
				bBlocked = true;
				break;
			}
			From = To;
		}
		BrakeAlpha = .5f;
		if (bBlocked) continue;
		// Keep the old flight clock until at least half the arc has been travelled and the final line past cover is clear.
		for (int32 I = 1; I <= Steps; ++I)
		{
			if (Distances[I] < Distances[Steps] * .5f) continue;
			const float Alpha = float(I) / Steps;
			BrakeAlpha = Alpha;
			if (!GetWorld()->SweepTestByChannel(SpearPoint(Alpha), SpearEnd, FQuat::Identity, ECC_Pawn, Shape, Query))
			{
				break;
			}
		}
		if (BrakeAlpha < .9f) break;
	}
	SpearTime = FMath::Max(.65f, float(FVector::Dist(SpearStart, SpearBend) + FVector::Dist(SpearBend, SpearEnd)) / 1850.f);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PoseSpearTip(const FVector& Direction, float Growth)
{
	UStaticMeshComponent* Tip = SpearTip.Get();
	if (!Tip || Direction.IsNearlyZero()) return;
	const FVector Axis = Direction.GetSafeNormal();
	const FBox Bounds = Tip->GetStaticMesh()->GetBoundingBox();
	const FVector Extent = Bounds.GetExtent();
	const double WidthScale = 28. / FMath::Max(1., FMath::Max(Extent.X, Extent.Y));
	const double LengthScale = SpearLength / FMath::Max(1., Extent.Z * 2.);
	const FVector Scale = FVector(WidthScale, WidthScale, LengthScale) * Growth;
	// Grow outwards from the chest. As it leaves the boss the shaft trails the swept sphere.
	const double Travel = FVector::Distance(SpearStart, SpearPosition);
	const double Lead = Stage == EknightCrystalCollapseStage::Reflected ? SpearRadius :
		FMath::Lerp(SpearLength, SpearRadius, FMath::Min(Travel / (4. * SpearLength), 1.));
	const FQuat Rotation = FRotationMatrix::MakeFromZ(Axis).ToQuat();
	const FVector LocalTip(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z);
	const FVector Origin = SpearPosition + Axis * (Lead * Growth) - Rotation.RotateVector(LocalTip * Scale);
	Tip->SetWorldTransform(FTransform(Rotation, Origin, Scale));
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RemoveSpearTip()
{
	if (UStaticMeshComponent* Tip = SpearTip.Get())
	{
		Tip->DestroyComponent();
		SpearTip.Reset();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopSpearMarker()
{
	if (SpearMarkerId)
	{
		if (auto* Warnings = UWorld::GetSubsystem<UknightAttackWarningSubsystem>(GetWorld())) Warnings->Stop(SpearMarkerId);
		SpearMarkerId = 0;
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ShatterSpear()
{
	StopSpearMarker();
	StopEffect(Spear);
	StopSound(Loop);
	// The pieces are adjacent cuts of the projectile. Only the first mesh carries its point.
	const FVector FanAxis = FRotationMatrix::MakeFromX(DeflectionDirection).GetUnitAxis(EAxis::Z);
	for (int32 Index = 0; Index < SpearShardMeshes.Num(); ++Index)
	{
		UStaticMesh* Mesh = SpearShardMeshes[Index].LoadSynchronous();
		if (!Mesh) continue;
		// Tip travels farthest; shaft and heel pairs peel away on either side.
		const float Fan = ((Index + 1) / 2) * (Index % 2 ? -21.f : 21.f);
		const FVector Out = DeflectionDirection.RotateAngleAxis(Fan, FanAxis);
		const float Speed = 940.f - 55.f * Index;
		auto* Piece = NewObject<UStaticMeshComponent>(Boss.Get(), NAME_None, RF_Transient);
		Piece->SetStaticMesh(Mesh);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		FRotator Pose = Out.Rotation();
		Pose.Roll = 38.f - 18.f * Index;
		Piece->SetWorldTransform(FTransform(Pose, ReturnStart, FVector(.62f, .74f, 1.6f)));
		Piece->RegisterComponent();
		FSpearFragment& Fragment = SpearFragments.AddDefaulted_GetRef();
		Fragment.Mesh = Piece;
		Fragment.Velocity = Out * Speed;
		Fragment.Spin = (Index % 2 ? -1.f : 1.f) * (150.f + 30.f * Index);
		Fragment.bCanBounce = Index >= 3;
	}
	RemoveSpearTip();
	// Only a shard of energy returns to the chest. The shaft breaks at the actual parry contact.
	Spear = SpawnEffect(SpearEffect, ReturnStart, (Chest() - ReturnStart).Rotation());
	if (Spear.IsValid()) Spear->SetWorldScale3D(FVector(SpearEffect.Scale * .45f));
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

void UknightGameplayAbility_HeukgwanCrystalCollapse::AdvanceSpear(float Before)
{
	const FVector Previous = SpearPosition;
	const float BrakeStart = SpearTime * BrakeAlpha;
	const float BrakeAge = Age - BrakeStart;
	float Alpha = Age / SpearTime;
	if (BrakeAge >= 0.f)
	{
		const float SlowRate = FMath::Min(.22f / SpearTime, .2f * (1.f - BrakeAlpha) / SpearBrakeSeconds);
		Alpha = BrakeAlpha + SlowRate * FMath::Min(BrakeAge, SpearBrakeSeconds);
		if (BrakeAge < SpearBrakeSeconds && Before < BrakeStart && SpearTip.IsValid())
		{
			FknightAttackWarningSettings Marker;
			Marker.bEnabled = Marker.bParryable = true;
			Marker.Offset = FVector::UpVector * 45.f;
			if (auto* Warnings = GetWorld()->GetSubsystem<UknightAttackWarningSubsystem>())
			{
				SpearMarkerId = Warnings->Start(SpearTip.Get(), Marker, SpearBrakeSeconds - BrakeAge);
			}
		}
		if (BrakeAge >= SpearBrakeSeconds)
		{
			StopSpearMarker();
			const float Rush = BrakeAge - SpearBrakeSeconds;
			const float Ramp = FMath::Min(Rush, SpearAccelerationSeconds);
			const float FastRate = 2.3f / SpearTime;
			Alpha += Ramp * (SlowRate + .5f * (FastRate - SlowRate) * Ramp / SpearAccelerationSeconds) + (Rush - Ramp) * FastRate;
		}
	}
	Alpha = FMath::Min(Alpha, 1.f);
	SpearPosition = SpearPoint(Alpha);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpear), false, Boss.Get());
	FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_Destructible);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, Previous, SpearPosition, FQuat::Identity, Objects, FCollisionShape::MakeSphere(SpearRadius), Query);
	for (const FHitResult& Contact : Hits)
	{
		if (auto* Player = Cast<APawn>(Contact.GetActor()); Player && Player->IsPlayerControlled())
		{
			if (Hit(*Player, 14.f, true, Previous) == EknightHitOutcome::Parried)
			{
				// Use the final segment of the curved flight, including its descent around cover.
				DeflectionDirection = (Previous - SpearPosition).GetSafeNormal();
				if (DeflectionDirection.IsNearlyZero())
				{
					DeflectionDirection = (SpearBend - Previous).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
				}
				SpearPosition = Contact.ImpactPoint;
				ReturnStart = SpearPosition;
				SetStage(EknightCrystalCollapseStage::Reflected);
			}
			else
			{
				ImpactSpear(Contact.Location);
				SetStage(EknightCrystalCollapseStage::SpearRecovery);
			}
			return;
		}
		const auto* Component = Contact.GetComponent();
		if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
		{
			ImpactSpear(Contact.Location);
			SetStage(EknightCrystalCollapseStage::SpearRecovery);
			return;
		}
	}
	PoseSpearTip(SpearPosition - Previous, 1.f);
	if (Spear.IsValid())
	{
		Spear->SetWorldLocationAndRotation(SpearPosition, (SpearPosition - Previous).Rotation());
	}
	if (Alpha >= 1.f)
	{
		ImpactSpear(SpearPosition);
		SetStage(EknightCrystalCollapseStage::SpearRecovery);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AfterSpear()
{
	if (SpearNumber < SpearCount)
	{
		PrepareSpear();
	}
	else
	{
		++SweepNumber;
		if (!WarnBlink(false))
		{
			FinishPattern();
		}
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
		if (Alpha >= 1.f) SetStage(EknightCrystalCollapseStage::Rise);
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
			PlaySoundAttached(BreathChargeSound, Boss->GetMesh(), BreathSocket);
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
			if (SweepNumber == 1)
			{
				PrepareSpear();
			}
			else if (!WarnBlink(true))
			{
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::SpearWarning:
	{
		const float Formation = SpearNumber == 1 ? SpearFormationSeconds : FollowupSpearFormation;
		SpearPosition = SpearStart = Chest();
		if (Age >= Formation) UpdateSpearPath();
		PoseSpearTip(SpearBend - SpearStart, FMath::Lerp(.15f, 1.f, FMath::Min(Age / Formation, 1.f)));
		if (Age >= Formation) SetStage(EknightCrystalCollapseStage::Spear);
		break;
	}
	case EknightCrystalCollapseStage::Spear:
		AdvanceSpear(Before);
		break;
	case EknightCrystalCollapseStage::SpearRecovery:
		if (Age >= SpearRecoverySeconds)
		{
			AfterSpear();
		}
		break;
	case EknightCrystalCollapseStage::Reflected:
	{
		const float Life = FMath::Clamp(Age / ReturnSeconds, 0.f, 1.f);
		SpearPosition = FMath::Lerp(ReturnStart, Chest(), Life);
		if (Spear.IsValid())
		{
			Spear->SetWorldLocationAndRotation(SpearPosition, (Chest() - ReturnStart).Rotation());
		}
		if (Life >= 1.f)
		{
			ImpactSpear(SpearPosition);
			Playing = StaggerMontage.LoadSynchronous();
			Boss->PlayAnimMontage(Playing);
			SetStage(EknightCrystalCollapseStage::Stagger);
		}
		break;
	}
	case EknightCrystalCollapseStage::Stagger:
		if (Age >= .85f)
		{
			AfterSpear();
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
		if (Stage == EknightCrystalCollapseStage::Spear || Stage == EknightCrystalCollapseStage::Reflected)
		{
			DrawDebugSphere(GetWorld(), SpearPosition, SpearRadius, 12, FColor::Purple, false, 0.f);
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
