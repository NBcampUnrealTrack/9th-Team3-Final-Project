#include "Monster/knightMonsterCrystal.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterCrystalAbsorb.h"
#include "Algo/AnyOf.h"
#include "Combat/KnightHapticsBridge.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightRockApproachCameraModifier.h"
#include "Monster/knightFxQuads.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "ProceduralMeshComponent.h"
#include "System/knightGameplayTags.h"
#include "System/knightTeams.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "knight.h"

namespace
{
	void DrawCrystalAreaDebug(const UWorld* World, const FVector& Center, float Radius, int32 HitCount, float Duration)
	{
#if !UE_BUILD_SHIPPING
		if (World && knightMonsterDebug::ShouldDrawAttacks())
		{
			DrawDebugSphere(World, Center, Radius, 16, HitCount > 0 ? FColor::Red : FColor::Green, false, Duration);
		}
#endif
	}
}

AknightMonsterCrystal::AknightMonsterCrystal()
{
	DeflectHint = NSLOCTEXT("knightMonsterCrystal", "DeflectHint", "일반 공격은 튕겨 나가며, 강공격으로 결정을 파괴할 수 있습니다.");
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	// 플레이어 근접 판정(Pawn·PhysicsBody·Destructible 오브젝트)에 맞고, 플레이어 캡슐·투사체(WorldStatic 트레이스)를 막는다.
	// 카메라와 시야(Visibility)는 통과한다. 시야를 막으면 결정 뒤에 숨은 플레이어를 몬스터 AI가 놓친다.
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionObjectType(ECC_Destructible);
	Mesh->SetCollisionResponseToAllChannels(ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Mesh->SetGenerateOverlapEvents(false);
	// 몬스터는 정적 내비메시로 쫓아온다. 결정 때문에 길이 끊기면 안 된다(몬스터 캡슐은 결정 둘레를 미끄러져 돌아간다).
	Mesh->SetCanEverAffectNavigation(false);
	// 궁극기 안개처럼 바닥에 까는 데칼이 바위 표면에 칠해지지 않게 한다.
	Mesh->SetReceivesDecals(false);
	Mesh->SetMobility(EComponentMobility::Movable);

	// 몬스터 전용 벽: 오브젝트 채널이 MonsterWall이라 그 채널을 Block하는 몬스터 캡슐만 막힌다.
	// 몬스터 캡슐(Pawn)에만 Block으로 반응하고, 플레이어 캡슐은 MonsterWall에 Ignore라 지나간다. 반지름은 Blueprint에서 준다.
	auto MakeMonsterWall = [this](const FName Name)
	{
		USphereComponent* const Wall = CreateDefaultSubobject<USphereComponent>(Name);
		Wall->SetupAttachment(Mesh);
		Wall->InitSphereRadius(0.f);
		Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wall->SetCollisionObjectType(ECC_knightMonsterWall);
		Wall->SetCollisionResponseToAllChannels(ECR_Ignore);
		Wall->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Wall->SetGenerateOverlapEvents(false);
		Wall->SetCanEverAffectNavigation(false);
		Wall->CanCharacterStepUpOn = ECB_No;
		// 흑관 캡슐 아래 반구 중심 높이쯤에 두면 닿는 면이 수평이라 위로 타고 오르지 않는다.
		Wall->SetRelativeLocation(FVector(0.f, 0.f, 300.f));
		return Wall;
	};
	MonsterWallA = MakeMonsterWall(TEXT("MonsterWallA"));
	MonsterWallB = MakeMonsterWall(TEXT("MonsterWallB"));

	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));

	DetonateAbilityTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Ability.Attack.Heavy"), false));

	static ConstructorHelpers::FObjectFinderOptional<USoundBase> ChunkThud(TEXT("/Game/Knight/Creatures/Heukgwan/Sounds/S_Heukgwan_Rock_Embed.S_Heukgwan_Rock_Embed"));
	ChunkLandSound = ChunkThud.Get();
	ExplosionHitParams.BaseDamage = 300.f;
	ExplosionHitParams.MotionValue = 0.f;
	ExplosionHitParams.PoiseDamage = 60.f;
	ExplosionHitParams.bCanBeParried = false;
}

UAbilitySystemComponent* AknightMonsterCrystal::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

FGenericTeamId AknightMonsterCrystal::GetGenericTeamId() const
{
	return knightTeams::ToTeamId(EknightTeam::Monster);
}

bool AknightMonsterCrystal::CanReceiveHit(const AActor* Attacker) const
{
	return CollapseBlocksLeft == INDEX_NONE && State != EknightCrystalState::Broken;
}

namespace knightCrystalCrater
{
	/**
	 * 크레이터 메시를 Duration 동안 움직인다. bRise면 땅에서 솟구치고(높이 0.15 → 1), 아니면 머티리얼 Fade 1 → 0으로 흩어지며 조금 가라앉은 뒤 없앤다.
	 * 바위 액터가 먼저 사라져도 끝까지 돌도록 타이머를 크레이터 쪽에 묶는다.
	 */
	static void Animate(AActor* Crater, float Scale, float HeightScale, float Duration, bool bRise)
	{
		UWorld* const World = Crater ? Crater->GetWorld() : nullptr;
		if (!World)
		{
			return;
		}
		const TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
		const double Start = World->GetTimeSeconds();
		const TWeakObjectPtr<AActor> Weak(Crater);
		World->GetTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Crater, [Weak, Handle, Start, Scale, HeightScale, Duration, bRise]()
		{
			AActor* const Actor = Weak.Get();
			if (!Actor)
			{
				return;
			}
			const float Alpha = Duration > 0.f ? FMath::Clamp(static_cast<float>(Actor->GetWorld()->GetTimeSeconds() - Start) / Duration, 0.f, 1.f) : 1.f;
			if (bRise)
			{
				const float Ease = 1.f - FMath::Pow(1.f - Alpha, 3.f);
				Actor->SetActorScale3D(FVector(Scale, Scale, Scale * HeightScale * FMath::Lerp(0.15f, 1.f, Ease)));
			}
			else
			{
				if (const UStaticMeshComponent* const Mesh = Actor->FindComponentByClass<UStaticMeshComponent>())
				{
					if (UMaterialInstanceDynamic* const Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
					{
						Material->SetScalarParameterValue(TEXT("Fade"), 1.f - Alpha);
					}
				}
				Actor->SetActorScale3D(FVector(Scale, Scale, Scale * HeightScale * (1.f - 0.4f * Alpha)));
			}
			if (Alpha >= 1.f)
			{
				Actor->GetWorldTimerManager().ClearTimer(*Handle);
				if (!bRise)
				{
					Actor->Destroy();
				}
			}
		}), 1.f / 60.f, true);
	}
}

void AknightMonsterCrystal::BeginPlay()
{
	Super::BeginPlay();
	// Loading cooked stateless Niagara emitters during native CDO creation can precede Niagara initialization.
	if (!ChunkLandEffect)
	{
		ChunkLandEffect = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Creatures/Heukgwan/VFX/Systems/NS_Heukgwan_FootDust.NS_Heukgwan_FootDust"));
	}
	AbilitySystem->InitAbilityActorInfo(this, this);
	EffectAppliedHandle = AbilitySystem->OnGameplayEffectAppliedDelegateToSelf.AddUObject(this, &ThisClass::HandleEffectApplied);
	for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
	{
		if (UMaterialInstanceDynamic* const Instance = Mesh->CreateDynamicMaterialInstance(Index))
		{
			Materials.Add(Instance);
		}
	}
	UpdateMaterial();
	UpdateHumLoop();
	SyncMonsterWalls();

	UWorld* const World = GetWorld();
	if (UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
	{
		Crystals->Register(this);
	}
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		HandleMonsterSpawned(*It);
	}
	ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::HandleMonsterSpawned));
}

void AknightMonsterCrystal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		World->GetTimerManager().ClearTimer(StateTimer);
		World->GetTimerManager().ClearTimer(ThrownLifeTimer);
		World->GetTimerManager().ClearTimer(PassThroughTimer);
		StopFormEffects();
		FadeCrater();
		if (UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			Crystals->Unregister(this);
		}
	}
	AbilitySystem->OnGameplayEffectAppliedDelegateToSelf.Remove(EffectAppliedHandle);
	if (AknightMonsterCharacterBase* const Monster = Source.Get())
	{
		if (UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent())
		{
			ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(SourceEnragedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AknightMonsterCrystal::HandleMonsterSpawned(AActor* Actor)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Actor);
	if (!Monster)
	{
		return;
	}
	// 바위 위나 안에서 생긴 몬스터도 끼이지 않게 벗어날 때까지 통과시킨다.
	SetMonsterPassThrough(*Monster, !bBlockMonsters || (Mesh->IsCollisionEnabled() && IsOverlappingMonster(*Monster)));
}

bool AknightMonsterCrystal::BlocksMonster(const AActor& Monster) const
{
	if (!bBlockMonsters || !Mesh->IsCollisionEnabled() || State == EknightCrystalState::Broken)
	{
		return false;
	}
	return !PassThroughMonsters.ContainsByPredicate([&Monster](const TWeakObjectPtr<AknightMonsterCharacterBase>& Entry) { return Entry.Get() == &Monster; });
}

void AknightMonsterCrystal::RefreshMonsterBlocking()
{
	if (!bBlockMonsters)
	{
		return;
	}
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		SetMonsterPassThrough(**It, IsOverlappingMonster(**It));
	}
}

bool AknightMonsterCrystal::IsOverlappingMonster(const AknightMonsterCharacterBase& Monster) const
{
	// 바위 모양은 울퉁불퉁해서 엄폐 반경(위에서 본 굵기)으로 잰다. 높이는 보지 않는다(솟아오르는 중에는 아직 땅속이다).
	const UCapsuleComponent* const Capsule = Monster.GetCapsuleComponent();
	const float Reach = CoverRadius + (Capsule ? Capsule->GetScaledCapsuleRadius() : 0.f);
	const FVector Base = RegrowAge >= 0.f ? RestLocation : GetActorLocation();
	if (FVector::DistSquared2D(Monster.GetActorLocation(), Base) < FMath::Square(Reach))
	{
		return true;
	}
	// 몬스터 전용 벽이 엄폐 반경보다 크면 벽 안에 든 것도 겹침이다. 솟아오른 벽 안에 갇혀 밀려나며 튀지 않게, 벗어날 때까지 통과시킨다.
	const float CapsuleRadius = Capsule ? Capsule->GetScaledCapsuleRadius() : 0.f;
	for (const USphereComponent* const Wall : {MonsterWallA.Get(), MonsterWallB.Get()})
	{
		if (UsesMonsterWall(Wall))
		{
			const FVector Center = Base + (Wall->GetComponentLocation() - GetActorLocation());
			if (FVector::DistSquared2D(Monster.GetActorLocation(), Center) < FMath::Square(Wall->GetScaledSphereRadius() + CapsuleRadius))
			{
				return true;
			}
		}
	}
	return false;
}

bool AknightMonsterCrystal::UsesMonsterWall(const USphereComponent* const Wall) const
{
	return Wall && !bThrown && bBlockMonsters && Wall->GetUnscaledSphereRadius() > 1.f;
}

void AknightMonsterCrystal::SyncMonsterWalls()
{
	const bool bStanding = Mesh->IsCollisionEnabled() && State != EknightCrystalState::Broken;
	for (USphereComponent* const Wall : {MonsterWallA.Get(), MonsterWallB.Get()})
	{
		if (Wall)
		{
			Wall->SetCollisionEnabled(bStanding && UsesMonsterWall(Wall) ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		}
	}
}

float AknightMonsterCrystal::GetMonsterBlockRadius() const
{
	float Radius = CoverRadius;
	for (const USphereComponent* const Wall : {MonsterWallA.Get(), MonsterWallB.Get()})
	{
		if (UsesMonsterWall(Wall))
		{
			Radius = FMath::Max(Radius, static_cast<float>(FVector::Dist2D(Wall->GetComponentLocation(), GetActorLocation())) + Wall->GetScaledSphereRadius());
		}
	}
	return Radius;
}

void AknightMonsterCrystal::SetMonsterPassThrough(AknightMonsterCharacterBase& Monster, const bool bPassThrough)
{
	if (UCapsuleComponent* const Capsule = Monster.GetCapsuleComponent())
	{
		Capsule->IgnoreActorWhenMoving(this, bPassThrough);
	}
	if (!bBlockMonsters)
	{
		return;
	}
	if (bPassThrough)
	{
		PassThroughMonsters.AddUnique(&Monster);
		if (!GetWorldTimerManager().IsTimerActive(PassThroughTimer))
		{
			GetWorldTimerManager().SetTimer(PassThroughTimer, this, &ThisClass::CheckPassThroughMonsters, 0.2f, true);
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: %s overlaps the rock, passes through until clear."), *GetName(), *Monster.GetName());
	}
	else
	{
		PassThroughMonsters.Remove(&Monster);
	}
}

void AknightMonsterCrystal::CheckPassThroughMonsters()
{
	for (int32 Index = PassThroughMonsters.Num() - 1; Index >= 0; --Index)
	{
		AknightMonsterCharacterBase* const Monster = PassThroughMonsters[Index].Get();
		if (!Monster)
		{
			PassThroughMonsters.RemoveAt(Index);
			continue;
		}
		if (!IsOverlappingMonster(*Monster))
		{
			Monster->GetCapsuleComponent()->IgnoreActorWhenMoving(this, false);
			PassThroughMonsters.RemoveAt(Index);
			UE_LOG(LogknightAI, Log, TEXT("%s: %s cleared the rock, blocked again."), *GetName(), *Monster->GetName());
		}
	}
	if (PassThroughMonsters.IsEmpty())
	{
		GetWorldTimerManager().ClearTimer(PassThroughTimer);
	}
}

void AknightMonsterCrystal::SetContaminationSource(AknightMonsterCharacterBase* InSource)
{
	if (InSource && Source.Get() != InSource)
	{
		if (AknightMonsterCharacterBase* const Old = Source.Get())
		{
			Old->GetAbilitySystemComponent()->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
				.Remove(SourceEnragedHandle);
		}
		Source = InSource;
		SourceEnragedHandle = InSource->GetAbilitySystemComponent()
			->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleSourceEnragedChanged);
	}
}

void AknightMonsterCrystal::Contaminate(AknightMonsterCharacterBase* InSource)
{
	if (CollapseBlocksLeft != INDEX_NONE || bCollapseAbsorbed) return;
	// 이미 오염된 결정은 오염 시간만 처음부터 다시 센다(결정 거두기가 남은 결정을 모두 오염시킬 때).
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated)
	{
		return;
	}
	const bool bNewlyContaminated = State == EknightCrystalState::Normal;
	SetContaminationSource(InSource);
	if (bNewlyContaminated)
	{
		// 오염시킨 몬스터를 향한 면에서 번지기 시작한다. 몬스터가 없으면(치트 등) 정면에서.
		const FVector Center = GetActorLocation();
		const FVector Toward = InSource ? (InSource->GetActorLocation() - Center).GetSafeNormal2D() : GetActorForwardVector();
		const FVector Surface = Center + Toward * Mesh->Bounds.BoxExtent.Size2D() * 0.6 + FVector::UpVector * ContaminationOriginHeight;
		const FVector LocalOrigin = GetActorTransform().InverseTransformPosition(Surface);
		CrackOriginLocal = LocalOrigin;
		bHasCrackOrigin = true;
		for (UMaterialInstanceDynamic* const Instance : Materials)
		{
			Instance->SetVectorParameterValue(ContaminationOriginParameter, FLinearColor(LocalOrigin));
		}
	}
	SetState(EknightCrystalState::Contaminated);
	if (bNewlyContaminated && ContaminateSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ContaminateSound, GetActorLocation());
	}
	GetWorldTimerManager().SetTimer(StateTimer, this, &ThisClass::OnContaminationExpired, ContaminatedTime, false);
	if (bThrown && !bExplodeOnContaminationExpire && GetWorldTimerManager().GetTimerRemaining(ThrownLifeTimer) < ContaminatedTime)
	{
		GetWorldTimerManager().SetTimer(ThrownLifeTimer, this, &ThisClass::OnThrownLifeExpired, ContaminatedTime, false);
	}
	if (AbsorptionHoldCount > 0)
	{
		PauseAbsorptionTimers();
	}
	if (bNewlyContaminated)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: contaminated by %s."), *GetName(), *GetNameSafe(InSource));
	}
}

void AknightMonsterCrystal::SetAbsorptionHeld(bool bHeld)
{
	if (bHeld)
	{
		if (++AbsorptionHoldCount == 1)
		{
			PauseAbsorptionTimers();
		}
		return;
	}
	if (AbsorptionHoldCount == 0 || --AbsorptionHoldCount != 0)
	{
		return;
	}
	if (State == EknightCrystalState::Contaminated)
	{
		GetWorldTimerManager().UnPauseTimer(StateTimer);
	}
	if (bThrown && State != EknightCrystalState::Broken)
	{
		GetWorldTimerManager().UnPauseTimer(ThrownLifeTimer);
	}
}

void AknightMonsterCrystal::PauseAbsorptionTimers()
{
	if (State == EknightCrystalState::Contaminated)
	{
		GetWorldTimerManager().PauseTimer(StateTimer);
	}
	if (bThrown)
	{
		GetWorldTimerManager().PauseTimer(ThrownLifeTimer);
	}
}

void AknightMonsterCrystal::OnContaminationExpired()
{
	if (State != EknightCrystalState::Contaminated)
	{
		return;
	}
	if (bExplodeOnContaminationExpire)
	{
		StartPrime(EExplosionCause::ContaminationExpired);
	}
	else
	{
		SetState(EknightCrystalState::Normal);
	}
}

void AknightMonsterCrystal::OnThrownLifeExpired()
{
	// 자폭이 예약된 오염 상태부터는 오염·예고 타이머가 수명을 결정한다.
	if (State != EknightCrystalState::Priming && !(State == EknightCrystalState::Contaminated && bExplodeOnContaminationExpire))
	{
		Crumble();
	}
}

void AknightMonsterCrystal::StartPrime()
{
	StartPrime(EExplosionCause::PlayerTriggered);
}

void AknightMonsterCrystal::StartPrime(EExplosionCause Cause)
{
	if (State != EknightCrystalState::Contaminated)
	{
		return;
	}
	ExplosionCause = Cause;
	SetState(EknightCrystalState::Priming);
	Prime = 0.f;
	if (PrimeSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, PrimeSound, GetActorLocation());
	}
	if (PrimeTime <= 0.f)
	{
		Explode();
		return;
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Explode(); }), PrimeTime, false);
}

FVector AknightMonsterCrystal::GetCenter() const
{
	return GetActorLocation() + GetActorUpVector() * ChunkCenterHeight * GetActorScale3D().Z;
}

void AknightMonsterCrystal::SetPrimeBeats(float Beats)
{
	for (UMaterialInstanceDynamic* const Instance : Materials)
	{
		Instance->SetScalarParameterValue(TEXT("PrimeBeats"), Beats);
	}
}

