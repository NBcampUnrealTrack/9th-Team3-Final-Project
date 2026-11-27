#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/AssetManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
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
constexpr float HalfSweep = 100.f;
constexpr float SweepSeconds = 1.6f;
constexpr float SpearRadius = 45.f;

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
	AbsorbMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_CrystalAbsorb.AM_Heukgwan_CrystalAbsorb"));
	BlinkMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BlinkBack.AM_Heukgwan_BlinkBack"));
	StaggerMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Hit.AM_Heukgwan_Hit"));

	// 지금은 기존 흑관 에셋과 새 범위 공격 팩을 빌려 쓴다. 전용 에셋이 생기면 값만 바꾼다.
	const FSoftObjectPath CrystalFlower(TEXT("/Game/External/__AoeVFX/NS/NS_AOE_CrystalFlower.NS_AOE_CrystalFlower"));
	AbsorbCrystalEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockRelease")));
	// Same telegraph a crystal shows before it regrows, so the player reads it as "a rock is coming up here".
	PillarWarningEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")), 1.3f);
	// The destination usually sits behind a pillar; shards gather at the height Heukgwan appears so the mark clears the cover.
	BlinkWarningEffects.Add(MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltCharge")), 1.f, {}, {}, 650.f));
	BlinkWarningEffects.Add(MakeEffect(CrystalFlower, 1.f, {TEXT("Fog")}));
	BlinkDepartEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkDepart")));
	BlinkArriveEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkSmoke")));
	BlinkTrailEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BlinkTrail")));
	// The finale breathes black flame whether or not Heukgwan is enraged.
	BreathChargeEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathCharge_Rage")));
	BreathChargeRageEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathCharge_Rage")));
	BreathSprayEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathSprayLong_Rage")));
	BreathSprayRageEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_BreathSprayLong_Rage")));
	PillarCrackEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockDust")));
	PillarBreakEffect = MakeEffect(CrystalFlower, 1.f, {TEXT("FinalRock"), TEXT("FinalFog")}, {{TEXT("User._AoeVfxDuration"), .25f}});
	SpearWarningEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_RockForm")), .5f);
	SpearEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_Fireball_Rage")));
	SpearImpactEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Dark/NS_Hit_Dark_Once.NS_Hit_Dark_Once")));
	SpearReflectEffect = MakeEffect(FSoftObjectPath(TEXT("/Game/SlashTrail_SoftTofu/Niagara/Dark/NS_Hit_Dark_Once.NS_Hit_Dark_Once")));
	BlastChargeEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltCharge")));
	BlastEffect = MakeEffect(AssetIn(HeukgwanFX, TEXT("NS_Heukgwan_UltBlast")));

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
	// The finale starts on the killing blow; load its presentation ahead so nothing pops in late.
	TArray<FSoftObjectPath> Paths;
	TArray<const FknightCollapseEffect*> All = {&AbsorbCrystalEffect, &PillarWarningEffect, &BlinkDepartEffect, &BlinkArriveEffect, &BlinkTrailEffect,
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
	for (const TSoftObjectPtr<USoundBase>* Sound : {&AbsorbLoopSound, &PillarWarningSound, &PillarRiseSound, &BlinkWarningSound, &BlinkArriveSound,
		     &BreathChargeSound, &BreathSound, &PillarCrackSound, &PillarBreakSound, &SpearWarningSound, &SpearFlySound, &SpearImpactSound,
		     &SpearReflectSound, &BlastRiseSound, &BlastSound, &CollapseSound})
	{
		if (!Sound->IsNull()) Paths.AddUnique(Sound->ToSoftObjectPath());
	}
	for (const FSoftObjectPath& Asset : {PillarClass.ToSoftObjectPath(), AbsorbMontage.ToSoftObjectPath(), BlinkMontage.ToSoftObjectPath(),
		     StaggerMontage.ToSoftObjectPath()})
	{
		if (!Asset.IsNull()) Paths.AddUnique(Asset);
	}
	if (!Paths.IsEmpty())
	{
		Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	if (Preload.IsValid()) Preload->ReleaseHandle();
	Preload.Reset();
	Super::OnRemoveAbility(ActorInfo, Spec);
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
			SpawnEffect(PillarWarningEffect, At);
		}
		PlaySound(PillarWarningSound, Layout);
		break;
	case EknightCrystalCollapseStage::Rise:
		PlaySound(PillarRiseSound, Layout);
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
		PlaySound(BlinkWarningSound, BlinkDestination);
		break;
	case EknightCrystalCollapseStage::BreathReady:
		bRageBreath = UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(Boss.Get());
		Charge = SpawnEffectAttached(bRageBreath ? BreathChargeRageEffect : BreathChargeEffect, BreathSocket);
		PlaySoundAttached(BreathChargeSound, Mesh, BreathSocket);
		break;
	case EknightCrystalCollapseStage::Sweep:
		StopEffect(Charge);
		SprayCountdown = 0.f;
		PlaySoundAttached(BreathSound, Mesh, BreathSocket);
		break;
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
		SpawnEffect(SpearReflectEffect, SpearPosition);
		PlaySound(SpearReflectSound, SpearPosition);
		break;
	case EknightCrystalCollapseStage::BlastWarning:
		Charge = SpawnEffectAttached(BlastChargeEffect, ChestSocket);
		PlaySound(BlastRiseSound, Center);
		break;
	case EknightCrystalCollapseStage::Blast:
		StopEffect(Charge);
		bBlasted = true;
		SpawnEffect(BlastEffect, Feet);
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

void UknightGameplayAbility_HeukgwanCrystalCollapse::SprayBreath(float Delta)
{
	USkeletalMeshComponent* const Mesh = Boss->GetMesh();
	SprayCountdown -= Delta;
	while (SprayCountdown <= 0.f)
	{
		SprayCountdown += BreathSprayInterval;
		// Detached bursts keep flying the way they left, so the sweep leaves a visible trail of fire.
		const FTransform Socket = Mesh->DoesSocketExist(BreathSocket) ? Mesh->GetSocketTransform(BreathSocket) : Mesh->GetComponentTransform();
		const FTransform Burst = FTransform(BreathSprayRotation) * Socket;
		if (UNiagaraComponent* const Component = SpawnEffect(bRageBreath ? BreathSprayRageEffect : BreathSprayEffect, Burst.GetLocation(), Burst.Rotator()))
		{
			Component->SetWorldScale3D(Mesh->GetComponentScale() * (bRageBreath ? BreathSprayRageEffect : BreathSprayEffect).Scale);
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BreakPillar(AknightMonsterCrystal& Rock)
{
	SpawnEffect(PillarBreakEffect, Rock.GetActorLocation());
	PlaySound(PillarBreakSound, Rock.GetActorLocation());
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ImpactSpear(const FVector& At)
{
	StopEffect(Spear);
	StopSound(Loop);
	SpawnEffect(SpearImpactEffect, At);
	PlaySound(SpearImpactSound, At);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopPresentation()
{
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
	if (!Arena.IsValid || !GroundAt(SurfaceSeed, Center) || !Target() || !PillarClass.LoadSynchronous())
	{
		UE_LOG(LogknightAI, Error, TEXT("Crystal collapse could not initialize the arena, player or pillar class."));
		FinishPattern();
		return;
	}
	SweepNumber = SpearNumber = BlinkRetries = 0;
	bBlasted = false;
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Playing = AbsorbMontage.LoadSynchronous();
	Boss->PlayAnimMontage(Playing);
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
			SpawnEffect(AbsorbCrystalEffect, Rock->GetActorLocation());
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
	Age = 0.f;
	Stage = Next;
	OnStageEntered();
	OnStageChanged.Broadcast(Stage);
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::PlanPillars()
{
	APawn* Hero = Target();
	if (!Hero)
	{
		return false;
	}
	const FVector At = Hero->GetActorLocation();
	const FVector TowardCenter = (Center - At).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	Layout = At + TowardCenter * FMath::Min(1100., FVector::Dist2D(At, Center));
	PillarLocations.Reset();
	for (int32 I = 0; I < PillarCount; ++I)
	{
		for (float Offset : {0.f, 18.f, -18.f, 36.f, -36.f, 72.f, 144.f, 216.f})
		{
			// Put the first pillar within walking distance even when the player starts against the arena wall.
			const FVector Dir = TowardCenter.RotateAngleAxis(I * 72.f + Offset, FVector::UpVector);
			const FVector Desired = I == 0 ? At + Dir * 850.f : Layout + Dir * 1050.f;
			FVector Ground;
			if (!GroundAt(Desired, Ground) || FVector::Dist2D(Ground, Center) < 670. ||
			    FVector::Dist2D(Ground, Boss->GetActorLocation()) < 620. ||
			    PillarLocations.ContainsByPredicate([&](const FVector& P) { return FVector::Dist2D(P, Ground) < 550.; }))
			{
				continue;
			}
			PillarLocations.Add(Ground);
			break;
		}
		if (PillarLocations.Num() != I + 1)
		{
			return false;
		}
	}
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RaisePillars()
{
	FActorSpawnParameters Params;
	Params.Owner = Boss.Get();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const FVector& At : PillarLocations)
	{
		auto* Rock = GetWorld()->SpawnActor<AknightMonsterCrystal>(PillarClass.Get(), At, FRotator::ZeroRotator, Params);
		if (!Rock)
		{
			FinishPattern();
			return;
		}
		Pillars.Add(Rock);
		Rock->RaiseCollapsePillar();
	}
	SetStage(EknightCrystalCollapseStage::Rise);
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
	if (FVector::DistSquared2D(Boss->GetActorLocation(), BlinkDestination) > 4.f &&
	    !UknightGameplayAbility_MonsterBlinkBack::BlinkToGround(*Boss, BlinkDestination, Facing))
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
		SpawnBlinkTrail(FromFeet, BlinkDestination);
		SpawnEffect(BlinkArriveEffect, BlinkDestination + FVector(0.f, 0.f, BlinkArriveHeight), Facing);
		PlaySoundAttached(BlinkArriveSound, Boss->GetMesh(), TEXT("spine_02"));
	}
	if (bCenterBlink)
	{
		for (auto& Rock : Pillars)
		{
			if (Rock.IsValid() && Rock->IsCover())
			{
				Rock->SetDrain(1.f);
			}
		}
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
			Playing = Anim->PlaySlotAnimationAsDynamicMontage(Segment->GetAnimReference(), Slot.SlotName, .15f, .2f, 1.f, 1, -1.f,
			    FMath::Max(0.f, Segment->ConvertTrackPosToAnimPos(3.f) - 1.4f));
		}
	}
	AimYaw = Facing.Yaw;
	BreathYaw = AimYaw - HalfSweep;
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
	const float OldAngle = FMath::Lerp(-HalfSweep, HalfSweep, FMath::Clamp(Before / SweepSeconds, 0.f, 1.f));
	const float Angle = FMath::Lerp(-HalfSweep, HalfSweep, FMath::Clamp(Age / SweepSeconds, 0.f, 1.f));
	BreathYaw = AimYaw + Angle;
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Hero || Contacts.Contains(Hero))
		{
			continue;
		}
		const float Yaw = FMath::FindDeltaAngleDegrees(AimYaw, (Hero->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw);
		if (Yaw < OldAngle - 6.f || Yaw > Angle + 6.f)
		{
			continue;
		}
		Contacts.Add(Hero);
		if (auto* Rock = CoverFor(*Hero))
		{
			if (!Blocked.Contains(Rock))
			{
				SpawnEffect(PillarCrackEffect, Rock->GetActorLocation());
				PlaySound(PillarCrackSound, Rock->GetActorLocation());
			}
			Blocked.Add(Rock);
		}
		else
		{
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
	if (SweepNumber == 1)
	{
		PrepareSpear();
	}
	else if (!WarnBlink(true))
	{
		FinishPattern();
	}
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
	Boss->SetActorRotation((Hero->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D().Rotation());
	SpearStart = Chest();
	SpearPosition = SpearStart;
	SpearEnd = Hero->GetActorLocation();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, (SpearEnd - SpearStart).GetSafeNormal2D());
	const float Sign = SpearNumber == 1 ? 1.f : -1.f;
	// Select an arc with clearance around the standing pillars. The endpoint stays fixed after the warning.
	bool bClear = false;
	for (float Offset : {350.f, -350.f, 800.f, -800.f, 1600.f, -1600.f, 3200.f, -3200.f, 5200.f, -5200.f})
	{
		SpearBend = (SpearStart + SpearEnd) * .5f + Side * Sign * Offset;
		bClear = true;
		FVector From = SpearStart;
		for (int32 I = 1; I <= 20 && bClear; ++I)
		{
			const FVector To = SpearPoint(I / 20.f);
			for (auto& Weak : Pillars)
			{
				const auto* Rock = Weak.Get();
				if (!Rock || !Rock->IsCover())
				{
					continue;
				}
				FVector P = Rock->GetActorLocation();
				P.Z = 0;
				if (FMath::PointDistToSegmentSquared(P, FVector(From.X, From.Y, 0), FVector(To.X, To.Y, 0)) <
				    FMath::Square(Rock->GetCoverRadius() + SpearRadius))
				{
					bClear = false;
					break;
				}
			}
			From = To;
		}
		if (bClear)
		{
			break;
		}
	}
	// Even in a tight corner an obstructed spear stops on contact instead of damaging through a pillar.
	SpearTime = FMath::Max(.65f, float(FVector::Dist(SpearStart, SpearBend) + FVector::Dist(SpearBend, SpearEnd)) / 1850.f);
	SetStage(EknightCrystalCollapseStage::SpearWarning);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AdvanceSpear()
{
	const FVector Previous = SpearPosition;
	const float Alpha = FMath::Min(Age / SpearTime, 1.f);
	SpearPosition = SpearPoint(Alpha);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpear), false, Boss.Get());
	FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, Previous, SpearPosition, FQuat::Identity, Objects, FCollisionShape::MakeSphere(SpearRadius), Query);
	for (const FHitResult& Contact : Hits)
	{
		if (auto* Player = Cast<APawn>(Contact.GetActor()); Player && Player->IsPlayerControlled())
		{
			if (Hit(*Player, 14.f, true, Previous) == EknightHitOutcome::Parried)
			{
				SpearPosition = Contact.Location;
				ReturnStart = SpearPosition;
				SetStage(EknightCrystalCollapseStage::Reflected);
			}
			else
			{
				ImpactSpear(Contact.Location);
				AfterSpear();
			}
			return;
		}
		const auto* Component = Contact.GetComponent();
		if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
		{
			ImpactSpear(Contact.Location);
			AfterSpear();
			return;
		}
	}
	if (Spear.IsValid())
	{
		Spear->SetWorldLocationAndRotation(SpearPosition, (SpearPosition - Previous).Rotation());
	}
	if (Age >= SpearTime)
	{
		ImpactSpear(SpearPosition);
		AfterSpear();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AfterSpear()
{
	if (SpearNumber < 2)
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
	const float Before = Age;
	Age += Delta;
	switch (Stage)
	{
	case EknightCrystalCollapseStage::Absorb:
		if (Age >= 1.4f)
		{
			if (PlanPillars())
			{
				SetStage(EknightCrystalCollapseStage::PillarWarning);
			}
			else
			{
				UE_LOG(LogknightAI, Warning, TEXT("Crystal collapse: no complete walkable pillar layout."));
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::PillarWarning:
		if (Age >= .95f)
		{
			for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
				if (!Hero)
				{
					continue;
				}
				for (const FVector& At : PillarLocations)
				{
					if (FVector::DistSquared2D(At, Hero->GetActorLocation()) <= FMath::Square(150.f + Hero->GetSimpleCollisionRadius()))
					{
						Hit(*Hero, 12.f, false, At);
						break;
					}
				}
			}
			RaisePillars();
		}
		break;
	case EknightCrystalCollapseStage::Rise:
		if (Age >= 1.65f)
		{
			SweepNumber = 1;
			if (!WarnBlink(false))
			{
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::BlinkWarning:
		if (Age >= 1.f)
		{
			Blink();
		}
		break;
	case EknightCrystalCollapseStage::BreathReady:
		if (Age >= 1.4f)
		{
			SetStage(EknightCrystalCollapseStage::Sweep);
		}
		break;
	case EknightCrystalCollapseStage::Sweep:
		SprayBreath(Delta);
		Sweep(Before);
		break;
	case EknightCrystalCollapseStage::SpearWarning:
		if (Age >= .8f)
		{
			SetStage(EknightCrystalCollapseStage::Spear);
		}
		break;
	case EknightCrystalCollapseStage::Spear:
		AdvanceSpear();
		break;
	case EknightCrystalCollapseStage::Reflected:
		SpearPosition = FMath::Lerp(ReturnStart, Chest(), FMath::Min(Age / .4f, 1.f));
		if (Spear.IsValid())
		{
			Spear->SetWorldLocationAndRotation(SpearPosition, (Chest() - ReturnStart).Rotation());
		}
		if (Age >= .4f)
		{
			ImpactSpear(SpearPosition);
			Playing = StaggerMontage.LoadSynchronous();
			Boss->PlayAnimMontage(Playing);
			SetStage(EknightCrystalCollapseStage::Stagger);
		}
		break;
	case EknightCrystalCollapseStage::Stagger:
		if (Age >= .85f)
		{
			AfterSpear();
		}
		break;
	case EknightCrystalCollapseStage::BlastWarning:
		if (Age >= 1.2f)
		{
			BeginBlast();
		}
		break;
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
	SetStage(EknightCrystalCollapseStage::Inactive);
	Super::EndAbility(Handle, Info, Activation, bReplicateEnd, bCancelled);
}