void AknightMonsterCrystal::BeginForm(const FVector& Center, AActor* InAimTarget, float Lifetime, const FknightThrownRockForm& InForm)
{
	UWorld* const World = GetWorld();
	if (!Mesh->GetStaticMesh() || !World)
	{
		return;
	}
	bThrown = true;
	FormSettings = InForm;
	AimTarget = InAimTarget;
	GetWorldTimerManager().ClearTimer(StateTimer);
	FinishRegrow();
	// 뭉치는 동안·조준하는 동안·날아가는 동안은 엄폐물도, 타격 대상도 아니다(터진 바위처럼 Broken). 박히면 Normal이 된다.
	SetState(EknightCrystalState::Broken);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SyncMonsterWalls();
	SetActorLocation(Center, false, nullptr, ETeleportType::TeleportPhysics);
	RegrowDepth = Mesh->GetStaticMesh()->GetBoundingBox().Max.Z * GetActorScale3D().Z + 20.f;
	ThrowStart = Center;
	ThrowPhase = EThrowPhase::Forming;
	ThrowAge = 0.f;
	ThrowDuration = FMath::Max(FormSettings.FormTime, 0.2f);
	FlashTime = 0.f;
	GlowFadeAge = -1.f;
	Prime = 0.f;
	if (Materials.IsValidIndex(0))
	{
		Materials[0]->GetScalarParameterValue(FName(TEXT("PrimeBeats")), BasePrimeBeats);
	}
	// 던지는 동안 균열 빛은 맥박 없이 곧게 차고 빠진다(섬광만 박자를 준다).
	SetPrimeBeats(0.f);
	UpdateMaterial();

	const FVector Core = GetCenter();
	const FTransform RockTransform = Mesh->GetComponentTransform();
	UMaterialInstanceDynamic* const RockMaterial = Materials.IsValidIndex(0) ? Materials[0].Get() : nullptr;
	UMaterialInstanceDynamic* const ShardMaterial = Materials.IsValidIndex(1) ? Materials[1].Get() : nullptr;
	BeginSwirl(Core);
	if (FractureChunks.IsEmpty())
	{
		Mesh->SetVisibility(true, true);
	}
	else
	{
		// 조각이 날아와 맞물리는 동안은 바위 대신 조각만 보인다. 조각은 은은하게 빛나는 균열(마법으로 붙드는 중)을 띤다.
		Mesh->SetVisibility(false, true);
		if (RockMaterial)
		{
			FormMaterial = UMaterialInstanceDynamic::Create(RockMaterial->Parent, this);
			FormMaterial->CopyParameterOverrides(RockMaterial);
			FormMaterial->SetScalarParameterValue(PrimeParameter, 0.6f);
			FormMaterial->SetScalarParameterValue(TEXT("PrimeBeats"), 0.f);
		}
		FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockFormWall), false, this);
		for (UStaticMesh* const ChunkMesh : FractureChunks)
		{
			if (!ChunkMesh)
			{
				continue;
			}
			UStaticMeshComponent* const Chunk = NewObject<UStaticMeshComponent>(this);
			Chunk->SetMobility(EComponentMobility::Movable);
			Chunk->SetStaticMesh(ChunkMesh);
			Chunk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Chunk->SetCanEverAffectNavigation(false);
			Chunk->SetGenerateOverlapEvents(false);
			Chunk->SetReceivesDecals(false);
			Chunk->SetWorldScale3D(RockTransform.GetScale3D());
			Chunk->RegisterComponent();
			const TArray<FStaticMaterial>& Slots = ChunkMesh->GetStaticMaterials();
			for (int32 Index = 0; Index < Slots.Num(); ++Index)
			{
				UMaterialInterface* const SlotMaterial = Slots[Index].MaterialSlotName == TEXT("Shard")
					? static_cast<UMaterialInterface*>(ShardMaterial) : static_cast<UMaterialInterface*>(FormMaterial.Get());
				if (SlotMaterial)
				{
					Chunk->SetMaterial(Index, SlotMaterial);
				}
			}
			// 동굴 벽 쪽(수평 아무 방향, 조금 위)에서 뜯겨 나온다. 벽을 못 찾으면 FallbackDistance에서.
			const FVector Direction = FRotator(FMath::FRandRange(8.f, 35.f), FMath::FRandRange(0.f, 360.f), 0.f).Vector();
			FFormPiece Piece;
			Piece.Component = Chunk;
			Piece.Start = Core + Direction * FormSettings.FallbackDistance;
			FHitResult Wall;
			if (World->LineTraceSingleByObjectType(Wall, Core + Direction * 300.f, Core + Direction * FormSettings.WallSearchDistance,
				FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				Piece.Start = Wall.ImpactPoint - Direction * 150.f;
			}
			const FVector Final = RockTransform.GetLocation();
			const float Distance = FVector::Dist(Piece.Start, Final);
			const FVector Side = FVector::CrossProduct(FVector::UpVector, (Final - Piece.Start).GetSafeNormal()).GetSafeNormal();
			// 곧게 오지 않고 위·옆으로 휘어 들어온다.
			Piece.Control = FMath::Lerp(Piece.Start, Final, 0.45f) + FVector::UpVector * Distance * 0.22f + Side * Distance * FMath::FRandRange(-0.3f, 0.3f);
			Piece.StartRotation = FRotator(FMath::FRandRange(-180.f, 180.f), FMath::FRandRange(-180.f, 180.f), FMath::FRandRange(-180.f, 180.f)).Quaternion();
			const float Arrival = ThrowDuration * FMath::FRandRange(0.7f, 1.f);
			Piece.Travel = ThrowDuration * FMath::FRandRange(0.42f, 0.58f);
			Piece.Delay = FMath::Max(0.f, Arrival - Piece.Travel);
			const FVector SwirlLocal = SwirlFrame.UnrotateVector(Piece.Start - Core);
			Piece.SwirlAngle = FMath::Atan2(SwirlLocal.Y, SwirlLocal.X);
			Piece.SwirlHeight = FMath::Clamp(SwirlLocal.Z * 0.15f, -400.f, 400.f);
			Chunk->SetWorldLocationAndRotation(Piece.Start, Piece.StartRotation);
			FormPieces.Add(Piece);
			FormPieceComponents.Add(Chunk);
		}
	}
	if (FormSettings.FormEffect)
	{
		FormEffectComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.FormEffect, Core, FRotator::ZeroRotator,
			FVector(FormSettings.FormEffectScale), true, true, ENCPoolMethod::None);
	}
	if (FormSettings.CoreDistortion)
	{
		CoreDistortionComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.CoreDistortion, Core, FRotator::ZeroRotator,
			FVector(FormSettings.CoreDistortionScale), true, true, ENCPoolMethod::None);
	}
	if (FormSettings.FormSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, FormSettings.FormSound, Core);
	}
	SetActorTickEnabled(true);
	GetWorldTimerManager().SetTimer(ThrownLifeTimer, this, &ThisClass::OnThrownLifeExpired, FMath::Max(Lifetime, 0.1f), false);
}

void AknightMonsterCrystal::UpdateForming(float DeltaSeconds)
{
	const FTransform RockTransform = Mesh->GetComponentTransform();
	const FVector Final = RockTransform.GetLocation();
	const FQuat FinalRotation = RockTransform.GetRotation();
	for (FFormPiece& Piece : FormPieces)
	{
		if (!Piece.Component)
		{
			continue;
		}
		const float Local = ThrowAge - Piece.Delay;
		if (Local < 0.f)
		{
			// 벽에 박힌 채 떨다가 뜯겨 나온다.
			const float Shake = 12.f * FMath::Clamp(ThrowAge / FMath::Max(Piece.Delay, KINDA_SMALL_NUMBER), 0.f, 1.f);
			Piece.Component->SetWorldLocation(Piece.Start + FVector(FMath::Sin(ThrowAge * 97.f), FMath::Cos(ThrowAge * 83.f), FMath::Sin(ThrowAge * 71.f)) * Shake);
			continue;
		}
		if (!Piece.bDeparted)
		{
			Piece.bDeparted = true;
			if (FormSettings.WallDustEffect)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.WallDustEffect, Piece.Start, FRotator::ZeroRotator, FVector(FormSettings.WallDustScale));
			}
		}
		// 점점 빨라지며 빨려 들어와 제자리에 쾅 맞물린다.
		const float Alpha = FMath::Clamp(Local / Piece.Travel, 0.f, 1.f);
		const float Ease = Alpha * Alpha;
		const float Inv = 1.f - Ease;
		FVector Location = Inv * Inv * Piece.Start + 2.f * Inv * Ease * Piece.Control + Ease * Ease * Final;
		// 후반에는 회오리에 잡혀 가운데를 감아 돌며 들어온다(조각 자리 = 회오리 가운데 + 바위 원점까지의 차이).
		if (FormSettings.ChunkSwirlRadius > 0.f)
		{
			FSwirlMote Path;
			Path.Radius = FormSettings.ChunkSwirlRadius;
			Path.Angle = Piece.SwirlAngle;
			Path.Height = Piece.SwirlHeight;
			Path.Turns = FormSettings.ChunkSwirlTurns;
			const FVector Swirl = GetSwirlPoint(Path, Alpha) + (Final - SwirlCenter) * Alpha;
			Location = FMath::Lerp(Location, Swirl, FMath::SmoothStep(0.3f, 0.85f, Alpha));
		}
		const FQuat Rotation = FQuat::Slerp(Piece.StartRotation, FinalRotation, FMath::Pow(Alpha, 0.7f));
		Piece.Component->SetWorldLocationAndRotation(Location, Rotation);
	}
	if (ThrowAge >= ThrowDuration)
	{
		FinishForming();
	}
}

void AknightMonsterCrystal::FinishForming()
{
	for (UStaticMeshComponent* const Piece : FormPieceComponents)
	{
		if (Piece)
		{
			Piece->DestroyComponent();
		}
	}
	FormPieces.Reset();
	FormPieceComponents.Reset();
	Mesh->SetVisibility(true, true);
	// 다 뭉친 바위는 균열이 은은하게 빛난 채 조준한다.
	Prime = 0.35f;
	const FVector Core = GetCenter();
	for (UNiagaraSystem* const Burst : FormSettings.FormBurstEffects)
	{
		if (Burst)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Burst, Core, FRotator::ZeroRotator, FVector(FormSettings.FormBurstScale));
		}
	}
	if (FormSettings.FormCameraShake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, FormSettings.FormCameraShake, Core, 0.f, FormSettings.FormCameraShakeRadius);
	}
	if (FormEffectComponent)
	{
		FormEffectComponent->Deactivate();
		FormEffectComponent = nullptr;
	}
	if (FormSettings.AimDebrisEffect)
	{
		AimDebrisComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.AimDebrisEffect, Core, FRotator::ZeroRotator,
			FVector(FormSettings.AimDebrisScale), true, true, ENCPoolMethod::None);
	}
	if (FormSettings.AimCameraShake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, FormSettings.AimCameraShake, Core, 0.f, FormSettings.AimCameraShakeRadius);
	}
	if (CoreDistortionComponent)
	{
		CoreDistortionScale = CoreDistortionComponent->GetComponentScale();
	}
	// 조준은 가운데를 축으로 돈다(바닥면이 타깃을 향하게).
	ThrowStart = Core;
	AimRotation = GetActorQuat();
	ThrowPhase = EThrowPhase::Aiming;
	ThrowAge = 0.f;
}

void AknightMonsterCrystal::StartFlash(float Duration)
{
	if (ThrowPhase != EThrowPhase::Aiming)
	{
		return;
	}
	FlashTime = FMath::Max(Duration, 0.05f);
	FlashAge = 0.f;
	SetPrimeBeats(2.f);
	// 회오리는 더 생기지 않고, 돌던 것이 마저 빨려 든다.
	SwirlStopAge = SwirlAge;
	if (FormSettings.AimCameraShake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, FormSettings.AimCameraShake, GetCenter(), 0.f, FormSettings.AimCameraShakeRadius);
	}
}

FVector AknightMonsterCrystal::GetThrowDirection(const FVector& Center, const FVector& Aim) const
{
	// 조준점을 지나 땅에 닿을 때까지 곧게 간다(회전 없이). 위로는 쏘지 않는다.
	FVector Direction = (Aim - Center).GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		Direction = -GetActorUpVector();
	}
	Direction.Z = FMath::Min(Direction.Z, -0.08f);
	return Direction.GetSafeNormal();
}

bool AknightMonsterCrystal::TraceThrowGround(const FVector& Center, const FVector& Direction, FHitResult& Hit) const
{
	const UWorld* const World = GetWorld();
	if (!World)
	{
		return false;
	}
	// 보이지 않는 막이 중 폰을 막는 것(투명 외곽벽, 게이트 벽)은 벽으로 맞히고, 폰도 통과하는 감지 상자(게이트 통과 센서)는 지나간다.
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockLaunch), false, this);
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Center, Center + Direction * 30000.f, FCollisionObjectQueryParams(ECC_WorldStatic), Query);
	for (const FHitResult& Candidate : Hits)
	{
		const UPrimitiveComponent* const Component = Candidate.GetComponent();
		if (UknightCombatLibrary::IsInvisibleBlocker(Candidate) && (!Component || Component->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block))
		{
			continue;
		}
		Hit = Candidate;
		return true;
	}
	return false;
}

void AknightMonsterCrystal::ResolveThrowEnd(const FVector& Center, const FVector& Direction, const FVector& Aim)
{
	ThrowEnd = EThrowEnd::Land;
	LandNormal = FVector::UpVector;
	FHitResult Ground;
	const bool bHit = TraceThrowGround(Center, Direction, Ground);
	if (bHit && !Ground.bStartPenetrating && !UknightCombatLibrary::IsInvisibleBlocker(Ground) && Ground.ImpactNormal.Z >= Impact.MinEmbedFloorNormalZ)
	{
		ThrowTarget = Ground.ImpactPoint;
		LandNormal = Ground.ImpactNormal;
		return;
	}
	// 바닥이 아니다(투명 외곽벽, 게이트, 가파른 암벽, 돌출부 아랫면). 그 자리에 박으면 허공에 뜬다.
	// 조준선 그대로 날아가되 벽에서 엄폐 반경만큼 못 미친 자리에서 멈추고, 그 아래 보이는 바닥으로 떨어뜨린다.
	// 벽을 통과시키지 않는 것은 외곽벽 밖 바닥에 박히면 플레이어가 다가가 깰 수 없어서다.
	const FVector WallPoint = bHit && !Ground.bStartPenetrating ? FVector(Ground.ImpactPoint) : (bHit ? Center : Aim);
	const FVector Back2D = -Direction.GetSafeNormal2D();
	FVector Inward = bHit ? FVector(Ground.ImpactNormal.X, Ground.ImpactNormal.Y, 0.f).GetSafeNormal() : FVector::ZeroVector;
	// 아랫면은 수평 법선이 거의 없고, 한 면짜리 벽을 뒤에서 맞으면 법선이 바깥을 본다. 둘 다 날아온 쪽을 안쪽으로 본다.
	if (Inward.IsNearlyZero() || FVector::DotProduct(Inward, Back2D) < 0.f)
	{
		Inward = Back2D;
	}
	const float MaxBack = FVector::Dist(Center, WallPoint);
	float Back = FMath::Min(ChunkCenterHeight * GetActorScale3D().Z, MaxBack);
	if (!Inward.IsNearlyZero())
	{
		// 비스듬히 맞을수록 조준선을 따라 더 물러나야 벽에서 같은 거리만큼 떨어진다.
		const float Along = FMath::Max(FVector::DotProduct(-Direction, Inward), 0.25f);
		Back = FMath::Min((CoverRadius + Impact.WallDropClearance) / Along, MaxBack);
	}
	ThrowTarget = WallPoint - Direction * Back;
	FHitResult Floor;
	const FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(knightRockWallDrop), false, this);
	if (UknightCombatLibrary::TraceVisibleWorldStatic(GetWorld(), ThrowTarget + FVector::UpVector * 10.f,
			ThrowTarget - FVector::UpVector * Impact.MaxWallDropHeight, FloorQuery, Floor)
		&& !Floor.bStartPenetrating && Floor.ImpactNormal.Z >= Impact.MinEmbedFloorNormalZ)
	{
		ThrowEnd = EThrowEnd::Drop;
		DropFloor = Floor.ImpactPoint;
		LandNormal = Floor.ImpactNormal;
	}
	else
	{
		ThrowEnd = EThrowEnd::Crumble;
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: throw blocked by %s (normal Z %.2f) -> %s at %s."), *GetName(),
		bHit ? *GetNameSafe(Ground.GetActor()) : TEXT("nothing"), bHit ? Ground.ImpactNormal.Z : 0.f,
		ThrowEnd == EThrowEnd::Drop ? TEXT("drop") : TEXT("crumble"), *ThrowTarget.ToCompactString());
}

float AknightMonsterCrystal::GetThrowRockHitRadius(const FknightThrownRockImpact& InImpact) const
{
	return InImpact.RockHitRadius > 0.f ? InImpact.RockHitRadius : ChunkCenterHeight * GetActorScale3D().Z;
}

bool AknightMonsterCrystal::PredictThrowLanding(const FVector& Aim, const FknightThrownRockImpact& InImpact, FVector& OutStart, FVector& OutLanding) const
{
	OutStart = GetCenter();
	const FVector Direction = GetThrowDirection(OutStart, Aim);
	FHitResult Ground;
	if (!TraceThrowGround(OutStart, Direction, Ground) || Ground.bStartPenetrating || Ground.ImpactNormal.Z < InImpact.MinEmbedFloorNormalZ
		|| UknightCombatLibrary::IsInvisibleBlocker(Ground))
	{
		return false;
	}
	const FVector CenterEnd = Ground.ImpactPoint - Direction * (ChunkCenterHeight * GetActorScale3D().Z);
	FVector StopCenter;
	if (InImpact.bCollideWithRocks && FindRockInPath(OutStart, CenterEnd, GetThrowRockHitRadius(InImpact), StopCenter))
	{
		return false;
	}
	OutLanding = Ground.ImpactPoint;
	return true;
}

void AknightMonsterCrystal::LockThrowAim(const FVector& Aim)
{
	AimTarget.Reset();
	AimRotation = FRotationMatrix::MakeFromZX(-GetThrowDirection(GetCenter(), Aim), AimRotation.GetForwardVector()).ToQuat();
}

void AknightMonsterCrystal::Launch(AActor* InThrower, const FVector& Aim, const FknightThrownRockImpact& InImpact,
	EKnightHapticEvent InLandingHaptic)
{
	if (ThrowPhase != EThrowPhase::Aiming || !GetWorld())
	{
		return;
	}
	Thrower = InThrower;
	Impact = InImpact;
	LandingHaptic = InLandingHaptic;
	ThrowHitActors.Reset();
	const FVector Center = GetCenter();
	const FVector Direction = GetThrowDirection(Center, Aim);
	ThrowDirection = Direction;
	// 바닥면이 정확히 진행 방향을 보게 맞추고 그 자세 그대로 날아간다.
	AimRotation = FRotationMatrix::MakeFromZX(-Direction, AimRotation.GetForwardVector()).ToQuat();
	ResolveThrowEnd(Center, Direction, Aim);
	ThrowStart = Center;
	const float CenterHeight = ChunkCenterHeight * GetActorScale3D().Z;
	// 벽이 바로 앞이면 물러난 자리가 출발점 뒤가 된다. 그 자리에서 바로 떨어진다.
	if (FVector::DotProduct(ThrowTarget - Direction * CenterHeight - ThrowStart, Direction) < 0.f)
	{
		ThrowTarget = ThrowStart + Direction * CenterHeight;
	}
	FlightDistance = FVector::Dist(ThrowStart, ThrowTarget - Direction * CenterHeight);
	ThrowDuration = FMath::Max(FlightDistance / FMath::Max(Impact.Speed, 1.f), 0.08f);
	ThrowAge = 0.f;
	TrailDistance = 0.f;
	FlashTime = 0.f;
	Prime = 1.f;
	ThrowPhase = EThrowPhase::Flying;
	for (UNiagaraComponent* const Component : { CoreDistortionComponent.Get(), AimDebrisComponent.Get() })
	{
		if (Component)
		{
			Component->Deactivate();
		}
	}
	CoreDistortionComponent = nullptr;
	AimDebrisComponent = nullptr;
	StopSwirl();
	// 바위 뒤로 진행 방향과 수직인 고리 충격파가 터진다(로컬 +Z = 진행 방향).
	const FRotator BurstRotation = FRotationMatrix::MakeFromZ(Direction).Rotator();
	for (UNiagaraSystem* const Burst : Impact.LaunchBurstEffects)
	{
		if (Burst)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Burst, Center, BurstRotation, FVector(Impact.LaunchBurstScale));
		}
	}
	if (Impact.FlightAttachedEffect)
	{
		FlightAttachedComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Impact.FlightAttachedEffect, Mesh, NAME_None,
			FVector(0.f, 0.f, ChunkCenterHeight), FRotator::ZeroRotator, FVector(Impact.FlightAttachedScale), EAttachLocation::KeepRelativeOffset,
			false, ENCPoolMethod::None);
	}
	if (Impact.FlySound)
	{
		FlyAudio = UGameplayStatics::SpawnSoundAttached(Impact.FlySound, Mesh, NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, true);
	}
	BeginFlightFx();
}

bool AknightMonsterCrystal::UpdateThrow(float DeltaSeconds)
{
	bool bGlowing = false;
	if (GlowFadeAge >= 0.f)
	{
		// 박힌 뒤 균열 빛이 빠져나간다.
		GlowFadeAge += DeltaSeconds;
		Prime = FMath::Max(0.f, 1.f - GlowFadeAge / FMath::Max(Impact.GlowFadeTime, 0.01f));
		bGlowing = Prime > 0.f;
		if (!bGlowing)
		{
			GlowFadeAge = -1.f;
			SetPrimeBeats(BasePrimeBeats);
		}
	}
	if (ThrowPhase == EThrowPhase::None)
	{
		return bGlowing;
	}
	ThrowAge += DeltaSeconds;
	switch (ThrowPhase)
	{
	case EThrowPhase::Forming:
		UpdateSwirl(DeltaSeconds);
		UpdateForming(DeltaSeconds);
		break;
	case EThrowPhase::Aiming:
	{
		UpdateSwirl(DeltaSeconds);
		// 바닥면이 타깃을 향하게 돌며(그 축으로 천천히 회전) 공중에서 점점 격렬하게 흔들린다. 섬광 중에는 가장 세게.
		const float CenterHeight = ChunkCenterHeight * GetActorScale3D().Z;
		FQuat Desired = AimRotation;
		if (const AActor* const Target = AimTarget.Get())
		{
			const FVector ToTarget = (Target->GetActorLocation() - ThrowStart).GetSafeNormal();
			if (!ToTarget.IsNearlyZero())
			{
				Desired = FRotationMatrix::MakeFromZX(-ToTarget, AimRotation.GetForwardVector()).ToQuat();
			}
		}
		const FQuat Spin(Desired.GetUpVector(), FMath::DegreesToRadians(FormSettings.AimSpinRate * DeltaSeconds));
		AimRotation = FQuat::Slerp(AimRotation, Spin * Desired, FMath::Clamp(FormSettings.AimTurnSpeed * DeltaSeconds, 0.f, 1.f)).GetNormalized();
		const float Ramp = FMath::Clamp(ThrowAge / FormSettings.AimShakeRampTime, 0.f, 1.f);
		float Shake = FMath::Lerp(FormSettings.AimShakeMin, FormSettings.AimShakeMax, Ramp);
		if (FlashTime > 0.f)
		{
			FlashAge += DeltaSeconds;
			Prime = FMath::Lerp(0.35f, 1.f, FMath::Min(1.f, FlashAge / FlashTime));
			Shake = FormSettings.AimShakeMax * 1.2f;
		}
		const FVector Offset(FMath::Sin(ThrowAge * 91.f), FMath::Cos(ThrowAge * 77.f), FMath::Sin(ThrowAge * 63.f) * 0.6f);
		const FQuat Jitter(FRotator(FMath::Sin(ThrowAge * 53.f) * Shake * 0.12f, FMath::Cos(ThrowAge * 41.f) * Shake * 0.08f, FMath::Cos(ThrowAge * 47.f) * Shake * 0.12f));
		const FQuat Rotation = AimRotation * Jitter;
		const FVector Center = ThrowStart + Offset * Shake;
		SetActorLocationAndRotation(Center - Rotation.GetUpVector() * CenterHeight, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		// 가운데 왜곡은 흔들림 박자에 맞춰 맥동하고, 부스러기는 바위를 따라간다.
		if (CoreDistortionComponent)
		{
			const float Pulse = 1.f + FormSettings.DistortionPulse * (0.4f + 0.6f * Ramp) * FMath::Abs(FMath::Sin(ThrowAge * 17.f));
			CoreDistortionComponent->SetWorldLocationAndRotation(Center, FRotator::ZeroRotator);
			CoreDistortionComponent->SetWorldScale3D(CoreDistortionScale * Pulse);
		}
		if (AimDebrisComponent)
		{
			AimDebrisComponent->SetWorldLocation(Center);
		}
		break;
	}
	case EThrowPhase::Flying:
		if (CollapseBlocksLeft == INDEX_NONE)
		{
			// 출발 가속: 처음엔 (1 + LaunchBoost)배로 튀어 나갔다가 제 속도로 가라앉는다(지나온 거리 = 속도를 적분한 값).
			const float Tau = FMath::Max(Impact.LaunchBoostTime, 0.01f);
			const float Traveled = Impact.Speed * (ThrowAge + Impact.LaunchBoost * Tau * (1.f - FMath::Exp(-ThrowAge / Tau)));
			const float Alpha = FMath::Min(1.f, Traveled / FMath::Max(FlightDistance, 1.f));
			MoveAlongFlight(Alpha);
		}
		break;
	case EThrowPhase::Dropping:
		UpdateDrop(DeltaSeconds);
		break;
	case EThrowPhase::Settling:
	{
		const float Alpha = FMath::Min(1.f, ThrowAge / FMath::Max(Impact.SettleTime, 0.01f));
		const float Ease = 1.f - FMath::Pow(1.f - Alpha, 3.f);
		SetActorLocationAndRotation(FMath::Lerp(SettleFromLocation, RestLocation, Ease), FQuat::Slerp(SettleFrom, SettleTo, Ease),
			false, nullptr, ETeleportType::TeleportPhysics);
		// 순간 이동으로 기울며 서므로 옆에 선 플레이어를 밀지 않고 덮는다. 덮인 플레이어는 바깥으로 옮긴다.
		PushPlayersOutOfMesh();
		if (Alpha >= 1.f)
		{
			ThrowPhase = EThrowPhase::None;
		}
		break;
	}
	default:
		break;
	}
	return true;
}

void AknightMonsterCrystal::MoveAlongFlight(float Alpha)
{
	const float CenterHeight = ChunkCenterHeight * GetActorScale3D().Z;
	// 바닥면(진행 방향 끝)이 땅에 닿을 때 가운데가 있을 자리까지 곧게 간다. 자세는 조준 그대로다.
	const FVector CenterEnd = ThrowTarget - ThrowDirection * CenterHeight;
	const FVector PreviousCenter = GetCenter();
	const FVector Center = FMath::Lerp(ThrowStart, CenterEnd, Alpha);
	// 가는 길에 서 있는 바위가 있으면 거기서 막힌다. 그 뒤에 숨은 플레이어는 맞지 않는다.
	if (StrikeRockInPath(PreviousCenter, Center, CenterHeight))
	{
		return;
	}
	SetActorLocationAndRotation(Center - AimRotation.GetUpVector() * CenterHeight, AimRotation, false, nullptr, ETeleportType::TeleportPhysics);

	// 지나온 길에 궤적 토막을 진행 방향으로 이어 붙인다.
	if (Impact.TrailEffect)
	{
		const FVector Step = Center - PreviousCenter;
		TrailDistance += Step.Size();
		const FRotator Facing = ThrowDirection.Rotation();
		while (TrailDistance >= Impact.TrailSpacing)
		{
			TrailDistance -= Impact.TrailSpacing;
			const FVector At = Center - ThrowDirection * TrailDistance;
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Impact.TrailEffect, At, Facing, FVector(Impact.TrailScale));
		}
	}
	EmitFlightFx(PreviousCenter, Center);
	// 바람 가르는 소리: 다가올수록 음이 오르고 커지며, 지나가면 내려간다.
	if (FlyAudio)
	{
		if (const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			const FVector ToCamera = CameraManager->GetCameraLocation() - Center;
			const float Closing = FVector::DotProduct(ThrowDirection, ToCamera.GetSafeNormal());
			const float Near = 1.f - FMath::SmoothStep(Impact.ApproachRadius * 0.15f, Impact.ApproachRadius, static_cast<float>(ToCamera.Size()));
			FlyAudio->SetPitchMultiplier(FMath::Max(0.3f, 1.f + Impact.DopplerStrength * Closing));
			FlyAudio->SetVolumeMultiplier(FMath::Lerp(1.f, Impact.FlyVolumeNear, Near));
		}
	}
	HitBodies(Center);
	if (Alpha < 1.f)
	{
		return;
	}
	switch (ThrowEnd)
	{
	case EThrowEnd::Drop:
		// 벽 앞에서 멈췄다: 아래 바닥으로 떨어진다(바닥면이 아래를 보게 돌면서).
		ThrowPhase = EThrowPhase::Dropping;
		ThrowAge = 0.f;
		DropStart = Center;
		DropStartRotation = GetActorQuat();
		break;
	case EThrowEnd::Crumble:
		// 벽 앞 아래에 딛을 바닥이 없다(절벽, 아레나 밖): 허공에 박지 않고 부서진다.
		if (Impact.EmbedSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, Impact.EmbedSound, Center);
		}
		Crumble();
		break;
	default:
		Land();
		break;
	}
}

void AknightMonsterCrystal::UpdateDrop(float DeltaSeconds)
{
	const float CenterHeight = ChunkCenterHeight * GetActorScale3D().Z;
	// 다 떨어지면 똑바로 서서 바닥면이 바닥에 닿는다. 그 뒤는 Land()가 평소처럼 박고 기울인다.
	const FQuat Upright(FRotator(0.f, AimRotation.Rotator().Yaw, 0.f));
	const FVector CenterEnd = DropFloor + FVector::UpVector * CenterHeight;
	const float Distance = FMath::Max(static_cast<float>(FVector::Dist(DropStart, CenterEnd)), 1.f);
	const float Alpha = FMath::Min(1.f, Impact.WallDropSpeed * ThrowAge / Distance);
	const FVector PreviousCenter = GetCenter();
	// 멈춘 자리에서 떨어지기 시작하므로 점점 빨라진다.
	const FVector Center = FMath::Lerp(DropStart, CenterEnd, Alpha * Alpha);
	const FQuat Rotation = FQuat::Slerp(DropStartRotation, Upright, FMath::Min(1.f, Alpha * 1.5f));
	if (StrikeRockInPath(PreviousCenter, Center, CenterHeight))
	{
		return;
	}
	SetActorLocationAndRotation(Center - Rotation.GetUpVector() * CenterHeight, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	HitBodies(Center);
	if (Alpha >= 1.f)
	{
		ThrowTarget = DropFloor;
		Land();
	}
}

bool AknightMonsterCrystal::FitCraterMesh(const FVector& Forward, FVector& OutUp, FVector& OutLocation) const
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return false;
	}
	// 메시(약 9 x 8 m)가 덮는 자리를 두 겹 고리로 재서 평면을 맞춘다. 판석은 휘지 않으므로 바닥이 평면에서 벗어나면 뜨거나 묻힌다.
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const float Reach = 400.f * Impact.CraterMeshScale;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockCraterGround), false, this);
	TArray<FVector, TInlineAllocator<17>> Points;
	Points.Add(ThrowTarget);
	for (int32 Ring = 1; Ring <= 2; ++Ring)
	{
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const float Angle = Index * UE_TWO_PI / 8.f + (Ring == 1 ? UE_PI / 8.f : 0.f);
			const FVector From = ThrowTarget + (Forward * FMath::Cos(Angle) + Right * FMath::Sin(Angle)) * Reach * 0.5f * Ring + FVector::UpVector * 400.f;
			FHitResult Hit;
			// 벽·바위 옆면에 닿거나(가파름) 바닥이 없으면 메시를 깔 자리가 아니다.
			if (!UknightCombatLibrary::TraceVisibleWorldStatic(World, From, From - FVector::UpVector * 800.f, Query, Hit)
				|| Hit.bStartPenetrating || Hit.ImpactNormal.Z < 0.7f)
			{
				return false;
			}
			Points.Add(Hit.ImpactPoint);
		}
	}
	// 최소제곱 평면 z = a x + b y + c (가운데 기준).
	FVector Mean = FVector::ZeroVector;
	for (const FVector& Point : Points)
	{
		Mean += Point;
	}
	Mean /= Points.Num();
	double Sxx = 0.0, Sxy = 0.0, Syy = 0.0, Sxz = 0.0, Syz = 0.0;
	for (const FVector& Point : Points)
	{
		const FVector D = Point - Mean;
		Sxx += D.X * D.X;
		Sxy += D.X * D.Y;
		Syy += D.Y * D.Y;
		Sxz += D.X * D.Z;
		Syz += D.Y * D.Z;
	}
	const double Det = Sxx * Syy - Sxy * Sxy;
	if (FMath::Abs(Det) < UE_SMALL_NUMBER)
	{
		return false;
	}
	const double A = (Sxz * Syy - Syz * Sxy) / Det;
	const double B = (Syz * Sxx - Sxz * Sxy) / Det;
	OutUp = FVector(-A, -B, 1.0).GetSafeNormal();
	if (OutUp.Z < 0.8f)
	{
		return false;
	}
	float MaxGap = 0.f;
	for (const FVector& Point : Points)
	{
		const FVector D = Point - Mean;
		MaxGap = FMath::Max(MaxGap, static_cast<float>(FMath::Abs(D.Z - (A * D.X + B * D.Y)) * OutUp.Z));
	}
	if (MaxGap > Impact.CraterMeshMaxGap)
	{
		return false;
	}
	OutLocation = ThrowTarget;
	OutLocation.Z = FMath::Min(ThrowTarget.Z, Mean.Z + A * (ThrowTarget.X - Mean.X) + B * (ThrowTarget.Y - Mean.Y));
	return true;
}

bool AknightMonsterCrystal::StrikeRockInPath(const FVector& PreviousCenter, const FVector& Center, float CenterHeight)
{
	FVector StopCenter;
	AknightMonsterCrystal* const Rock = Impact.bCollideWithRocks
		? FindRockInPath(PreviousCenter, Center, GetThrowRockHitRadius(Impact), StopCenter) : nullptr;
	if (!Rock)
	{
		return false;
	}
	const FQuat Rotation = GetActorQuat();
	SetActorLocationAndRotation(StopCenter - Rotation.GetUpVector() * CenterHeight, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	EmitFlightFx(PreviousCenter, StopCenter);
	HitBodies(StopCenter);
	StrikeRock(*Rock, StopCenter);
	return true;
}

void AknightMonsterCrystal::HitBodies(const FVector& Center)
{
	if (!Impact.HitParams.DamageEffect || Impact.BodyRadius <= 0.f)
	{
		return;
	}
	AActor* const Attacker = Thrower.IsValid() ? Thrower.Get() : this;
	const FknightThrownRockImpact& Settings = Impact;
	const FVector Push = ThrowDirection.GetSafeNormal2D();
	const int32 HitCount = UknightCombatLibrary::ApplyAreaMeleeHits(Attacker, Center, FCollisionShape::MakeSphere(Impact.BodyRadius), Impact.HitParams, ThrowHitActors,
		[](const AActor&) { return true; },
		[this, &Settings, Push](AActor& Victim, EknightHitOutcome Outcome)
		{
			ACharacter* const Character = Cast<ACharacter>(&Victim);
			if (Outcome == EknightHitOutcome::Guarded && Character)
			{
				// 막아도 바위는 그대로 날아가 막은 사람 바로 뒤 바닥(조준선이 땅에 닿는 곳)에 박힌다. 날아오는 바위에서 먼 쪽으로 밀면
				// 박힐 자리로 밀려 들어가므로, 박힐 자리에서 먼 쪽으로 민다. 가드 반응만 알리고(던진 몬스터 기준 밀림은 거리를 최대로 줘 끈다).
				UknightMonsterGuardPushComponent::HandleHit(Thrower.Get(), *Character, Outcome, Settings.GuardReaction, TNumericLimits<float>::Max());
				StartGuardPush(*Character, ThrowTarget, Push);
				return;
			}
			if (Outcome != EknightHitOutcome::Hit || !Character)
			{
				return;
			}
			// 들이받힌 플레이어는 바위가 가던 방향으로 날아간다.
			if (Settings.KnockbackSpeed > 0.f)
			{
				Character->LaunchCharacter(Push * Settings.KnockbackSpeed + FVector::UpVector * Settings.KnockbackSpeed * 0.4f, true, true);
			}
			const FVector At = Character->GetActorLocation();
			if (Settings.BodyHitEffect)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Settings.BodyHitEffect, At, Push.Rotation(), FVector(Settings.BodyHitEffectScale));
			}
			if (Settings.BodyHitCameraShake)
			{
				UGameplayStatics::PlayWorldCameraShake(this, Settings.BodyHitCameraShake, At, 800.f, 3000.f);
			}
			UE_LOG(LogknightAI, Log, TEXT("%s: thrown rock rammed %s."), *GetName(), *Character->GetName());
		});
	DrawCrystalAreaDebug(GetWorld(), Center, Impact.BodyRadius, HitCount, 0.1f);
}

AknightMonsterCrystal* AknightMonsterCrystal::FindRockInPath(const FVector& PreviousCenter, const FVector& Center, float Radius, FVector& OutCenter) const
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	// 결정 메시는 Destructible 오브젝트다(지형 트레이스인 WorldStatic에는 안 잡힌다).
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockFlightRocks), false, this);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, PreviousCenter, Center, FQuat::Identity, FCollisionObjectQueryParams(ECC_Destructible),
		FCollisionShape::MakeSphere(Radius), Query);
	for (const FHitResult& Hit : Hits)
	{
		AknightMonsterCrystal* const Rock = Cast<AknightMonsterCrystal>(Hit.GetActor());
		// 부서져 있거나(솟아오르는 중 포함) 떠 있는 바위(뭉치는 중, 날아가는 중)는 막지 않는다.
		if (Rock && Rock != this && Rock->IsCover() && !Rock->IsAirborne())
		{
			OutCenter = Hit.bStartPenetrating ? PreviousCenter : Hit.Location;
			return Rock;
		}
	}
	return nullptr;
}

void AknightMonsterCrystal::StrikeRock(AknightMonsterCrystal& Rock, const FVector& Center)
{
	UE_LOG(LogknightAI, Log, TEXT("%s: thrown rock struck %s (%s) at %s."), *GetName(), *Rock.GetName(),
		*UEnum::GetValueAsString(Rock.GetState()), *Center.ToCompactString());
	if (Impact.EmbedSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Impact.EmbedSound, Center);
	}
	if (Impact.ImpactCameraShake)
	{
		PlayScaledCameraShake(Impact.ImpactCameraShake, Center, 0.f, Impact.ImpactCameraShakeRadius, Impact.ImpactCameraShakeScale);
	}
	Rock.ShatterByThrownRock();
	Crumble();
}

void AknightMonsterCrystal::ShatterByThrownRock()
{
	switch (State)
	{
	case EknightCrystalState::Contaminated:
		// 예고 없이 바로 터진다(무거운 공격으로 터뜨릴 때와 같은 폭발).
		GetWorldTimerManager().ClearTimer(StateTimer);
		ExplosionCause = EExplosionCause::ThrownRock;
		SetState(EknightCrystalState::Priming);
		Explode();
		break;
	case EknightCrystalState::Priming:
		// 이미 시작된 예고의 폭발 원인을 유지한다.
		GetWorldTimerManager().ClearTimer(StateTimer);
		Explode();
		break;
	case EknightCrystalState::Normal:
		Crumble();
		break;
	default:
		break;
	}
}

void AknightMonsterCrystal::Land()
{
	ThrowPhase = EThrowPhase::None;
	if (LandingHaptic != EKnightHapticEvent::Count)
	{
		UKnightHapticsBridge::PlayRockLanding(Thrower.Get(), LandingHaptic, ThrowTarget);
	}
	StopThrowAudio();
	if (FlightAttachedComponent)
	{
		FlightAttachedComponent->Deactivate();
		FlightAttachedComponent = nullptr;
	}
	RestLocation = ThrowTarget - FVector::UpVector * Impact.EmbedDepth;
	// 바닥면부터 꽂힌 바위가 쿵 하고 일어선다. 다 서도 날아온 쪽으로 조금 기운 채다.
	const FVector Travel = ThrowDirection.GetSafeNormal2D();
	const FVector TiltAxis = FVector::CrossProduct(FVector::UpVector, Travel).GetSafeNormal();
	const FQuat Yaw(FRotator(0.f, AimRotation.Rotator().Yaw, 0.f));
	SettleFrom = GetActorQuat();
	SettleFromLocation = GetActorLocation();
	SettleTo = TiltAxis.IsNearlyZero() ? Yaw : FQuat(TiltAxis, FMath::DegreesToRadians(-Impact.SettleTilt)) * Yaw;

	AActor* const Attacker = Thrower.IsValid() ? Thrower.Get() : this;
	if (Impact.HitParams.DamageEffect && Impact.Radius > 0.f)
	{
		const float KnockbackSpeed = Impact.KnockbackSpeed;
		const FVector Center = ThrowTarget;
		const FVector HitCenter = Center + FVector::UpVector * 100.f;
		const FVector Travel2D = ThrowDirection.GetSafeNormal2D();
		const EknightMonsterGuardReaction GuardReaction = Impact.GuardReaction;
		const int32 HitCount = UknightCombatLibrary::ApplyAreaMeleeHits(Attacker, HitCenter, FCollisionShape::MakeSphere(Impact.Radius),
			Impact.HitParams, ThrowHitActors, [](const AActor&) { return true; },
			[this, KnockbackSpeed, Center, Travel2D, GuardReaction](AActor& Victim, EknightHitOutcome Outcome)
			{
				ACharacter* const Character = Cast<ACharacter>(&Victim);
				if (Outcome == EknightHitOutcome::Guarded && Character)
				{
					// 박히는 자리에서 막았다: 박힌 자리 바깥으로 민다(한가운데면 바위가 가던 쪽, 곧 막은 사람 뒤쪽으로).
					UknightMonsterGuardPushComponent::HandleHit(Thrower.Get(), *Character, Outcome, GuardReaction, TNumericLimits<float>::Max());
					StartGuardPush(*Character, Center, Travel2D);
					return;
				}
				if (Outcome == EknightHitOutcome::Hit && Character && KnockbackSpeed > 0.f)
				{
					const FVector Away = (Character->GetActorLocation() - Center).GetSafeNormal2D();
					Character->LaunchCharacter((Away.IsNearlyZero() ? -Character->GetActorForwardVector() : Away) * KnockbackSpeed
						+ FVector::UpVector * KnockbackSpeed * 0.35f, true, true);
				}
			});
		DrawCrystalAreaDebug(GetWorld(), HitCenter, Impact.Radius, HitCount, 1.5f);
	}
	const FRotator Facing(0.f, ThrowDirection.Rotation().Yaw, 0.f);
	for (UNiagaraSystem* const Effect : Impact.ImpactEffects)
	{
		if (Effect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, ThrowTarget, Facing, FVector(Impact.ImpactEffectScale));
		}
	}
	if (Impact.CrackDecal && Impact.CrackRadius > 0.f)
	{
		// 데칼은 로컬 +X로 투영한다. +X를 바닥 법선 반대(바닥 속)로 맞춰 비탈에서도 늘어나지 않게 붙인다.
		const FVector Normal = LandNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		const FVector Spin = FVector::VectorPlaneProject(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector(), Normal)
			.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		if (UDecalComponent* const Crack = UGameplayStatics::SpawnDecalAtLocation(this, Impact.CrackDecal,
			FVector(Impact.DecalProjectionDepth, Impact.CrackRadius, Impact.CrackRadius), ThrowTarget, FRotationMatrix::MakeFromXZ(-Normal, Spin).Rotator(),
			Impact.CrackTime))
		{
			// 머티리얼이 DecalLifetimeOpacity(1 → 0)를 진행 시계로 쓴다: 처음 잠깐 빛이 가운데에서 바깥으로 흘러 빠지고,
			// 균열 자국으로 남아 있다가 끝에서 사라진다(구간은 머티리얼 파라미터).
			Crack->SetFadeOut(0.f, Impact.CrackTime, false);
			// 멀리서 보면 화면 크기 때문에 일찍 사라지지 않게 한다.
			Crack->SetFadeScreenSize(0.f);
		}
	}
	if (Impact.ReleaseEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Impact.ReleaseEffect, RestLocation + FVector::UpVector * ChunkCenterHeight * GetActorScale3D().Z,
			Facing, FVector(Impact.ReleaseEffectScale));
	}
	if (Impact.EmbedSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Impact.EmbedSound, ThrowTarget);
	}
	if (Impact.ImpactCameraShake)
	{
		PlayScaledCameraShake(Impact.ImpactCameraShake, ThrowTarget, 0.f, Impact.ImpactCameraShakeRadius, Impact.ImpactCameraShakeScale);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: thrown rock landed at %s."), *GetName(), *ThrowTarget.ToCompactString());
	// 균열에 남은 빛은 박힌 뒤 빠져나간다.
	GlowFadeAge = 0.f;

	// 이미 서 있는 바위 위로 떨어지면 박히지 않고 부서진다. 바위가 겹쳐 서는 일을 막는다.
	if (Impact.bShatterOnRock)
	{
		if (const UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
			{
				const AknightMonsterCrystal* const Other = Entry.Get();
				if (Other && Other != this && Other->IsCover()
					&& FVector::Dist2D(Other->GetActorLocation(), RestLocation) < (Other->GetCoverRadius() + CoverRadius) * 0.8f)
				{
					UE_LOG(LogknightAI, Log, TEXT("%s: shattered on %s."), *GetName(), *Other->GetName());
					Crumble();
					return;
				}
			}
		}
	}
	// 박힌 자리의 깨진 돌바닥. 바닥이 고르면 3D 크레이터 메시를 깔고, 굴곡·벽·경사로 메시가 뜨거나 파묻히면 바닥에 붙는 데칼을 깐다.
	const FVector Forward = ThrowDirection.GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : ThrowDirection.GetSafeNormal2D();
	FVector GroundUp = FVector::UpVector;
	FVector CraterLocation = ThrowTarget;
	if (Impact.CraterMesh && FitCraterMesh(Forward, GroundUp, CraterLocation))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		CraterLocation -= GroundUp * Impact.CraterSink;
		if (AStaticMeshActor* const Actor = GetWorld()->SpawnActor<AStaticMeshActor>(CraterLocation, FRotationMatrix::MakeFromZX(GroundUp, Forward).Rotator(), Params))
		{
			UStaticMeshComponent* const CraterComponent = Actor->GetStaticMeshComponent();
			Actor->SetMobility(EComponentMobility::Movable);
			CraterComponent->SetStaticMesh(Impact.CraterMesh);
			CraterComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			CraterComponent->SetCanEverAffectNavigation(false);
			CraterComponent->SetGenerateOverlapEvents(false);
			// 들린 판석 위로 바닥 균열 데칼이 덧칠되면 탁해 보인다. 균열은 바닥에만 깔린다.
			CraterComponent->SetReceivesDecals(false);
			CraterComponent->CreateAndSetMaterialInstanceDynamic(0);
			Actor->SetActorScale3D(FVector(Impact.CraterMeshScale, Impact.CraterMeshScale, Impact.CraterMeshScale * Impact.CraterHeightScale * 0.15f));
			knightCrystalCrater::Animate(Actor, Impact.CraterMeshScale, Impact.CraterHeightScale, Impact.CraterRiseTime, true);
			CraterActor = Actor;
		}
	}
	else if (Impact.CraterDecal && Impact.CraterRadius > 0.f)
	{
		// 데칼의 로컬 Z가 날아온 방향(길쭉한 쪽)이다. 바닥 기울기에 맞춰 눕힌다.
		const FVector Normal = LandNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		const FVector Along = FVector::VectorPlaneProject(Forward, Normal).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		Crater = UGameplayStatics::SpawnDecalAtLocation(this, Impact.CraterDecal,
			FVector(Impact.DecalProjectionDepth, Impact.CraterRadius, Impact.CraterRadius * Impact.CraterStretch), ThrowTarget,
			FRotationMatrix::MakeFromXZ(-Normal, Along).Rotator(), 0.f);
		if (UDecalComponent* const Decal = Crater.Get())
		{
			Decal->SetFadeScreenSize(0.f);
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: crater mesh does not fit the ground here, using the crater decal."), *GetName());
	}
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SyncMonsterWalls();
	PushPlayersAway();
	PushPlayersOutOfMesh();
	RefreshMonsterBlocking();
	SetState(EknightCrystalState::Normal);
	ThrowPhase = EThrowPhase::Settling;
	ThrowAge = 0.f;
}

void AknightMonsterCrystal::StopThrowAudio()
{
	if (FlyAudio)
	{
		FlyAudio->bAutoDestroy = true;
		FlyAudio->FadeOut(0.15f, 0.f);
		FlyAudio = nullptr;
	}
}

void AknightMonsterCrystal::StopFormEffects()
{
	for (UStaticMeshComponent* const Piece : FormPieceComponents)
	{
		if (Piece)
		{
			Piece->DestroyComponent();
		}
	}
	FormPieces.Reset();
	FormPieceComponents.Reset();
	if (FormEffectComponent)
	{
		FormEffectComponent->Deactivate();
		FormEffectComponent = nullptr;
	}
	for (UNiagaraComponent* const Component : { CoreDistortionComponent.Get(), AimDebrisComponent.Get(), FlightAttachedComponent.Get() })
	{
		if (Component)
		{
			Component->Deactivate();
		}
	}
	CoreDistortionComponent = nullptr;
	AimDebrisComponent = nullptr;
	FlightAttachedComponent = nullptr;
	StopSwirl();
}

void AknightMonsterCrystal::FadeCrater()
{
	if (UDecalComponent* const Decal = Crater.Get())
	{
		Decal->SetFadeOut(0.f, Impact.CraterFadeTime, false);
		Decal->SetLifeSpan(Impact.CraterFadeTime + 0.1f);
	}
	Crater.Reset();
	if (AActor* const Actor = CraterActor.Get())
	{
		knightCrystalCrater::Animate(Actor, Impact.CraterMeshScale, Impact.CraterHeightScale, Impact.CraterFadeTime, false);
	}
	CraterActor.Reset();
}

FVector AknightMonsterCrystal::GetSwirlPoint(const FSwirlMote& Mote, float S) const
{
	const float T = FMath::Clamp(S, 0.f, 1.f);
	const float Left = 1.f - T;
	// 반지름이 줄수록 빨리 돈다(각운동량을 지키듯). 각도 진행 Progress는 0 → 1이고 끝으로 갈수록 가파르다.
	constexpr float Eps = 0.1f;
	constexpr float Power = 0.7f;
	const float From = FMath::Pow(1.f + Eps, -Power);
	const float To = FMath::Pow(Eps, -Power);
	const float Progress = (FMath::Pow(Left + Eps, -Power) - From) / (To - From);
	const float R = Mote.Radius * FMath::Pow(Left, 1.25f);
	const float A = Mote.Angle + SwirlDirection * UE_TWO_PI * Mote.Turns * Progress;
	FVector Local(R * FMath::Cos(A), R * FMath::Sin(A), Mote.Height * FMath::Pow(Left, 1.6f));
	// 난류: 출발 반지름에 비례해 흔들리고 가운데로 갈수록 잦아든다(돌마다 위상이 달라 서로 엇갈린다).
	if (Mote.Wobble > 0.f)
	{
		const float Amount = Mote.Radius * Mote.Wobble * FMath::Sqrt(Left);
		const float P = Mote.Phase;
		Local += FVector(FMath::Sin(T * 11.f + P) + 0.35f * FMath::Sin(T * 31.f + P * 3.1f),
			FMath::Sin(T * 8.3f + P * 1.7f) + 0.35f * FMath::Sin(T * 27.f + P * 2.3f),
			0.6f * FMath::Sin(T * 13.7f + P * 2.9f)) * Amount;
	}
	return SwirlCenter + SwirlFrame.RotateVector(Mote.Plane.RotateVector(Local));
}

FVector AknightMonsterCrystal::GetMotePoint(const FSwirlMote& Mote, float S) const
{
	// 궤도에서 튕겨 나간 돌: 떨어져 나간 순간의 속도로 날아가며 떨어진다.
	if (Mote.FlingAt > 0.f && S > Mote.FlingAt)
	{
		const FVector Release = GetSwirlPoint(Mote, Mote.FlingAt);
		const FVector Velocity = (Release - GetSwirlPoint(Mote, Mote.FlingAt - 0.02f)) / (0.02f * FMath::Max(Mote.Duration, 0.01f)) * 0.6f;
		const float Time = (S - Mote.FlingAt) * Mote.Duration;
		return Release + Velocity * Time + FVector(0.f, 0.f, -700.f) * Time * Time;
	}
	return GetSwirlPoint(Mote, S);
}

float AknightMonsterCrystal::GetSwirlTempo() const
{
	// 박자: 천천히 모이다가(TempoStart) 뭉치기 끝으로 갈수록 가속(TempoPeak), 조준하는 동안 잦아들고(TempoAim), 섬광에서 다시 확 빨려 든다.
	if (FlashTime > 0.f || SwirlAge > SwirlStopAge)
	{
		return FormSettings.SwirlTempoPeak;
	}
	if (ThrowPhase == EThrowPhase::Forming)
	{
		const float Alpha = FMath::Clamp(SwirlRealAge / FMath::Max(FormSettings.FormTime, 0.1f), 0.f, 1.f);
		return FMath::Lerp(FormSettings.SwirlTempoStart, FormSettings.SwirlTempoPeak, FMath::Pow(FMath::SmoothStep(0.f, 1.f, Alpha), 1.5f));
	}
	return FormSettings.SwirlTempoAim;
}

namespace knightRockSwirl
{
	/** 굴절 띠 하나의 점 수(머리 → 꼬리). */
	constexpr int32 TrailPoints = 14;

	using knightFxQuads::WriteQuad;
	using knightFxQuads::CreateQuadSection;
}

void AknightMonsterCrystal::BeginSwirl(const FVector& Core)
{
	using namespace knightRockSwirl;
	StopSwirl();
	UWorld* const World = GetWorld();
	SwirlCenter = Core;
	SwirlAge = 0.f;
	SwirlRealAge = 0.f;
	SwirlStopAge = TNumericLimits<float>::Max();
	// 도는 방향과 축이 기우는 방향은 던질 때마다 다르다.
	SwirlDirection = FMath::RandBool() ? 1.f : -1.f;
	const float TiltYaw = FMath::FRandRange(0.f, UE_TWO_PI);
	SwirlFrame = FQuat(FVector(FMath::Cos(TiltYaw), FMath::Sin(TiltYaw), 0.f), FMath::DegreesToRadians(FormSettings.SwirlTilt));
	const int32 NumPebbles = FMath::Max(FormSettings.SwirlPebbles, 0);
	const int32 NumPuffs = FormSettings.SwirlDustMaterial ? FMath::Max(FormSettings.SwirlDustPuffs, 0) : 0;
	const int32 NumStreaks = FormSettings.SwirlStreakMaterial ? FMath::Max(FormSettings.SwirlDustStreaks, 0) : 0;
	if (NumPebbles + NumPuffs + NumStreaks <= 0 || !World)
	{
		return;
	}
	// 바닥에서 뜯겨 오르는 돌멩이의 출발 높이(벽 찾기도 같은 질의를 쓴다).
	float FloorZ = 0.f;
	bool bHasFloor = false;
	FHitResult Floor;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockSwirlOrigin), false, this);
	if (World->LineTraceSingleByObjectType(Floor, Core, Core - FVector::UpVector * 5000.f, FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		FloorZ = Floor.ImpactPoint.Z;
		bHasFloor = true;
	}
	const float SpawnTime = FMath::Max(FormSettings.SwirlTime, 0.1f);
	const float FormTime = FMath::Min(FormSettings.FormTime, SpawnTime);
	// 대부분 뭉치는 동안 휘몰아치고, 조준하는 동안에는 띄엄띄엄 계속 빨려 든다.
	auto PickStart = [FormTime, SpawnTime]()
	{
		return FMath::FRand() < 0.7f ? FMath::FRandRange(0.f, FormTime * 0.8f) : FMath::FRandRange(FormTime * 0.8f, SpawnTime);
	};
	auto RandomPlane = [](float MaxTilt)
	{
		const float Yaw = FMath::FRandRange(0.f, UE_TWO_PI);
		return FQuat(FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f), FMath::DegreesToRadians(FMath::FRandRange(-MaxTilt, MaxTilt)));
	};
	SwirlMotes.Reserve(NumPebbles + NumPuffs + NumStreaks);

	// 돌멩이: 큰 돌(느리고 무겁게) / 보통 돌. 일부는 끝까지 못 들어가고 튕겨 나간다.
	const int32 MeshCount = NumPebbles > 0 ? FMath::Min(FractureChunks.Num(), 4) : 0;
	TArray<int32> MeshInstances;
	MeshInstances.Init(0, MeshCount);
	for (int32 Index = 0; Index < NumPebbles && MeshCount > 0; ++Index)
	{
		FSwirlMote Mote;
		Mote.Kind = ESwirlKind::Pebble;
		Mote.Start = PickStart();
		Mote.Duration = FMath::FRandRange(FormSettings.SwirlTravelTime.X, FormSettings.SwirlTravelTime.Y);
		Mote.Turns = FMath::FRandRange(FormSettings.SwirlTurns.X, FormSettings.SwirlTurns.Y);
		Mote.Wobble = FormSettings.SwirlTurbulence * FMath::FRandRange(0.6f, 1.4f);
		Mote.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		const float Origin = FMath::FRand();
		const bool bWall = Origin < FormSettings.SwirlWallShare;
		Mote.bFloor = !bWall && bHasFloor && Origin < FormSettings.SwirlWallShare + FormSettings.SwirlFloorShare;
		if (bWall)
		{
			// 동굴 벽(아무 수평 방향, 조금 위아래)에서 뜯겨 나온다. 벽을 못 찾으면 FallbackDistance에서.
			const FVector Direction = FRotator(FMath::FRandRange(-15.f, 35.f), FMath::FRandRange(0.f, 360.f), 0.f).Vector();
			FVector From = Core + Direction * FormSettings.FallbackDistance;
			FHitResult Wall;
			if (World->LineTraceSingleByObjectType(Wall, Core + Direction * 300.f, Core + Direction * FormSettings.WallSearchDistance,
				FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				From = Wall.ImpactPoint + Wall.ImpactNormal * 40.f;
				Mote.SurfaceNormal = Wall.ImpactNormal;
			}
			else
			{
				Mote.SurfaceNormal = -Direction;
			}
			const FVector Local = SwirlFrame.UnrotateVector(From - Core);
			Mote.Radius = FVector2D(Local.X, Local.Y).Size();
			Mote.Angle = FMath::Atan2(Local.Y, Local.X);
			Mote.Height = Local.Z;
			Mote.Turns = FMath::FRandRange(FormSettings.SwirlWallTurns.X, FormSettings.SwirlWallTurns.Y);
			Mote.Duration = FMath::FRandRange(FormSettings.SwirlWallTravelTime.X, FormSettings.SwirlWallTravelTime.Y);
			Mote.Wobble *= 0.5f;
			Mote.bFloor = true;
		}
		else if (Mote.bFloor)
		{
			const float Yaw = FMath::FRandRange(0.f, UE_TWO_PI);
			const float Distance = FMath::FRandRange(FormSettings.SwirlRadius.X, FormSettings.SwirlRadius.Y) * 0.8f;
			const FVector Ground(Core.X + FMath::Cos(Yaw) * Distance, Core.Y + FMath::Sin(Yaw) * Distance, FloorZ + 15.f);
			const FVector Local = SwirlFrame.UnrotateVector(Ground - Core);
			Mote.Radius = FVector2D(Local.X, Local.Y).Size();
			Mote.Angle = FMath::Atan2(Local.Y, Local.X);
			Mote.Height = Local.Z;
			// 바닥에서 오르는 길은 기니 조금 더 오래 걸린다.
			Mote.Duration *= 1.25f;
		}
		else
		{
			Mote.Radius = FMath::FRandRange(FormSettings.SwirlRadius.X, FormSettings.SwirlRadius.Y);
			Mote.Angle = FMath::FRandRange(0.f, UE_TWO_PI);
			Mote.Height = FMath::FRandRange(-300.f, 300.f);
			Mote.Plane = RandomPlane(25.f);
		}
		const bool bBig = FMath::FRand() < FormSettings.SwirlBigShare;
		Mote.bBig = bBig;
		Mote.Scale = bBig ? FMath::FRandRange(FormSettings.SwirlBigScale.X, FormSettings.SwirlBigScale.Y)
			: FMath::FRandRange(FormSettings.SwirlPebbleScale.X, FormSettings.SwirlPebbleScale.Y);
		Mote.SpinRate = bBig ? FMath::FRandRange(120.f, 320.f) : FMath::FRandRange(400.f, 1100.f);
		if (bBig)
		{
			// 큰 돌은 덜 돌고 더 오래, 더 크게 흔들리며 들어온다.
			Mote.Turns *= 0.7f;
			Mote.Duration *= 1.3f;
			Mote.Wobble *= 1.6f;
		}
		else if (FMath::FRand() < FormSettings.SwirlFlingShare)
		{
			Mote.FlingAt = FMath::FRandRange(0.55f, 0.8f);
		}
		Mote.SpinAxis = FMath::VRand();
		Mote.MeshIndex = Index % MeshCount;
		Mote.Instance = MeshInstances[Mote.MeshIndex]++;
		SwirlMotes.Add(Mote);
	}
	// 먼지 몸통: 큰 흙먼지 덩이가 깔때기 모양으로 감아 돌며 조여 든다.
	TArray<FVector4f> PuffUVs;
	for (int32 Index = 0; Index < NumPuffs; ++Index)
	{
		FSwirlMote Mote;
		Mote.Kind = ESwirlKind::Puff;
		Mote.Start = PickStart() - 0.3f;
		Mote.Duration = FMath::FRandRange(1.3f, 2.f);
		Mote.Radius = FMath::FRandRange(FormSettings.SwirlDustRadius.X, FormSettings.SwirlDustRadius.Y);
		Mote.Angle = FMath::FRandRange(0.f, UE_TWO_PI);
		Mote.Height = Mote.Radius * FMath::FRandRange(-0.4f, 0.25f);
		if (bHasFloor && FMath::FRand() < FormSettings.SwirlFloorDustShare)
		{
			// 바닥 흙먼지가 바닥을 쓸며 모여들다가 회오리를 타고 빨려 올라간다.
			const float Yaw = FMath::FRandRange(0.f, UE_TWO_PI);
			const float Distance = FMath::FRandRange(FormSettings.SwirlDustRadius.X, FormSettings.SwirlDustRadius.Y) * 1.2f;
			const FVector Ground(Core.X + FMath::Cos(Yaw) * Distance, Core.Y + FMath::Sin(Yaw) * Distance, FloorZ + 120.f);
			const FVector Local = SwirlFrame.UnrotateVector(Ground - Core);
			Mote.Radius = FVector2D(Local.X, Local.Y).Size();
			Mote.Angle = FMath::Atan2(Local.Y, Local.X);
			Mote.Height = Local.Z;
			Mote.Duration *= 1.2f;
		}
		Mote.Turns = FMath::FRandRange(0.9f, 1.6f);
		Mote.Wobble = 0.12f;
		Mote.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		Mote.Plane = RandomPlane(15.f);
		Mote.Scale = FMath::FRandRange(FormSettings.SwirlDustSize.X, FormSettings.SwirlDustSize.Y);
		const float Shade = FMath::FRandRange(0.75f, 1.15f);
		Mote.Tint = FLinearColor(FormSettings.SwirlDustColor.R * Shade, FormSettings.SwirlDustColor.G * Shade, FormSettings.SwirlDustColor.B * Shade, 1.f);
		Mote.Instance = Index;
		// 같은 덩이가 반복돼 보이지 않게 뒤집어 쓴다.
		const bool bFlipU = FMath::RandBool();
		const bool bFlipV = FMath::RandBool();
		PuffUVs.Add(FVector4f(bFlipU ? 1.f : 0.f, bFlipV ? 1.f : 0.f, bFlipU ? 0.f : 1.f, bFlipV ? 0.f : 1.f));
		SwirlMotes.Add(Mote);
	}
	// 바람결: 바람에 쓸린 가는 먼지 줄기(2x2 묶음 텍스처의 위쪽 곧은 두 칸)가 빠르게 감아 돈다.
	TArray<FVector4f> StreakUVs;
	for (int32 Index = 0; Index < NumStreaks; ++Index)
	{
		FSwirlMote Mote;
		Mote.Kind = ESwirlKind::Streak;
		Mote.Start = PickStart();
		Mote.Duration = FMath::FRandRange(0.6f, 1.f);
		Mote.Radius = FMath::FRandRange(FormSettings.SwirlDustRadius.X * 0.75f, FormSettings.SwirlDustRadius.Y * 0.9f);
		Mote.Angle = FMath::FRandRange(0.f, UE_TWO_PI);
		Mote.Height = Mote.Radius * FMath::FRandRange(-0.25f, 0.2f);
		Mote.Turns = FMath::FRandRange(1.2f, 2.f);
		Mote.Wobble = 0.06f;
		Mote.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		Mote.Plane = RandomPlane(12.f);
		Mote.Scale = FMath::FRandRange(FormSettings.SwirlDustSize.X, FormSettings.SwirlDustSize.Y) * 1.6f;
		const float Shade = FMath::FRandRange(0.85f, 1.2f);
		Mote.Tint = FLinearColor(FormSettings.SwirlDustColor.R * Shade, FormSettings.SwirlDustColor.G * Shade, FormSettings.SwirlDustColor.B * Shade, 1.f);
		Mote.Instance = Index;
		const float U0 = FMath::RandBool() ? 0.f : 0.5f;
		StreakUVs.Add(FVector4f(U0, 0.f, U0 + 0.5f, 0.5f));
		SwirlMotes.Add(Mote);
	}

	// 동굴 진동: 벽 위쪽 여러 곳에서 흙이 흘러내린다(뭉치는 동안 띄엄띄엄).
	if (FormSettings.WallTrickleEffect)
	{
		for (int32 Index = 0; Index < FormSettings.WallTrickleCount; ++Index)
		{
			const FVector Direction = FRotator(FMath::FRandRange(10.f, 40.f), FMath::FRandRange(0.f, 360.f), 0.f).Vector();
			FHitResult Wall;
			if (World->LineTraceSingleByObjectType(Wall, Core + Direction * 300.f, Core + Direction * FormSettings.WallSearchDistance,
				FCollisionObjectQueryParams(ECC_WorldStatic), Query) && Wall.ImpactNormal.Z < 0.7f)
			{
				PendingTrickles.Emplace(FMath::FRandRange(0.f, FormTime), FTransform(FRotationMatrix::MakeFromX(Wall.ImpactNormal).ToQuat(), Wall.ImpactPoint + Wall.ImpactNormal * 30.f));
			}
		}
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	// 가운데 빛: 그림자를 드리운다(세기는 박자에 맞춰 UpdateSwirl에서).
	if (FormSettings.CoreLightIntensity > 0.f)
	{
		CoreLight = NewObject<UPointLightComponent>(this);
		CoreLight->SetMobility(EComponentMobility::Movable);
		CoreLight->SetIntensityUnits(ELightUnits::Lumens);
		CoreLight->SetIntensity(0.f);
		CoreLight->SetLightColor(FormSettings.CoreLightColor);
		CoreLight->SetAttenuationRadius(FormSettings.CoreLightRadius);
		CoreLight->SetCastShadows(EffectsQuality >= 2);
		CoreLight->RegisterComponent();
		CoreLight->SetWorldLocation(Core);
	}
	// 돌멩이: 조각 메시마다 인스턴스 묶음(출발 전에는 크기 0). 균열 빛 없는 바위 재질. 이전 프레임 변환을 넘겨 모션 블러를 받는다.
	if (MeshCount > 0)
	{
		if (UMaterialInstanceDynamic* const RockMaterial = Materials.IsValidIndex(0) ? Materials[0].Get() : nullptr)
		{
			SwirlMaterial = UMaterialInstanceDynamic::Create(RockMaterial->Parent, this);
			SwirlMaterial->CopyParameterOverrides(RockMaterial);
			SwirlMaterial->SetScalarParameterValue(PrimeParameter, 0.f);
		}
		const FTransform Hidden(FQuat::Identity, Core, FVector::ZeroVector);
		for (int32 MeshIndex = 0; MeshIndex < MeshCount; ++MeshIndex)
		{
			UInstancedStaticMeshComponent* const Pebbles = NewObject<UInstancedStaticMeshComponent>(this);
			Pebbles->SetMobility(EComponentMobility::Movable);
			Pebbles->SetStaticMesh(FractureChunks[MeshIndex]);
			Pebbles->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Pebbles->SetCanEverAffectNavigation(false);
			Pebbles->SetGenerateOverlapEvents(false);
			Pebbles->SetCastShadow(EffectsQuality >= 2);
			Pebbles->SetReceivesDecals(false);
			Pebbles->SetHasPerInstancePrevTransforms(true);
			Pebbles->RegisterComponent();
			Pebbles->SetWorldTransform(FTransform::Identity);
			if (SwirlMaterial)
			{
				for (int32 Slot = 0; Slot < Pebbles->GetNumMaterials(); ++Slot)
				{
					Pebbles->SetMaterial(Slot, SwirlMaterial);
				}
			}
			TArray<FTransform> Instances;
			Instances.Init(Hidden, MeshInstances[MeshIndex]);
			Pebbles->AddInstances(Instances, false, true);
			SwirlPebbleMeshes.Add(Pebbles);
			SwirlPrevTransforms.Add(Instances);
		}
	}
	// 그리는 것들: 굴절 띠(돌멩이마다, 큰 돌일수록 넓게) / 먼지 덩이 / 바람결.
	if (FormSettings.SwirlWarpMaterial || NumPuffs > 0 || NumStreaks > 0)
	{
		SwirlTrails = NewObject<UProceduralMeshComponent>(this);
		SwirlTrails->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SwirlTrails->SetCanEverAffectNavigation(false);
		SwirlTrails->SetCastShadow(false);
		SwirlTrails->RegisterComponent();
		SwirlTrails->SetWorldTransform(FTransform::Identity);
		int32 Section = 0;
		SwirlWarpSection = SwirlPuffSection = SwirlStreakSection = INDEX_NONE;
		if (FormSettings.SwirlWarpMaterial && NumPebbles > 0)
		{
			const int32 NumVerts = NumPebbles * TrailPoints * 2;
			TArray<FVector> Vertices;
			Vertices.Init(Core, NumVerts);
			TArray<FVector2D> UV0;
			UV0.SetNumUninitialized(NumVerts);
			TArray<int32> Triangles;
			Triangles.Reserve(NumPebbles * (TrailPoints - 1) * 6);
			for (int32 Mote = 0; Mote < NumPebbles; ++Mote)
			{
				for (int32 Point = 0; Point < TrailPoints; ++Point)
				{
					const int32 V = (Mote * TrailPoints + Point) * 2;
					const float U = static_cast<float>(Point) / (TrailPoints - 1);
					UV0[V] = FVector2D(U, 0.f);
					UV0[V + 1] = FVector2D(U, 1.f);
					if (Point + 1 < TrailPoints)
					{
						Triangles.Append({ V, V + 2, V + 1, V + 1, V + 2, V + 3 });
					}
				}
			}
			TArray<FVector> Normals;
			Normals.Init(FVector::UpVector, NumVerts);
			TArray<FProcMeshTangent> Tangents;
			Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), NumVerts);
			TArray<FLinearColor> Colors;
			Colors.Init(FLinearColor::Transparent, NumVerts);
			SwirlTrails->CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UV0, Colors, Tangents, false);
			SwirlTrails->SetMaterial(Section, FormSettings.SwirlWarpMaterial);
			SwirlWarpSection = Section++;
		}
		if (NumPuffs > 0)
		{
			CreateQuadSection(*SwirlTrails, Section, Core, PuffUVs, FormSettings.SwirlDustMaterial);
			SwirlPuffSection = Section++;
		}
		if (NumStreaks > 0)
		{
			CreateQuadSection(*SwirlTrails, Section, Core, StreakUVs, FormSettings.SwirlStreakMaterial);
			SwirlStreakSection = Section++;
		}
	}
}

void AknightMonsterCrystal::UpdateSwirl(float DeltaSeconds)
{
	using namespace knightRockSwirl;
	if (SwirlMotes.IsEmpty())
	{
		return;
	}
	SwirlRealAge += DeltaSeconds;
	const float Tempo = GetSwirlTempo();
	SwirlAge += DeltaSeconds * Tempo;
	for (int32 Index = PendingTrickles.Num() - 1; Index >= 0; --Index)
	{
		if (PendingTrickles[Index].Key <= SwirlRealAge)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.WallTrickleEffect, PendingTrickles[Index].Value.GetLocation(),
				PendingTrickles[Index].Value.Rotator(), FVector(FormSettings.WallTrickleScale));
			PendingTrickles.RemoveAtSwap(Index);
		}
	}
	if (CoreLight)
	{
		// 박자를 따라 세지고(뭉치기 끝·섬광이 가장 밝다), 낮게 일렁인다.
		const float Peak = FMath::Max(FormSettings.SwirlTempoPeak, 0.05f);
		const float Flicker = 0.85f + 0.1f * FMath::Sin(SwirlRealAge * 23.f) + 0.05f * FMath::Sin(SwirlRealAge * 61.f);
		CoreLight->SetIntensity(FormSettings.CoreLightIntensity * FMath::Clamp(Tempo / Peak, 0.f, 1.f) * Flicker);
	}
	FVector Camera = SwirlCenter + FVector(0.f, 0.f, 1000.f);
	if (const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		Camera = CameraManager->GetCameraLocation();
	}
	const FVector RockScale = GetActorScale3D();
	TArray<TArray<FTransform>> PebbleTransforms;
	PebbleTransforms.SetNum(SwirlPebbleMeshes.Num());
	for (int32 MeshIndex = 0; MeshIndex < SwirlPebbleMeshes.Num(); ++MeshIndex)
	{
		const int32 Count = SwirlPebbleMeshes[MeshIndex] ? SwirlPebbleMeshes[MeshIndex]->GetInstanceCount() : 0;
		PebbleTransforms[MeshIndex].Init(FTransform(FQuat::Identity, SwirlCenter, FVector::ZeroVector), Count);
	}
	// 섹션별 꼭짓점(안 보이는 것은 가운데에 접어 둔다).
	auto MakeArrays = [this](int32 Section, TArray<FVector>& Vertices, TArray<FVector>& Normals, TArray<FProcMeshTangent>& Tangents, TArray<FLinearColor>& Colors)
	{
		if (Section == INDEX_NONE || !SwirlTrails)
		{
			return false;
		}
		const int32 Num = SwirlTrails->GetProcMeshSection(Section)->ProcVertexBuffer.Num();
		Vertices.Init(SwirlCenter, Num);
		Normals.Init(FVector::UpVector, Num);
		Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), Num);
		Colors.Init(FLinearColor::Transparent, Num);
		return true;
	};
	TArray<FVector> WarpVertices, PuffVertices, StreakVertices;
	TArray<FVector> WarpNormals, PuffNormals, StreakNormals;
	TArray<FProcMeshTangent> WarpTangents, PuffTangents, StreakTangents;
	TArray<FLinearColor> WarpColors, PuffColors, StreakColors;
	const bool bWarp = MakeArrays(SwirlWarpSection, WarpVertices, WarpNormals, WarpTangents, WarpColors);
	const bool bPuffs = MakeArrays(SwirlPuffSection, PuffVertices, PuffNormals, PuffTangents, PuffColors);
	const bool bStreaks = MakeArrays(SwirlStreakSection, StreakVertices, StreakNormals, StreakTangents, StreakColors);

	bool bAnyLeft = false;
	int32 PebbleIndex = 0;
	FVector Points[TrailPoints];
	for (FSwirlMote& Mote : SwirlMotes)
	{
		const bool bPebble = Mote.Kind == ESwirlKind::Pebble;
		const int32 MyPebble = bPebble ? PebbleIndex++ : INDEX_NONE;
		if (Mote.Start > SwirlStopAge)
		{
			Mote.bShown = false;
			continue;
		}
		const float Age = SwirlAge - Mote.Start;
		const float Duration = FMath::Max(Mote.Duration, 0.01f);
		const float S = Age / Duration;
		const float End = Mote.FlingAt > 0.f ? Mote.FlingAt + 1.3f / Duration : 1.f;
		bAnyLeft |= S < End;
		if (S < 0.f || S >= End)
		{
			Mote.bShown = false;
			continue;
		}
		const FVector Head = GetMotePoint(Mote, S);
		const FVector ToCamera = (Camera - Head).GetSafeNormal();
		if (bPebble)
		{
			if (Mote.bFloor && !Mote.bLifted)
			{
				Mote.bLifted = true;
				// 벽에서 뜯길 때만 흙이 부스러진다(바닥에서는 풀 무더기처럼 보여서 뺀다).
				if (FormSettings.SwirlLiftEffect && Mote.SurfaceNormal.Z < 0.7f)
				{
					UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, FormSettings.SwirlLiftEffect, GetSwirlPoint(Mote, 0.f),
						FRotationMatrix::MakeFromX(Mote.SurfaceNormal).Rotator(), FVector(FormSettings.SwirlLiftScale * (Mote.bBig ? 1.6f : 1.f)));
				}
			}
			// 나타날 때 커지고, 바위에 닿기 직전 빨려 들어 줄어든다(튕겨 나간 것은 떨어지며 사라진다).
			const float Fade = Mote.FlingAt > 0.f && S > Mote.FlingAt ? 1.f - FMath::SmoothStep(End - 0.25f / Duration, End, S) : 1.f - FMath::SmoothStep(0.9f, 1.f, S);
			const float Size = Mote.Scale * FMath::SmoothStep(0.f, 0.06f, S) * Fade;
			if (PebbleTransforms.IsValidIndex(Mote.MeshIndex) && PebbleTransforms[Mote.MeshIndex].IsValidIndex(Mote.Instance))
			{
				PebbleTransforms[Mote.MeshIndex][Mote.Instance] = FTransform(FQuat(Mote.SpinAxis, FMath::DegreesToRadians(Mote.SpinRate * Age)), Head, RockScale * Size);
				// 막 나타난 것은 이전 변환을 지금과 같게 둬서 가운데에서 늘어나는 블러가 생기지 않게 한다.
				if (!Mote.bShown && SwirlPrevTransforms.IsValidIndex(Mote.MeshIndex) && SwirlPrevTransforms[Mote.MeshIndex].IsValidIndex(Mote.Instance))
				{
					SwirlPrevTransforms[Mote.MeshIndex][Mote.Instance] = PebbleTransforms[Mote.MeshIndex][Mote.Instance];
				}
			}
			Mote.bShown = true;
			// 굴절 띠: 큰 돌 뒤로 짧게(보통 돌은 가늘게), 지나온 자리를 궤도식으로 다시 짚어 매끈하다.
			if (bWarp && !(Mote.FlingAt > 0.f && S > Mote.FlingAt))
			{
				const float Width = FormSettings.SwirlWarpWidth * (Mote.bBig ? 1.f : 0.35f);
				const float Alpha = FMath::SmoothStep(0.f, 0.1f, S) * (1.f - FMath::SmoothStep(0.85f, 1.f, S));
				const float Step = FormSettings.SwirlTrailTime * (Mote.bBig ? 1.f : 0.6f) / Duration / (TrailPoints - 1);
				for (int32 Point = 0; Point < TrailPoints; ++Point)
				{
					Points[Point] = Point == 0 ? Head : GetSwirlPoint(Mote, FMath::Max(S - Step * Point, 0.f));
				}
				for (int32 Point = 0; Point < TrailPoints; ++Point)
				{
					const float T = static_cast<float>(Point) / (TrailPoints - 1);
					const FVector Along = Points[FMath::Max(Point - 1, 0)] - Points[FMath::Min(Point + 1, TrailPoints - 1)];
					const FVector Facing = (Camera - Points[Point]).GetSafeNormal();
					const FVector Side = FVector::CrossProduct(Along, Facing).GetSafeNormal() * Width * (1.f - 0.5f * T) * 0.5f;
					const int32 V = (MyPebble * TrailPoints + Point) * 2;
					WarpVertices[V] = Points[Point] - Side;
					WarpVertices[V + 1] = Points[Point] + Side;
					WarpNormals[V] = WarpNormals[V + 1] = Facing;
					WarpTangents[V] = WarpTangents[V + 1] = FProcMeshTangent(-Along.GetSafeNormal(), false);
					WarpColors[V] = WarpColors[V + 1] = FLinearColor(1.f, 1.f, 1.f, S - Step * Point >= 0.f ? Alpha * FMath::Pow(1.f - T, 1.5f) : 0.f);
				}
			}
			continue;
		}
		// 먼지 덩이·바람결: 화면에서 움직이는 방향으로 늘인 사각형.
		const FVector Velocity = Head - GetSwirlPoint(Mote, FMath::Max(S - 0.02f, 0.f));
		FVector Along = Velocity - ToCamera * FVector::DotProduct(Velocity, ToCamera);
		Along = Along.IsNearlyZero() ? FVector::CrossProduct(ToCamera, FVector::UpVector).GetSafeNormal() : Along.GetSafeNormal();
		const FVector Across = FVector::CrossProduct(ToCamera, Along).GetSafeNormal();
		const float Speed = Velocity.Size() / (0.02f * Duration);
		if (Mote.Kind == ESwirlKind::Puff && bPuffs)
		{
			// 커지며 짙어졌다가 가운데에 닿기 전 옅어진다. 빠를수록 길게 끌린다.
			const float Size = Mote.Scale * FMath::Lerp(1.f, 0.6f, S);
			const float Stretch = 1.f + FMath::Min(Speed / 2500.f, 1.5f);
			const float Alpha = FormSettings.SwirlDustOpacity * FMath::SmoothStep(0.f, 0.08f, S) * (1.f - FMath::SmoothStep(0.65f, 1.f, S));
			WriteQuad(PuffVertices, PuffNormals, PuffTangents, PuffColors, Mote.Instance, Head, Along * Size * Stretch * 0.5f, Across * Size * 0.5f, ToCamera,
				FLinearColor(Mote.Tint.R, Mote.Tint.G, Mote.Tint.B, Alpha));
		}
		else if (Mote.Kind == ESwirlKind::Streak && bStreaks)
		{
			const float Alpha = FormSettings.SwirlStreakOpacity * FMath::SmoothStep(0.f, 0.15f, S) * (1.f - FMath::SmoothStep(0.75f, 1.f, S));
			WriteQuad(StreakVertices, StreakNormals, StreakTangents, StreakColors, Mote.Instance, Head, Along * Mote.Scale * 0.5f, Across * Mote.Scale * 0.12f, ToCamera,
				FLinearColor(Mote.Tint.R, Mote.Tint.G, Mote.Tint.B, Alpha));
		}
	}
	for (int32 MeshIndex = 0; MeshIndex < SwirlPebbleMeshes.Num(); ++MeshIndex)
	{
		if (SwirlPebbleMeshes[MeshIndex] && !PebbleTransforms[MeshIndex].IsEmpty() && SwirlPrevTransforms.IsValidIndex(MeshIndex))
		{
			SwirlPebbleMeshes[MeshIndex]->BatchUpdateInstancesTransforms(0, PebbleTransforms[MeshIndex], SwirlPrevTransforms[MeshIndex], true, true, false);
			SwirlPrevTransforms[MeshIndex] = PebbleTransforms[MeshIndex];
		}
	}
	if (bWarp)
	{
		SwirlTrails->UpdateMeshSection_LinearColor(SwirlWarpSection, WarpVertices, WarpNormals, TArray<FVector2D>(), WarpColors, WarpTangents);
	}
	if (bPuffs)
	{
		SwirlTrails->UpdateMeshSection_LinearColor(SwirlPuffSection, PuffVertices, PuffNormals, TArray<FVector2D>(), PuffColors, PuffTangents);
	}
	if (bStreaks)
	{
		SwirlTrails->UpdateMeshSection_LinearColor(SwirlStreakSection, StreakVertices, StreakNormals, TArray<FVector2D>(), StreakColors, StreakTangents);
	}
	// 섬광 뒤 남은 것이 다 빨려 들면 정리한다.
	if (!bAnyLeft && SwirlAge > SwirlStopAge)
	{
		StopSwirl();
	}
}

void AknightMonsterCrystal::StopSwirl()
{
	for (UInstancedStaticMeshComponent* const Pebbles : SwirlPebbleMeshes)
	{
		if (Pebbles)
		{
			Pebbles->DestroyComponent();
		}
	}
	SwirlPebbleMeshes.Reset();
	SwirlPrevTransforms.Reset();
	if (SwirlTrails)
	{
		SwirlTrails->DestroyComponent();
		SwirlTrails = nullptr;
	}
	SwirlWarpSection = SwirlPuffSection = SwirlStreakSection = INDEX_NONE;
	PendingTrickles.Reset();
	if (CoreLight)
	{
		CoreLight->DestroyComponent();
		CoreLight = nullptr;
	}
	SwirlMotes.Reset();
	SwirlMaterial = nullptr;
}

void AknightMonsterCrystal::BeginFlightFx()
{
	using namespace knightRockSwirl;
	WakeDistance = TailDistance = ShedDistance = 0.f;
	ApproachLinger = -1.f;
	// 먼지 덩이(지면 후류·흙 꼬리)와 털려 떨어지는 부스러기. 칸은 돌려 쓰고(가장 오래된 것을 덮는다), 바위가 남아 있는 동안 다시 쓴다.
	if (Impact.FlightDustMaterial && !FlightDust)
	{
		FlightDust = NewObject<UProceduralMeshComponent>(this);
		FlightDust->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FlightDust->SetCanEverAffectNavigation(false);
		FlightDust->SetCastShadow(false);
		FlightDust->RegisterComponent();
		FlightDust->SetWorldTransform(FTransform::Identity);
		TArray<FVector4f> UVs;
		for (int32 Index = 0; Index < FlightPuffCapacity; ++Index)
		{
			const bool bFlipU = FMath::RandBool();
			const bool bFlipV = FMath::RandBool();
			UVs.Add(FVector4f(bFlipU ? 1.f : 0.f, bFlipV ? 1.f : 0.f, bFlipU ? 0.f : 1.f, bFlipV ? 0.f : 1.f));
		}
		CreateQuadSection(*FlightDust, 0, GetActorLocation(), UVs, Impact.FlightDustMaterial);
		FlightPuffs.SetNum(FlightPuffCapacity);
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (EffectsQuality >= 1 && !FlightChips && FractureChunks.Num() > 0 && FractureChunks[0])
	{
		FlightChips = NewObject<UInstancedStaticMeshComponent>(this);
		FlightChips->SetMobility(EComponentMobility::Movable);
		FlightChips->SetStaticMesh(FractureChunks[0]);
		FlightChips->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FlightChips->SetCanEverAffectNavigation(false);
		FlightChips->SetGenerateOverlapEvents(false);
		FlightChips->SetCastShadow(EffectsQuality >= 2);
		FlightChips->SetReceivesDecals(false);
		FlightChips->SetHasPerInstancePrevTransforms(true);
		FlightChips->RegisterComponent();
		FlightChips->SetWorldTransform(FTransform::Identity);
		if (UMaterialInstanceDynamic* const RockMaterial = Materials.IsValidIndex(0) ? Materials[0].Get() : nullptr)
		{
			UMaterialInstanceDynamic* const ChipMaterial = UMaterialInstanceDynamic::Create(RockMaterial->Parent, this);
			ChipMaterial->CopyParameterOverrides(RockMaterial);
			ChipMaterial->SetScalarParameterValue(PrimeParameter, 0.f);
			for (int32 Slot = 0; Slot < FlightChips->GetNumMaterials(); ++Slot)
			{
				FlightChips->SetMaterial(Slot, ChipMaterial);
			}
		}
		TArray<FTransform> Hidden;
		Hidden.Init(FTransform(FQuat::Identity, GetActorLocation(), FVector::ZeroVector), FlightChipCapacity);
		FlightChips->AddInstances(Hidden, false, true);
		FlightChipPrev = Hidden;
		FlightChipMotes.SetNum(FlightChipCapacity);
	}
	// 접근 압박: 내 카메라에 시야각·떨림 모디파이어를 건다(세기는 거리로 매 프레임).
	if (APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		if (!ApproachModifier.IsValid() && Impact.ApproachFOV + Impact.ApproachShake > 0.f)
		{
			if (UknightRockApproachCameraModifier* const Modifier = Cast<UknightRockApproachCameraModifier>(
				CameraManager->AddNewCameraModifier(UknightRockApproachCameraModifier::StaticClass())))
			{
				Modifier->FOVAmount = Impact.ApproachFOV;
				Modifier->ShakeAngle = Impact.ApproachShake;
				Modifier->Strength = 0.f;
				ApproachModifier = Modifier;
			}
		}
	}
}

void AknightMonsterCrystal::SpawnFlightPuff(const FVector& Location, const FVector& Velocity, float Size, float Grow, float Life, float Opacity)
{
	if (FlightPuffs.IsEmpty())
	{
		return;
	}
	FFlightMote& Mote = FlightPuffs[NextFlightPuff];
	NextFlightPuff = (NextFlightPuff + 1) % FlightPuffs.Num();
	Mote.Location = Location;
	Mote.Velocity = Velocity;
	Mote.Age = 0.f;
	Mote.Life = Life;
	Mote.Size = Size;
	Mote.Grow = Grow;
	Mote.Opacity = Opacity;
	const float Shade = FMath::FRandRange(0.8f, 1.15f);
	Mote.Tint = FLinearColor(Impact.FlightDustColor.R * Shade, Impact.FlightDustColor.G * Shade, Impact.FlightDustColor.B * Shade, 1.f);
}

void AknightMonsterCrystal::SpawnFlightChip(const FVector& Location, const FVector& Velocity)
{
	if (FlightChipMotes.IsEmpty())
	{
		return;
	}
	FFlightMote& Mote = FlightChipMotes[NextFlightChip];
	NextFlightChip = (NextFlightChip + 1) % FlightChipMotes.Num();
	Mote.Location = Location;
	Mote.Velocity = Velocity;
	Mote.Age = 0.f;
	Mote.Life = FMath::FRandRange(0.9f, 1.4f);
	Mote.Size = FMath::FRandRange(Impact.ShedScale.X, Impact.ShedScale.Y);
	Mote.Spin = FMath::FRandRange(500.f, 1400.f);
	Mote.SpinAxis = FMath::VRand();
	Mote.bShown = false;
}

void AknightMonsterCrystal::EmitFlightFx(const FVector& PreviousCenter, const FVector& Center)
{
	UWorld* const World = GetWorld();
	const FVector Step = Center - PreviousCenter;
	const float Moved = Step.Size();
	if (!World || Moved <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	const FVector Forward = Step / Moved;
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
	const float Radius = Impact.BodyRadius;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightRockFlightWake), false, this);
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	const float SpacingScale = EffectsQuality >= 3 ? 1.f : (EffectsQuality == 2 ? 1.2f : (EffectsQuality == 1 ? 1.55f : 2.1f));
	const float WakeStep = Impact.WakeSpacing * SpacingScale;
	const float TailStep = Impact.TailSpacing * SpacingScale;
	const float ShedStep = Impact.ShedSpacing * SpacingScale;
	// 지면 후류: 바위 아래 바닥에서 흙먼지가 양옆·뒤로 밀려 일어난다. 낮게 날수록 진하다.
	if (WakeStep > 0.f)
	{
		WakeDistance += Moved;
		while (WakeDistance >= WakeStep)
		{
			WakeDistance -= WakeStep;
			const FVector At = Center - Forward * WakeDistance;
			FHitResult Floor;
			if (World->LineTraceSingleByObjectType(Floor, At, At - FVector::UpVector * Impact.WakeHeight, FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				const float Low = 1.f - Floor.Distance / FMath::Max(Impact.WakeHeight, 1.f);
				for (const float Sign : { -1.f, 1.f })
				{
					const FVector Out = Side * Sign;
					const FVector Spot = Floor.ImpactPoint + Out * FMath::FRandRange(0.f, Radius * 0.6f) + FVector::UpVector * 60.f;
					const FVector Velocity = Out * FMath::FRandRange(700.f, 1300.f) * Low + Forward * FMath::FRandRange(500.f, 1100.f) + FVector::UpVector * FMath::FRandRange(80.f, 260.f);
					SpawnFlightPuff(Spot, Velocity, FMath::FRandRange(Impact.WakeSize.X, Impact.WakeSize.Y), 1.8f, FMath::FRandRange(1.1f, 1.7f), Impact.WakeOpacity * Low);
				}
			}
		}
	}
	// 흙 꼬리: 바위 뒤로 굵게 끌리며 퍼진다(바위를 조금 늦게 따라온다).
	if (TailStep > 0.f)
	{
		TailDistance += Moved;
		while (TailDistance >= TailStep)
		{
			TailDistance -= TailStep;
			const FVector At = Center - Forward * (TailDistance + Radius * 0.6f) + FMath::VRand() * Radius * 0.35f;
			SpawnFlightPuff(At, Forward * FMath::FRandRange(600.f, 1400.f) + FMath::VRand() * 200.f, FMath::FRandRange(Impact.TailSize.X, Impact.TailSize.Y), 1.4f,
				FMath::FRandRange(0.6f, 1.f), Impact.TailOpacity);
		}
	}
	// 부스러기: 바위 겉에서 흙덩이·잔돌이 털려 뒤로 처지며 떨어진다.
	if (EffectsQuality >= 1 && ShedStep > 0.f)
	{
		ShedDistance += Moved;
		while (ShedDistance >= ShedStep)
		{
			ShedDistance -= ShedStep;
			const FVector Offset = (FMath::VRand() - Forward * 0.5f).GetSafeNormal() * Radius * FMath::FRandRange(0.5f, 0.85f);
			SpawnFlightChip(Center - Forward * ShedDistance + Offset, Forward * Impact.Speed * FMath::FRandRange(0.55f, 0.8f) + Offset.GetSafeNormal() * FMath::FRandRange(200.f, 500.f));
		}
	}
}

bool AknightMonsterCrystal::UpdateFlightFx(float DeltaSeconds)
{
	using namespace knightRockSwirl;
	bool bAlive = false;
	FVector Camera = GetActorLocation() + FVector(0.f, 0.f, 1000.f);
	if (const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		Camera = CameraManager->GetCameraLocation();
	}
	// 접근 압박·도플러: 날아오는 동안 바위와 카메라 거리로 세기를 정하고, 박힌 뒤 잠깐 남았다가 걷어 낸다.
	if (UknightRockApproachCameraModifier* const Modifier = ApproachModifier.Get())
	{
		if (ThrowPhase == EThrowPhase::Flying)
		{
			const float Distance = FVector::Dist(GetCenter(), Camera);
			Modifier->Strength = 1.f - FMath::SmoothStep(Impact.ApproachRadius * 0.15f, Impact.ApproachRadius, static_cast<float>(Distance));
			bAlive = true;
		}
		else
		{
			if (ApproachLinger < 0.f)
			{
				ApproachLinger = 0.f;
			}
			ApproachLinger += DeltaSeconds;
			Modifier->Strength = 0.f;
			if (ApproachLinger > 0.6f)
			{
				if (APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
				{
					CameraManager->RemoveCameraModifier(Modifier);
				}
				ApproachModifier.Reset();
			}
			else
			{
				bAlive = true;
			}
		}
	}
	if (FlightDust)
	{
		const int32 NumVerts = FlightPuffs.Num() * 4;
		TArray<FVector> Vertices;
		Vertices.Init(GetActorLocation(), NumVerts);
		TArray<FVector> Normals;
		Normals.Init(FVector::UpVector, NumVerts);
		TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), NumVerts);
		TArray<FLinearColor> Colors;
		Colors.Init(FLinearColor::Transparent, NumVerts);
		bool bAnyPuff = false;
		for (int32 Index = 0; Index < FlightPuffs.Num(); ++Index)
		{
			FFlightMote& Mote = FlightPuffs[Index];
			if (Mote.Age >= Mote.Life)
			{
				continue;
			}
			Mote.Age += DeltaSeconds;
			// 공기 저항으로 빠르게 느려지며 퍼진다.
			Mote.Location += Mote.Velocity * DeltaSeconds;
			Mote.Velocity *= FMath::Exp(-2.6f * DeltaSeconds);
			const float T = FMath::Clamp(Mote.Age / FMath::Max(Mote.Life, 0.01f), 0.f, 1.f);
			if (T >= 1.f)
			{
				continue;
			}
			bAnyPuff = true;
			const float Size = Mote.Size * (1.f + Mote.Grow * (1.f - FMath::Square(1.f - T)));
			const float Alpha = Mote.Opacity * FMath::SmoothStep(0.f, 0.1f, T) * (1.f - FMath::SmoothStep(0.35f, 1.f, T));
			const FVector ToCamera = (Camera - Mote.Location).GetSafeNormal();
			FVector Along = Mote.Velocity - ToCamera * FVector::DotProduct(Mote.Velocity, ToCamera);
			const float Stretch = 1.f + FMath::Min(Along.Size() / 2500.f, 0.8f);
			Along = Along.IsNearlyZero() ? FVector::CrossProduct(ToCamera, FVector::UpVector).GetSafeNormal() : Along.GetSafeNormal();
			const FVector Across = FVector::CrossProduct(ToCamera, Along).GetSafeNormal();
			WriteQuad(Vertices, Normals, Tangents, Colors, Index, Mote.Location, Along * Size * Stretch * 0.5f, Across * Size * 0.5f, ToCamera,
				FLinearColor(Mote.Tint.R, Mote.Tint.G, Mote.Tint.B, Alpha));
		}
		if (bAnyPuff || bFlightDustDirty)
		{
			FlightDust->UpdateMeshSection_LinearColor(0, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
			bFlightDustDirty = bAnyPuff;
		}
		bAlive |= bAnyPuff;
	}
	if (FlightChips)
	{
		TArray<FTransform> Transforms;
		Transforms.Init(FTransform(FQuat::Identity, GetActorLocation(), FVector::ZeroVector), FlightChipMotes.Num());
		bool bAnyChip = false;
		const FVector RockScale = GetActorScale3D();
		for (int32 Index = 0; Index < FlightChipMotes.Num(); ++Index)
		{
			FFlightMote& Mote = FlightChipMotes[Index];
			if (Mote.Age >= Mote.Life)
			{
				Mote.bShown = false;
				continue;
			}
			Mote.Age += DeltaSeconds;
			Mote.Velocity.Z -= 1500.f * DeltaSeconds;
			Mote.Velocity *= FMath::Exp(-0.8f * DeltaSeconds);
			Mote.Location += Mote.Velocity * DeltaSeconds;
			const float T = Mote.Age / FMath::Max(Mote.Life, 0.01f);
			if (T >= 1.f)
			{
				Mote.bShown = false;
				continue;
			}
			bAnyChip = true;
			const float Size = Mote.Size * (1.f - FMath::SmoothStep(0.75f, 1.f, T));
			Transforms[Index] = FTransform(FQuat(Mote.SpinAxis, FMath::DegreesToRadians(Mote.Spin * Mote.Age)), Mote.Location, RockScale * Size);
			if (!Mote.bShown && FlightChipPrev.IsValidIndex(Index))
			{
				FlightChipPrev[Index] = Transforms[Index];
			}
			Mote.bShown = true;
		}
		if (bAnyChip || bFlightChipsDirty)
		{
			FlightChips->BatchUpdateInstancesTransforms(0, Transforms, FlightChipPrev, true, true, false);
			FlightChipPrev = Transforms;
			bFlightChipsDirty = bAnyChip;
		}
		bAlive |= bAnyChip;
	}
	return bAlive;
}

void AknightMonsterCrystal::PlayScaledCameraShake(TSubclassOf<UCameraShakeBase> Shake, const FVector& Epicenter, float InnerRadius, float OuterRadius, float Scale) const
{
	UWorld* const World = GetWorld();
	if (!Shake || !World || Scale <= 0.f)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* const Controller = It->Get();
		APlayerCameraManager* const Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
		if (!Camera || !Controller->IsLocalController())
		{
			continue;
		}
		const float Distance = FVector::Dist(Camera->GetCameraLocation(), Epicenter);
		const float Falloff = Distance <= InnerRadius ? 1.f : 1.f - FMath::Clamp((Distance - InnerRadius) / FMath::Max(OuterRadius - InnerRadius, 1.f), 0.f, 1.f);
		if (Falloff > 0.f)
		{
			Camera->StartCameraShake(Shake, Scale * Falloff);
		}
	}
}

void AknightMonsterCrystal::Crumble()
{
	// 이미 터졌거나 부서진 바위는 건너뛴다(떠 있는 바위는 Broken이어도 부순다).
	if (IsActorBeingDestroyed() || (State == EknightCrystalState::Broken && !IsAirborne()))
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	GetWorldTimerManager().ClearTimer(ThrownLifeTimer);
	FinishRegrow();
	const bool bWasForming = ThrowPhase == EThrowPhase::Forming;
	ThrowPhase = EThrowPhase::None;
	GlowFadeAge = -1.f;
	StopThrowAudio();
	StopFormEffects();
	// 뭉치는 중이었으면 아직 바위 모양이 없으니 조각을 튕기지 않는다.
	if (!bWasForming)
	{
		SpawnChunks(GetActorLocation());
	}
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SyncMonsterWalls();
	if (RegrowLandEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, RegrowLandEffect, GetActorLocation(), GetActorRotation(), FVector(RegrowLandEffectScale));
	}
	FadeCrater();
	UE_LOG(LogknightAI, Log, TEXT("%s: crumbled."), *GetName());
	if (!bThrown)
	{
		// 배치 바위는 액터를 유지하고 자동 복구 설정을 따른다.
		TryScheduleRestore();
		return;
	}
	SetLifeSpan(Chunks.IsEmpty() ? 0.1f : 1.5f + ChunkLifetime + ChunkShrinkTime + 0.2f);
}

bool AknightMonsterCrystal::Absorb()
{
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated &&
		!(bCollapseAbsorbed && State == EknightCrystalState::Priming))
	{
		return false;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	FinishRegrow();
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SyncMonsterWalls();
	UE_LOG(LogknightAI, Log, TEXT("%s: absorbed."), *GetName());
	if (bThrown)
	{
		GetWorldTimerManager().ClearTimer(ThrownLifeTimer);
		FadeCrater();
		SetLifeSpan(0.1f);
		return true;
	}
	TryScheduleRestore();
	return true;
}

void AknightMonsterCrystal::SetCollapseAbsorbed(bool bAbsorbed)
{
	if (bCollapseAbsorbed == bAbsorbed) return;
	bCollapseAbsorbed = bAbsorbed;
	if (!bAbsorbed)
	{
		TryScheduleRestore();
		return;
	}
	if (IsAirborne())
	{
		Crumble();
		return;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	FinishRegrow();
	// Already broken rocks can be partway through rising when the finale starts.
	if (!Absorb())
	{
		Mesh->SetVisibility(false, true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SyncMonsterWalls();
	}
}

bool AknightMonsterCrystal::LaunchCollapsePillar(const FVector& Aim, const FknightThrownRockImpact& Settings)
{
	// The finale owns the impact clock and the lifetime of its cover.
	if (ThrowPhase == EThrowPhase::Forming)
	{
		ThrowAge = ThrowDuration;
		UpdateForming(0.f);
	}
	FVector Start, Landing;
	if (!IsReadyToLaunch() || !PredictThrowLanding(Aim, Settings, Start, Landing) || !Landing.Equals(Aim, 40.f))
	{
		return false;
	}
	Launch(GetOwner(), Aim, Settings);
	CollapseBlocksLeft = 2;
	GetWorldTimerManager().ClearTimer(ThrownLifeTimer);
	return true;
}

void AknightMonsterCrystal::AdvanceCollapsePillar(float FlightAlpha)
{
	if (CollapseBlocksLeft > 0 && ThrowPhase == EThrowPhase::Flying)
	{
		MoveAlongFlight(FlightAlpha);
	}
}

void AknightMonsterCrystal::ShowCollapseSweepImpact()
{
	if (CollapseBlocksLeft <= 0 || !IsCover()) return;
	// The visible contact precedes consumption of the block at the end of the sweep.
	Drain = CollapseBlocksLeft == 1 ? 1.f : .5f;
	for (UMaterialInstanceDynamic* Instance : Materials)
	{
		Instance->SetVectorParameterValue(TEXT("CrackColor"), FLinearColor(.34f, .012f, .006f));
		Instance->SetVectorParameterValue(TEXT("DrainColor"), FLinearColor(.85f, .026f, .009f));
		Instance->SetScalarParameterValue(TEXT("DrainIntensity"), 1.25f);
		Instance->SetScalarParameterValue(TEXT("PulseMin"), .33f);
		Instance->SetScalarParameterValue(TEXT("PulseMax"), .46f);
	}
	UpdateMaterial();
}

void AknightMonsterCrystal::BlockCollapseSweep()
{
	if (CollapseBlocksLeft <= 0 || !IsCover()) return;
	if (--CollapseBlocksLeft == 0)
	{
		Crumble();
	}
}

void AknightMonsterCrystal::LightCollapsePillar()
{
	Drain = 1.f;
	UpdateMaterial();
}

void AknightMonsterCrystal::ResetAfterCrystalAbsorb(AknightMonsterCharacterBase& Monster, float EnragedRestoreDelay)
{
	if (bThrown)
	{
		if (GetOwner() == &Monster && State != EknightCrystalState::Priming)
		{
			Crumble();
		}
		return;
	}
	if (Source.IsValid() && Source.Get() != &Monster)
	{
		return;
	}
	SetContaminationSource(&Monster);
	RestoreAfterAbsorbDelay = IsSourceEnraged() ? EnragedRestoreDelay : 0.f;
	if (State == EknightCrystalState::Priming)
	{
		// 폭발은 끝까지 진행하고, 그때부터 복구를 기다린다.
		return;
	}
	if (State == EknightCrystalState::Broken)
	{
		TryScheduleRestore();
		return;
	}
	Crumble();
}

void AknightMonsterCrystal::Restore()
{
	if (bThrown)
	{
		Crumble();
		return;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	RestoreAfterAbsorbDelay = 0.f;
	// 터져서 안 보이던 바위만 솟아오른다. 서 있던 바위(디버그 복구)는 상태만 되돌린다.
	const bool bAnimate = State == EknightCrystalState::Broken && RegrowWarnTime + RegrowTime > 0.f && Mesh->GetStaticMesh();
	FinishRegrow();
	Prime = 0.f;
	if (!bAnimate)
	{
		Mesh->SetVisibility(true, true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		SyncMonsterWalls();
		RefreshMonsterBlocking();
		SetState(EknightCrystalState::Normal);
		return;
	}
	// 크기를 키우면 풍선처럼 부푼다. 크기는 그대로 두고 메시 꼭대기까지 땅속에 묻었다가 밀어 올린다.
	RestLocation = GetActorLocation();
	RegrowDepth = Mesh->GetStaticMesh()->GetBoundingBox().Max.Z * GetActorScale3D().Z + 20.f;
	RegrowAge = 0.f;
	bRisen = false;
	bLanded = false;
	// 예고 동안은 묻힌 채 보이기만 한다(충돌 없음). 땅 위로 나온 부분은 머티리얼이 달아오른 모습으로 그린다.
	SetActorLocation(RestLocation - FVector::UpVector * RegrowDepth, false, nullptr, ETeleportType::TeleportPhysics);
	Form = 0.f;
	FormLine = RegrowDepth / FMath::Max(GetActorScale3D().Z, KINDA_SMALL_NUMBER);
	UpdateMaterial();
	Mesh->SetVisibility(true, true);
	if (RegrowEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, RegrowEffect, RestLocation, GetActorRotation(), FVector(RegrowEffectScale));
	}
	SetActorTickEnabled(true);
	if (RegrowWarnTime <= 0.f)
	{
		StartRise();
	}
}

void AknightMonsterCrystal::StartRise()
{
	bRisen = true;
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SyncMonsterWalls();
	PushPlayersAway();
	PushPlayersOutOfMesh();
	RefreshMonsterBlocking();
	SetState(EknightCrystalState::Normal);
}

void AknightMonsterCrystal::PushPlayersAway()
{
	// 플레이어만 민다(몬스터는 RefreshMonsterBlocking이 벗어날 때까지 통과시킨다). 캡슐이 바위 반경에 걸치면 바깥으로 띄워 보낸다.
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* const Character = *It;
		if (Character->IsA<AknightMonsterCharacterBase>())
		{
			continue;
		}
		const FVector Offset = Character->GetActorLocation() - RestLocation;
		const float Reach = CoverRadius * 1.2f + Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (Offset.SizeSquared2D() > FMath::Square(Reach) || FMath::Abs(Offset.Z) > RegrowDepth)
		{
			continue;
		}
		const FVector Away = Offset.GetSafeNormal2D().IsNearlyZero() ? GetActorForwardVector() : Offset.GetSafeNormal2D();
		Character->LaunchCharacter(Away * RegrowPushSpeed + FVector::UpVector * RegrowPushSpeed * 0.35f, true, true);
	}
}

void AknightMonsterCrystal::PushPlayersOutOfMesh()
{
	if (!Mesh->IsCollisionEnabled())
	{
		return;
	}
	const FVector Base = GetActorLocation();
	const float Step = 20.f;
	const float MaxPush = CoverRadius * 2.5f + 200.f;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* const Character = *It;
		UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
		if (Character->IsA<AknightMonsterCharacterBase>() || !Capsule
			|| FVector::DistSquared2D(Capsule->GetComponentLocation(), Base) > FMath::Square(MaxPush + Capsule->GetScaledCapsuleRadius()))
		{
			continue;
		}
		const FVector From = Capsule->GetComponentLocation();
		const FQuat Rotation = Capsule->GetComponentQuat();
		// 조금 부풀린 캡슐로 재서 딱 붙은 자리에서 다시 끼이지 않게 한다.
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() + 5.f, Capsule->GetScaledCapsuleHalfHeight());
		FMTDResult MTD;
		if (!Mesh->ComputePenetration(MTD, Shape, From, Rotation))
		{
			continue;
		}
		// 위로 빼면 바위 위에 올라탄다. 바위 가운데에서 먼 수평 쪽을 먼저 보고, 막혔으면(벽, 다른 바위) 옆으로 돌려 본다.
		FVector Away = (From - Base).GetSafeNormal2D();
		if (Away.IsNearlyZero())
		{
			Away = ThrowDirection.GetSafeNormal2D().IsNearlyZero() ? GetActorForwardVector().GetSafeNormal2D() : ThrowDirection.GetSafeNormal2D();
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightRockPushOut), false, Character);
		bool bMoved = false;
		for (const float Turn : { 0.f, 50.f, -50.f, 100.f, -100.f, 180.f })
		{
			const FVector Direction = Away.RotateAngleAxis(Turn, FVector::UpVector);
			for (float Distance = Step; Distance <= MaxPush && !bMoved; Distance += Step)
			{
				const FVector To = From + Direction * Distance;
				if (Mesh->ComputePenetration(MTD, Shape, To, Rotation))
				{
					continue;
				}
				if (GetWorld()->OverlapBlockingTestByChannel(To, Rotation, Capsule->GetCollisionObjectType(), Shape, Params))
				{
					break;
				}
				Character->SetActorLocation(To, false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogknightAI, Log, TEXT("%s: pushed %s out of the rock by %.0f cm."), *GetName(), *Character->GetName(), Distance);
				bMoved = true;
			}
			if (bMoved)
			{
				break;
			}
		}
		if (!bMoved)
		{
			UE_LOG(LogknightAI, Warning, TEXT("%s: %s overlaps the rock and no free spot was found nearby."), *GetName(), *Character->GetName());
		}
	}
}

void AknightMonsterCrystal::StartGuardPush(ACharacter& Character, const FVector& From, const FVector& Fallback)
{
	FVector Direction = (Character.GetActorLocation() - From).GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		Direction = Fallback.GetSafeNormal2D();
	}
	if (Direction.IsNearlyZero() || Impact.GuardPushTime <= 0.f)
	{
		return;
	}
	// 바위가 박힐 자리(조준점)에서 엄폐 반경 + 캡슐 + 여유 밖까지는 민다.
	const float Clear = CoverRadius + Character.GetCapsuleComponent()->GetScaledCapsuleRadius() + 60.f;
	const float Along = FVector::DotProduct(Character.GetActorLocation() - ThrowTarget, Direction);
	const float Distance = FMath::Max(Impact.GuardPushDistance, Clear - Along);
	FknightMonsterKnockback* Push = GuardPushes.FindByPredicate([](const FknightMonsterKnockback& Entry) { return !Entry.IsActive(); });
	if (!Push)
	{
		Push = &GuardPushes.AddDefaulted_GetRef();
	}
	Push->StartDirection(*this, Character, Direction, Distance / Impact.GuardPushTime, Impact.GuardPushTime);
	SetActorTickEnabled(true);
	UE_LOG(LogknightAI, Log, TEXT("%s: guarded by %s, pushed %.0f cm away from the rock."), *GetName(), *Character.GetName(), Distance);
}

bool AknightMonsterCrystal::UpdateRegrow(float DeltaSeconds)
{
	if (RegrowAge < 0.f)
	{
		return false;
	}
	RegrowAge += DeltaSeconds;
	const float ScaleZ = FMath::Max(GetActorScale3D().Z, KINDA_SMALL_NUMBER);
	const float PeekHeight = -RegrowDepth + FMath::Min(RegrowPeek, RegrowDepth);
	if (!bRisen)
	{
		if (RegrowAge < RegrowWarnTime)
		{
			// 꼭대기가 땅을 뚫고 조금 나와 거칠게 떨린다.
			const float Warn = RegrowAge / RegrowWarnTime;
			const float Shake = RegrowShake * 1.5f * Warn;
			const FVector Offset(FMath::Sin(RegrowAge * 83.f) * Shake, FMath::Cos(RegrowAge * 67.f) * Shake,
				FMath::Lerp(-RegrowDepth, PeekHeight, FMath::InterpEaseOut(0.f, 1.f, Warn, 2.f)));
			SetActorLocation(RestLocation + Offset, false, nullptr, ETeleportType::TeleportPhysics);
			FormLine = -Offset.Z / ScaleZ;
			return true;
		}
		StartRise();
	}
	if (!bLanded)
	{
		const float Alpha = RegrowTime > 0.f ? FMath::Clamp((RegrowAge - RegrowWarnTime) / RegrowTime, 0.f, 1.f) : 1.f;
		// 앞 80%: 빠르게 밀고 올라와 제자리보다 RegrowOvershoot 위까지. 뒤 20%: 떨어지듯 내려앉는다(점점 빨라짐).
		constexpr float Peak = 0.8f;
		float Height;
		if (Alpha < Peak)
		{
			Height = PeekHeight + (RegrowOvershoot - PeekHeight) * FMath::InterpEaseOut(0.f, 1.f, Alpha / Peak, 2.5f);
		}
		else
		{
			const float Fall = (Alpha - Peak) / (1.f - Peak);
			Height = RegrowOvershoot * (1.f - Fall * Fall);
		}
		const float Shake = Alpha < 1.f ? RegrowShake * (1.f - 0.6f * Alpha) : 0.f;
		const FVector Jitter(FMath::Sin(RegrowAge * 71.f) * Shake, FMath::Cos(RegrowAge * 53.f) * Shake, Height);
		SetActorLocation(RestLocation + Jitter, false, nullptr, ETeleportType::TeleportPhysics);
		FormLine = -Height / ScaleZ;
		if (Alpha >= 1.f)
		{
			bLanded = true;
			CoolAge = 0.f;
			FormLine = 0.f;
			SetActorLocation(RestLocation, false, nullptr, ETeleportType::TeleportPhysics);
			if (UNiagaraSystem* const Land = RegrowLandEffect ? RegrowLandEffect.Get() : RegrowEffect.Get())
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Land, RestLocation, GetActorRotation(),
					FVector(RegrowLandEffect ? RegrowLandEffectScale : RegrowEffectScale));
			}
		}
		return true;
	}
	CoolAge += DeltaSeconds;
	Form = RegrowCoolTime > 0.f ? FMath::Min(1.f, CoolAge / RegrowCoolTime) : 1.f;
	if (Form >= 1.f)
	{
		RegrowAge = -1.f;
		return false;
	}
	return true;
}

void AknightMonsterCrystal::FinishRegrow()
{
	if (RegrowAge < 0.f)
	{
		return;
	}
	SetActorLocation(RestLocation, false, nullptr, ETeleportType::TeleportPhysics);
	RegrowAge = -1.f;
	Form = 1.f;
	FormLine = 0.f;
	UpdateMaterial();
}

void AknightMonsterCrystal::SetState(EknightCrystalState NewState)
{
	State = NewState;
	if (State == EknightCrystalState::Broken)
	{
		Drain = 0.f;
	}
	SyncMonsterWalls();
	// 오염 색이 차오르고 빠지는 동안, 예고가 차는 동안만 틱한다.
	SetActorTickEnabled(true);
	UpdateHumLoop();
	OnCrystalStateChanged(NewState);
}

void AknightMonsterCrystal::UpdateHumLoop()
{
	if (State == EknightCrystalState::Broken)
	{
		if (HumAudio)
		{
			HumAudio->bAutoDestroy = true;
			HumAudio->FadeOut(0.3f, 0.f);
			HumAudio = nullptr;
		}
	}
	else if (!HumAudio && HumLoopSound)
	{
		HumAudio = UGameplayStatics::SpawnSoundAttached(HumLoopSound, Mesh, NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, HumLoopVolume, 1.f, FMath::FRand() * 4.f);
	}
}

void AknightMonsterCrystal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float TargetContamination = State == EknightCrystalState::Contaminated || State == EknightCrystalState::Priming ? 1.f : 0.f;
	Contamination = FMath::FInterpConstantTo(Contamination, TargetContamination, DeltaSeconds, 1.f / ContaminationFadeTime);
	if (State == EknightCrystalState::Priming)
	{
		Prime = PrimeTime > 0.f ? FMath::Min(1.f, Prime + DeltaSeconds / PrimeTime) : 1.f;
	}
	const bool bThrowing = UpdateThrow(DeltaSeconds) | UpdateFlightFx(DeltaSeconds);
	const bool bRegrowing = UpdateRegrow(DeltaSeconds);
	UpdateMaterial();
	const bool bChunksAlive = UpdateChunks(DeltaSeconds);
	bool bPushing = false;
	for (FknightMonsterKnockback& Push : GuardPushes)
	{
		Push.Tick(DeltaSeconds);
		bPushing |= Push.IsActive();
	}
	if (!bPushing)
	{
		GuardPushes.Reset();
	}
	if (Contamination == TargetContamination && State != EknightCrystalState::Priming && !bThrowing && !bChunksAlive && !bRegrowing && !bPushing)
	{
		SetActorTickEnabled(false);
	}
}

void AknightMonsterCrystal::ClearChunks()
{
	for (UStaticMeshComponent* const Chunk : Chunks)
	{
		if (Chunk)
		{
			Chunk->DestroyComponent();
		}
	}
	Chunks.Reset();
	ChunkPieces.Reset();
	ChunkMaterial = nullptr;
}

void AknightMonsterCrystal::SpawnChunks(const FVector& Center)
{
	ClearChunks();
	if (FractureChunks.IsEmpty())
	{
		return;
	}
	// 조각은 터지는 순간의 바위 재질(오염 균열, 폭발 예고 빛)을 이어받는다. 결정 조각 슬롯은 결정 재질을 그대로 쓴다.
	ChunkInitialContamination = State == EknightCrystalState::Priming ? 1.f : Contamination;
	ChunkInitialPrime = State == EknightCrystalState::Priming ? 1.f : Prime;
	UMaterialInstanceDynamic* const RockMaterial = Materials.IsValidIndex(0) ? Materials[0].Get() : nullptr;
	UMaterialInstanceDynamic* const ShardMaterial = Materials.IsValidIndex(1) ? Materials[1].Get() : nullptr;
	if (RockMaterial)
	{
		ChunkMaterial = UMaterialInstanceDynamic::Create(RockMaterial->Parent, this);
		ChunkMaterial->CopyParameterOverrides(RockMaterial);
		ChunkMaterial->SetScalarParameterValue(ContaminationParameter, ChunkInitialContamination);
		ChunkMaterial->SetScalarParameterValue(PrimeParameter, ChunkInitialPrime);
		// 예고 맥박은 Prime이 차오를 때의 연출이다. 조각은 Prime을 줄여 빛을 끄므로 맥박 없이 곧게 꺼지게 한다.
		ChunkMaterial->SetScalarParameterValue(TEXT("PrimeBeats"), 0.f);
		ChunkMaterial->SetScalarParameterValue(TEXT("Fade"), 1.f);
	}
	const FTransform RockTransform = Mesh->GetComponentTransform();
	const FVector RockScale = RockTransform.GetScale3D();
	const FVector Burst = Center + FVector::UpVector * ChunkCenterHeight * RockScale.Z;
	ChunkPieces.Reserve(FractureChunks.Num());
	// 조각 크기(바운드 반지름) 범위. 큰 조각일수록 느리고 낮게, 천천히 구르게 해서 무게 차이가 보이게 한다.
	float MinRadius = TNumericLimits<float>::Max();
	float MaxRadius = 0.f;
	for (const UStaticMesh* const ChunkMesh : FractureChunks)
	{
		if (ChunkMesh)
		{
			const float Radius = ChunkMesh->GetBounds().SphereRadius;
			MinRadius = FMath::Min(MinRadius, Radius);
			MaxRadius = FMath::Max(MaxRadius, Radius);
		}
	}
	ChunkLandSoundsPlayed = 0;
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	TArray<TPair<UStaticMesh*, float>> SelectedChunks;
	SelectedChunks.Reserve(FractureChunks.Num());
	for (UStaticMesh* const ChunkMesh : FractureChunks)
	{
		if (ChunkMesh)
		{
			const float SizeAlpha = MaxRadius > MinRadius ? (ChunkMesh->GetBounds().SphereRadius - MinRadius) / (MaxRadius - MinRadius) : 0.f;
			SelectedChunks.Emplace(ChunkMesh, SizeAlpha);
		}
	}
	if (EffectsQuality < 3 && SelectedChunks.Num() > 4)
	{
		const float MinSizeAlpha = EffectsQuality == 2 ? 0.12f : (EffectsQuality == 1 ? 0.25f : 0.40f);
		SelectedChunks.Sort([](const TPair<UStaticMesh*, float>& A, const TPair<UStaticMesh*, float>& B)
		{
			return A.Value > B.Value;
		});
		int32 KeepCount = 0;
		for (int32 Index = 0; Index < SelectedChunks.Num(); ++Index)
		{
			if (Index < 4 || SelectedChunks[Index].Value >= MinSizeAlpha)
			{
				KeepCount = Index + 1;
			}
			else
			{
				break;
			}
		}
		SelectedChunks.SetNum(KeepCount);
	}
	for (const TPair<UStaticMesh*, float>& Entry : SelectedChunks)
	{
		UStaticMesh* const ChunkMesh = Entry.Key;
		const float SizeAlpha = Entry.Value;
		UStaticMeshComponent* const Chunk = NewObject<UStaticMeshComponent>(this);
		Chunk->SetMobility(EComponentMobility::Movable);
		Chunk->SetStaticMesh(ChunkMesh);
		Chunk->SetWorldTransform(RockTransform);
		Chunk->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		Chunk->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Chunk->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		// 조각은 서로 맞붙어 있고 충돌은 볼록 껍질이라 이웃과 처음부터 겹친다. 조각끼리 부딪히면 공중에서 엉겨 붙어 떠 있으므로 서로 통과시킨다.
		Chunk->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
		// 속이 찬 조각은 무겁고 빠르게 떨어져 얇은 바닥을 한 프레임에 지나칠 수 있다.
		Chunk->BodyInstance.bUseCCD = true;
		Chunk->SetCanEverAffectNavigation(false);
		Chunk->SetGenerateOverlapEvents(false);
		Chunk->SetReceivesDecals(false);
		if (EffectsQuality <= 1)
		{
			Chunk->SetCastShadow(false);
		}
		Chunk->RegisterComponent();
		const TArray<FStaticMaterial>& Slots = ChunkMesh->GetStaticMaterials();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			UMaterialInterface* const SlotMaterial = Slots[Index].MaterialSlotName == TEXT("Shard")
				? static_cast<UMaterialInterface*>(ShardMaterial) : static_cast<UMaterialInterface*>(ChunkMaterial.Get());
			if (SlotMaterial)
			{
				Chunk->SetMaterial(Index, SlotMaterial);
			}
		}
		Chunk->SetSimulatePhysics(true);
		const FVector Outward = (Chunk->Bounds.Origin - Burst).GetSafeNormal();
		const float Upward = ChunkUpward * FMath::Lerp(1.f, ChunkLargeUpwardScale, SizeAlpha);
		const FVector Direction = (Outward + FVector::UpVector * Upward).GetSafeNormal();
		const float Speed = FMath::FRandRange(ChunkSpeedMin, ChunkSpeedMax) * FMath::Lerp(1.f, ChunkLargeSpeedScale, SizeAlpha);
		Chunk->SetPhysicsLinearVelocity(Direction * Speed);
		// 아무 축으로나 돌면 가벼운 조각처럼 팔랑인다. 바깥으로 넘어가는 축(위 × 바깥)을 중심으로 조금만 흔든다.
		FVector TumbleAxis = FVector::CrossProduct(FVector::UpVector, Outward.GetSafeNormal2D());
		if (TumbleAxis.IsNearlyZero())
		{
			TumbleAxis = FMath::VRand();
		}
		TumbleAxis = (TumbleAxis + FMath::VRand() * 0.45f).GetSafeNormal();
		const float Spin = FMath::FRandRange(ChunkSpin.X, ChunkSpin.Y) * FMath::Lerp(1.f, ChunkLargeSpinScale, SizeAlpha);
		Chunk->SetPhysicsAngularVelocityInDegrees(TumbleAxis * Spin);
		Chunks.Add(Chunk);
		FChunkPiece& Piece = ChunkPieces.AddDefaulted_GetRef();
		Piece.Component = Chunk;
		Piece.SizeAlpha = SizeAlpha;
		Piece.PrevVelocityZ = Direction.Z * Speed;
	}
	ChunkAge = 0.f;
	SetActorTickEnabled(true);
}

void AknightMonsterCrystal::PlayChunkLand(const FChunkPiece& Piece, UStaticMeshComponent* Chunk)
{
	const FVector Ground = Chunk->Bounds.Origin - FVector::UpVector * Chunk->Bounds.BoxExtent.Z;
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (ChunkLandEffect && (EffectsQuality >= 2 || (EffectsQuality == 1 && Piece.SizeAlpha >= 0.45f)))
	{
		const float Scale = FMath::Lerp(ChunkLandEffectScale.X, ChunkLandEffectScale.Y, Piece.SizeAlpha);
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ChunkLandEffect, Ground, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), FVector(Scale));
	}
	if (ChunkLandSound && Piece.SizeAlpha >= ChunkLandSoundMinSize && ChunkLandSoundsPlayed < ChunkLandSoundMax)
	{
		++ChunkLandSoundsPlayed;
		// 큰 조각일수록 낮고 크게.
		UGameplayStatics::PlaySoundAtLocation(this, ChunkLandSound, Ground,
			ChunkLandSoundVolume * FMath::Lerp(0.7f, 1.f, Piece.SizeAlpha), FMath::Lerp(1.1f, 0.85f, Piece.SizeAlpha));
	}
}

bool AknightMonsterCrystal::UpdateChunks(float DeltaSeconds)
{
	if (ChunkPieces.IsEmpty())
	{
		ClearChunks();
		return false;
	}
	ChunkAge += DeltaSeconds;
	if (ChunkMaterial)
	{
		const float PrimeAlpha = ChunkGlowTime > 0.f ? FMath::Max(0.f, 1.f - ChunkAge / ChunkGlowTime) : 0.f;
		const float ContaminationCoolTime = FMath::Max(ChunkGlowTime * 1.5f, 1.2f);
		const float ContaminationAlpha = ContaminationCoolTime > 0.f ? FMath::Max(0.f, 1.f - ChunkAge / ContaminationCoolTime) : 0.f;
		ChunkMaterial->SetScalarParameterValue(PrimeParameter, ChunkInitialPrime * PrimeAlpha);
		ChunkMaterial->SetScalarParameterValue(ContaminationParameter, ChunkInitialContamination * ContaminationAlpha);
	}
	constexpr float MinFlightTime = 0.35f;
	constexpr float MaxFlightTime = 1.2f;
	constexpr float SettleSpeedSq = 100.f * 100.f;
	const float FadeDuration = FMath::Max(ChunkShrinkTime, 0.01f);
	bool bAnyFading = false;
	float MaxRemainingFade = 0.f;
	for (int32 Index = ChunkPieces.Num() - 1; Index >= 0; --Index)
	{
		FChunkPiece& Piece = ChunkPieces[Index];
		UStaticMeshComponent* const Chunk = Piece.Component.Get();
		if (!IsValid(Chunk))
		{
			Chunks.RemoveSingleSwap(Piece.Component);
			ChunkPieces.RemoveAtSwap(Index);
			continue;
		}
		if (!Piece.bImpacted && !Piece.bFading && Chunk->IsSimulatingPhysics())
		{
			const float VelocityZ = Chunk->GetPhysicsLinearVelocity().Z;
			// 빠르게 떨어지던 조각이 갑자기 멈추면(아래로 가던 속도의 60% 이상을 잃으면) 땅에 부딪힌 것이다.
			if (Piece.PrevVelocityZ < -ChunkLandMinFallSpeed && VelocityZ > Piece.PrevVelocityZ * 0.4f)
			{
				Piece.bImpacted = true;
				PlayChunkLand(Piece, Chunk);
			}
			else if (ChunkGravityScale > 1.f)
			{
				// 첫 충돌 전까지만 중력을 더 걸어 떠 있는 시간을 줄인다. 구를 때는 원래 중력이라 바닥에서 튀지 않는다.
				Chunk->AddForce(FVector(0.f, 0.f, GetWorld()->GetGravityZ() * (ChunkGravityScale - 1.f)), NAME_None, true);
			}
			Piece.PrevVelocityZ = VelocityZ;
		}
		if (!Piece.bLanded)
		{
			const bool bSettled = ChunkAge >= MaxFlightTime
				|| (ChunkAge >= MinFlightTime && (!Chunk->IsAnyRigidBodyAwake() || Chunk->GetPhysicsLinearVelocity().SizeSquared() <= SettleSpeedSq));
			if (bSettled)
			{
				Piece.bLanded = true;
				Piece.LandedAge = 0.f;
			}
			MaxRemainingFade = 1.f;
			continue;
		}
		Piece.LandedAge += DeltaSeconds;
		if (Piece.LandedAge < ChunkLifetime)
		{
			MaxRemainingFade = 1.f;
			continue;
		}
		if (!Piece.bFading)
		{
			Piece.bFading = true;
			Chunk->SetSimulatePhysics(false);
			Chunk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Piece.RestLocation = Chunk->GetComponentLocation();
			Piece.SinkDepth = Chunk->Bounds.BoxExtent.Z * 2.f + 10.f;
		}
		const float FadeAlpha = FMath::Clamp((Piece.LandedAge - ChunkLifetime) / FadeDuration, 0.f, 1.f);
		if (FadeAlpha >= 1.f)
		{
			Chunks.RemoveSingleSwap(Chunk);
			Chunk->DestroyComponent();
			ChunkPieces.RemoveAtSwap(Index);
			continue;
		}
		const float Ease = FMath::SmoothStep(0.f, 1.f, FadeAlpha);
		// 조각 피벗이 바위 전체 원점에 있어 스케일을 줄이면 원점으로 끌려간다. 크기는 유지한 채 땅 아래로 스르르 가라앉힌다.
		Chunk->SetWorldLocation(Piece.RestLocation - FVector::UpVector * (Piece.SinkDepth * Ease));
		if (FadeAlpha >= 0.6f)
		{
			Chunk->SetCastShadow(false);
		}
		bAnyFading = true;
		MaxRemainingFade = FMath::Max(MaxRemainingFade, 1.f - Ease);
	}
	if (ChunkMaterial && bAnyFading)
	{
		ChunkMaterial->SetScalarParameterValue(TEXT("Fade"), MaxRemainingFade);
	}
	if (ChunkPieces.IsEmpty())
	{
		ClearChunks();
		if (bThrown && State == EknightCrystalState::Broken)
		{
			SetLifeSpan(0.05f);
		}
		return false;
	}
	return true;
}

void AknightMonsterCrystal::UpdateMaterial()
{
	// Drain brightens the cracks; intact cover needs its crack mask revealed as well.
	const float CrackMask = CollapseBlocksLeft == 1 ? .5f : Contamination;
	const float SurfaceMask = CollapseBlocksLeft > 0 ? FMath::Max(CrackMask, Drain) : CrackMask;
	for (UMaterialInstanceDynamic* const Instance : Materials)
	{
		Instance->SetScalarParameterValue(ContaminationParameter, SurfaceMask);
		Instance->SetScalarParameterValue(PrimeParameter, Prime);
		Instance->SetScalarParameterValue(FormParameter, Form);
		Instance->SetScalarParameterValue(FormLineParameter, FormLine);
		Instance->SetScalarParameterValue(DrainParameter, Drain);
	}
}

void AknightMonsterCrystal::SetDrain(float InDrain)
{
	const float NewDrain = State == EknightCrystalState::Broken ? 0.f : FMath::Clamp(InDrain, 0.f, 1.f);
	if (FMath::IsNearlyEqual(NewDrain, Drain, 1e-3f))
	{
		return;
	}
	Drain = NewDrain;
	// 틱이 꺼져 있어도(오염이 다 찬 뒤) 바로 반영한다.
	for (UMaterialInstanceDynamic* const Instance : Materials)
	{
		Instance->SetScalarParameterValue(DrainParameter, Drain);
	}
}

FVector AknightMonsterCrystal::GetCrackPoint(float Spread) const
{
	const FTransform& Transform = GetActorTransform();
	const FVector Local = bHasCrackOrigin ? CrackOriginLocal : FVector(0.f, 0.f, ContaminationOriginHeight);
	// 균열은 시작점에서 표면을 따라 사방으로 번진다. 시작점 둘레(바깥 법선에 수직인 면)로 흩고, 바닥 아래로는 내려가지 않게 한다.
	const FVector Outward = FVector(Local.X, Local.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Outward);
	const float Angle = FMath::FRandRange(0.f, UE_TWO_PI);
	const float Radius = Spread * FMath::Sqrt(FMath::FRand());
	FVector Point = Local + Side * FMath::Cos(Angle) * Radius + FVector::UpVector * FMath::Sin(Angle) * Radius;
	Point.Z = FMath::Max(Point.Z, 20.f);
	return Transform.TransformPosition(Point);
}

bool AknightMonsterCrystal::IsDetonatingHit(const FGameplayEffectSpec& Spec) const
{
	const UGameplayAbility* const Ability = Spec.GetContext().GetAbility();
	if (!Ability)
	{
		return false;
	}
	return Ability->IsA<UknightGameplayAbility_HeavyAttack>()
		|| (!DetonateAbilityTags.IsEmpty() && Ability->GetAssetTags().HasAny(DetonateAbilityTags));
}

void AknightMonsterCrystal::HandleEffectApplied(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	// 플레이어 근접 타격만 본다(피해 이펙트 컨텍스트에 타격 결과가 있다).
	const FHitResult* const Hit = Spec.GetContext().GetHitResult();
	if (!Hit || State == EknightCrystalState::Priming || State == EknightCrystalState::Broken)
	{
		return;
	}
	const bool bDetonate = State == EknightCrystalState::Contaminated && IsDetonatingHit(Spec);
	if (bDetonate)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: heavy hit by %s, priming."), *GetName(), *GetNameSafe(Spec.GetContext().GetAbility()));
		StartPrime();
		return;
	}
	// 튕겨 냄: 가드 불꽃을 맞은 자리에서.
	FGameplayCueParameters CueParams;
	CueParams.Location = Hit->ImpactPoint;
	CueParams.Normal = Hit->ImpactNormal;
	CueParams.Instigator = Spec.GetContext().GetInstigator();
	AbilitySystem->ExecuteGameplayCue(knightGameplayTags::GameplayCue_Guard, CueParams);
	if (DeflectSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DeflectSound, Hit->ImpactPoint);
	}
	if (State == EknightCrystalState::Contaminated)
	{
		if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			Crystals->ShowHintOnce(EknightCrystalHint::Deflect, DeflectHint, DeflectHintVoice);
		}
	}
}

void AknightMonsterCrystal::Explode()
{
	if (State != EknightCrystalState::Priming)
	{
		return;
	}
	const bool bHitsMonsters = ExplosionCause != EExplosionCause::ContaminationExpired;
	FinishRegrow();
	const FVector Center = GetActorLocation();
	SpawnChunks(Center);
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SyncMonsterWalls();

	if (ExplosionEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ExplosionEffect, Center, GetActorRotation(), FVector(ExplosionEffectScale));
	}
	if (ExplosionSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ExplosionSound, Center);
	}
	if (ExplosionHitParams.DamageEffect)
	{
		TSet<TWeakObjectPtr<AActor>> HitActors;
		const int32 HitCount = UknightCombatLibrary::ApplyAreaMeleeHits(this, Center, FCollisionShape::MakeSphere(ExplosionRadius), ExplosionHitParams, HitActors);
		DrawCrystalAreaDebug(GetWorld(), Center, ExplosionRadius, HitCount, 1.5f);
	}
	if (bHitsMonsters)
	{
		HitMonsters();
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: exploded (radius %.0f). Cause: %s."), *GetName(), ExplosionRadius,
		bHitsMonsters ? TEXT("triggered") : TEXT("contamination expired"));
	if (bThrown)
	{
		FadeCrater();
		// 던진 바위는 복구하지 않는다. 이펙트·피해 처리가 끝난 다음 프레임에 지운다(조각이 있으면 조각이 사라진 뒤).
		SetLifeSpan(Chunks.IsEmpty() ? 0.1f : 1.5f + ChunkLifetime + ChunkShrinkTime + 0.2f);
		return;
	}
	TryScheduleRestore();
}

void AknightMonsterCrystal::HitMonsters()
{
	const FVector Center = GetActorLocation();
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		AknightMonsterCharacterBase* const Monster = *It;
		if (Monster->IsDead())
		{
			continue;
		}
		// 몸이 큰 몬스터는 캡슐이 발 딛는 면적뿐이라 몸(피직스 바디) 표면까지 거리도 본다.
		FVector Closest;
		float Distance = Monster->GetCapsuleComponent()->GetClosestPointOnCollision(Center, Closest);
		const float MeshDistance = Monster->GetMesh()->GetClosestPointOnCollision(Center, Closest);
		if (MeshDistance >= 0.f && (Distance < 0.f || MeshDistance < Distance))
		{
			Distance = MeshDistance;
		}
		if (Distance < 0.f || Distance > GetMonsterExplosionRadius())
		{
			continue;
		}
		const UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
		// 피날레 예약이나 약점 노출 여부와 관계없이 실제 흡수 시전이 방출 전인지 확인한다.
		const bool bAbsorbing = bInstantBreakEnrageOnlyWhenAbsorbing && ASC && Algo::AnyOf(
			ASC->GetActivatableAbilities(), [](const FGameplayAbilitySpec& Spec)
			{
				const auto* Absorb = Cast<UknightGameplayAbility_MonsterCrystalAbsorb>(Spec.GetPrimaryInstance());
				return Absorb && Absorb->IsVulnerableToCrystalExplosion();
			});
		const bool bInstantBreak = !bInstantBreakEnrageOnlyWhenAbsorbing || bAbsorbing;
		const UAnimMontage* const PreviousMontage = Monster->GetCurrentMontage();
		const bool bBroke = bInstantBreak && Monster->BreakEnrage();
		if (!bInstantBreak)
		{
			Monster->ApplyCrystalExplosionPoiseDamage(MonsterPoiseDamageRatio, this);
		}
		Monster->ApplyNearestPartDamage(Center, MonsterPartDamage, this);
		if (ExplosionCause == EExplosionCause::PlayerTriggered)
		{
			Monster->PlayCrystalExplosionFeedback(Center, bBroke, PreviousMontage, this);
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: %s caught in crystal explosion (%.0f cm, absorbing %d, instant rage break %d)."),
			*GetName(), *Monster->GetName(), Distance, bAbsorbing, bBroke);
	}
}

void AknightMonsterCrystal::HandleSourceEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		RestoreAfterAbsorbDelay = 0.f;
		TryScheduleRestore();
	}
}

bool AknightMonsterCrystal::IsSourceEnraged() const
{
	const AknightMonsterCharacterBase* const Monster = Source.Get();
	return Monster && Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
}

void AknightMonsterCrystal::TryScheduleRestore()
{
	if (RestoreDelay <= 0.f || bThrown || bCollapseAbsorbed || CollapseBlocksLeft != INDEX_NONE || State != EknightCrystalState::Broken)
	{
		return;
	}
	const bool bEnraged = IsSourceEnraged();
	const float Delay = bEnraged ? RestoreAfterAbsorbDelay : RestoreDelay;
	if (bEnraged && Delay <= 0.f)
	{
		return;
	}
	const float Remaining = GetWorldTimerManager().GetTimerRemaining(StateTimer);
	if (!bEnraged && Remaining > 0.f && Remaining <= Delay)
	{
		return;
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (State == EknightCrystalState::Broken && (RestoreAfterAbsorbDelay > 0.f || !IsSourceEnraged()))
		{
			Restore();
		}
	}), FMath::Max(Delay, KINDA_SMALL_NUMBER), false);
}

#if !UE_BUILD_SHIPPING
namespace knightCrystalCheats
{
	AknightMonsterCharacterBase* FindMonster(UWorld* World)
	{
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			if (!It->IsDead())
			{
				return *It;
			}
		}
		return nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs Contaminate(TEXT("knight.Crystal.Contaminate"),
		TEXT("Contaminates every normal crystal as if it blocked the first living monster's attack."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			AknightMonsterCharacterBase* const Monster = FindMonster(World);
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				It->Contaminate(Monster);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs Detonate(TEXT("knight.Crystal.Detonate"),
		TEXT("Primes the contaminated crystal nearest to the first living monster (as if hit by a heavy attack). 'absorbing' primes the crystal being absorbed now (highest Drain)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const AknightMonsterCharacterBase* const Monster = FindMonster(World);
			const bool bAbsorbing = !Args.IsEmpty() && Args[0].Equals(TEXT("absorbing"), ESearchCase::IgnoreCase);
			AknightMonsterCrystal* Best = nullptr;
			double BestDistance = TNumericLimits<double>::Max();
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				const double Distance = bAbsorbing ? -It->GetDrain()
					: (Monster ? FVector::DistSquared(It->GetActorLocation(), Monster->GetActorLocation()) : 0.0);
				if (It->GetState() == EknightCrystalState::Contaminated && Distance < BestDistance)
				{
					Best = *It;
					BestDistance = Distance;
				}
			}
			if (Best)
			{
				Best->StartPrime();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs Restore(TEXT("knight.Crystal.Restore"), TEXT("Restores every crystal to normal."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				It->Restore();
			}
		}));
}
#endif
