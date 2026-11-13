#include "Monster/knightMonsterCrystal.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "System/knightGameplayTags.h"
#include "System/knightTeams.h"
#include "TimerManager.h"
#include "knight.h"

AknightMonsterCrystal::AknightMonsterCrystal()
{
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
	// 몬스터는 정적 내비메시로 쫓아온다. 결정 때문에 길이 끊기면 안 된다(몬스터 캡슐은 결정을 통과한다).
	Mesh->SetCanEverAffectNavigation(false);
	// 궁극기 안개처럼 바닥에 까는 데칼이 바위 표면에 칠해지지 않게 한다.
	Mesh->SetReceivesDecals(false);
	Mesh->SetMobility(EComponentMobility::Movable);

	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));

	DetonateAbilityTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Ability.Attack.Heavy"), false));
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
	return State != EknightCrystalState::Broken;
}

void AknightMonsterCrystal::BeginPlay()
{
	Super::BeginPlay();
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

	UWorld* const World = GetWorld();
	if (UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
	{
		Crystals->Register(this);
	}
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		IgnoreMonsterCapsule(*It);
	}
	ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::IgnoreMonsterCapsule));
}

void AknightMonsterCrystal::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		World->GetTimerManager().ClearTimer(StateTimer);
		World->GetTimerManager().ClearTimer(SeedLifeTimer);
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

void AknightMonsterCrystal::IgnoreMonsterCapsule(AActor* Actor)
{
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Actor))
	{
		Monster->GetCapsuleComponent()->IgnoreActorWhenMoving(this, true);
	}
}

void AknightMonsterCrystal::Contaminate(AknightMonsterCharacterBase* InSource)
{
	// 이미 오염된 결정은 오염 시간만 처음부터 다시 센다(결정 거두기가 남은 결정을 모두 오염시킬 때).
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated)
	{
		return;
	}
	const bool bNewlyContaminated = State == EknightCrystalState::Normal;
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
	if (bNewlyContaminated)
	{
		// 오염시킨 몬스터를 향한 면에서 번지기 시작한다. 몬스터가 없으면(치트 등) 정면에서.
		const FVector Center = GetActorLocation();
		const FVector Toward = InSource ? (InSource->GetActorLocation() - Center).GetSafeNormal2D() : GetActorForwardVector();
		const FVector Surface = Center + Toward * Mesh->Bounds.BoxExtent.Size2D() * 0.6 + FVector::UpVector * ContaminationOriginHeight;
		const FVector LocalOrigin = GetActorTransform().InverseTransformPosition(Surface);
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
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (State == EknightCrystalState::Contaminated)
		{
			SetState(EknightCrystalState::Normal);
		}
	}), ContaminatedTime, false);
	if (bNewlyContaminated)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: contaminated by %s."), *GetName(), *GetNameSafe(InSource));
	}
}

void AknightMonsterCrystal::StartPrime()
{
	if (State != EknightCrystalState::Contaminated)
	{
		return;
	}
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

void AknightMonsterCrystal::InitSeed(float GrowTime, float Lifetime)
{
	bSeed = true;
	SeedGrowTime = FMath::Max(GrowTime, 0.05f);
	SeedGrowth = 0.f;
	FullScale = GetActorScale3D();
	SetActorScale3D(FullScale * 0.05f);
	SetActorTickEnabled(true);
	GetWorldTimerManager().SetTimer(SeedLifeTimer, this, &ThisClass::ExpireSeed, FMath::Max(Lifetime, 0.1f), false);
}

void AknightMonsterCrystal::ExpireSeed()
{
	// 폭발 예고 중이면 그대로 터지고 사라진다(Explode).
	if (State != EknightCrystalState::Priming)
	{
		Destroy();
	}
}

bool AknightMonsterCrystal::Absorb()
{
	if (State != EknightCrystalState::Normal && State != EknightCrystalState::Contaminated)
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
	UE_LOG(LogknightAI, Log, TEXT("%s: absorbed."), *GetName());
	if (bSeed)
	{
		SetLifeSpan(0.1f);
		return true;
	}
	TryScheduleRestore();
	return true;
}

void AknightMonsterCrystal::Restore()
{
	if (bSeed)
	{
		Destroy();
		return;
	}
	GetWorldTimerManager().ClearTimer(StateTimer);
	// 터져서 안 보이던 바위만 솟아오른다. 서 있던 바위(디버그 복구)는 상태만 되돌린다.
	const bool bAnimate = State == EknightCrystalState::Broken && RegrowWarnTime + RegrowTime > 0.f && Mesh->GetStaticMesh();
	FinishRegrow();
	Prime = 0.f;
	if (!bAnimate)
	{
		Mesh->SetVisibility(true, true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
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
	PushPlayersAway();
	SetState(EknightCrystalState::Normal);
}

void AknightMonsterCrystal::PushPlayersAway()
{
	// 몬스터 캡슐은 바위를 통과하므로 플레이어만 민다. 캡슐이 바위 반경에 걸치면 바깥으로 띄워 보낸다.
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
	if (SeedGrowth < 1.f)
	{
		SeedGrowth = FMath::Min(1.f, SeedGrowth + DeltaSeconds / SeedGrowTime);
		SetActorScale3D(FullScale * FMath::Lerp(0.05f, 1.f, FMath::InterpEaseOut(0.f, 1.f, SeedGrowth, 2.f)));
	}
	const bool bRegrowing = UpdateRegrow(DeltaSeconds);
	UpdateMaterial();
	const bool bChunksAlive = UpdateChunks(DeltaSeconds);
	if (Contamination == TargetContamination && State != EknightCrystalState::Priming && SeedGrowth >= 1.f && !bChunksAlive && !bRegrowing)
	{
		SetActorTickEnabled(false);
	}
}

void AknightMonsterCrystal::SpawnChunks(const FVector& Center)
{
	if (FractureChunks.IsEmpty())
	{
		return;
	}
	// 조각은 터지는 순간의 바위 재질(오염 균열, 폭발 예고 빛)을 이어받는다. 결정 조각 슬롯은 결정 재질을 그대로 쓴다.
	UMaterialInstanceDynamic* const RockMaterial = Materials.IsValidIndex(0) ? Materials[0].Get() : nullptr;
	UMaterialInstanceDynamic* const ShardMaterial = Materials.IsValidIndex(1) ? Materials[1].Get() : nullptr;
	if (RockMaterial)
	{
		ChunkMaterial = UMaterialInstanceDynamic::Create(RockMaterial->Parent, this);
		ChunkMaterial->CopyParameterOverrides(RockMaterial);
		ChunkMaterial->SetScalarParameterValue(ContaminationParameter, 1.f);
		ChunkMaterial->SetScalarParameterValue(PrimeParameter, 1.f);
		// 예고 맥박은 Prime이 차오를 때의 연출이다. 조각은 Prime을 줄여 빛을 끄므로 맥박 없이 곧게 꺼지게 한다.
		ChunkMaterial->SetScalarParameterValue(TEXT("PrimeBeats"), 0.f);
	}
	const FTransform RockTransform = Mesh->GetComponentTransform();
	ChunkScale = RockTransform.GetScale3D();
	const FVector Burst = Center + FVector::UpVector * ChunkCenterHeight * ChunkScale.Z;
	for (UStaticMesh* const ChunkMesh : FractureChunks)
	{
		if (!ChunkMesh)
		{
			continue;
		}
		UStaticMeshComponent* const Chunk = NewObject<UStaticMeshComponent>(this);
		Chunk->SetMobility(EComponentMobility::Movable);
		Chunk->SetStaticMesh(ChunkMesh);
		Chunk->SetWorldTransform(RockTransform);
		Chunk->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		Chunk->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Chunk->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Chunk->SetCanEverAffectNavigation(false);
		Chunk->SetGenerateOverlapEvents(false);
		Chunk->SetReceivesDecals(false);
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
		const FVector Direction = ((Chunk->Bounds.Origin - Burst).GetSafeNormal() + FVector::UpVector * ChunkUpward).GetSafeNormal();
		Chunk->SetPhysicsLinearVelocity(Direction * FMath::FRandRange(ChunkSpeedMin, ChunkSpeedMax));
		Chunk->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(90.f, 400.f));
		Chunks.Add(Chunk);
	}
	ChunkAge = 0.f;
	SetActorTickEnabled(true);
}

bool AknightMonsterCrystal::UpdateChunks(float DeltaSeconds)
{
	if (Chunks.IsEmpty())
	{
		return false;
	}
	ChunkAge += DeltaSeconds;
	if (ChunkMaterial)
	{
		ChunkMaterial->SetScalarParameterValue(PrimeParameter, ChunkGlowTime > 0.f ? FMath::Max(0.f, 1.f - ChunkAge / ChunkGlowTime) : 0.f);
	}
	const float Shrink = FMath::Clamp((ChunkAge - ChunkLifetime) / ChunkShrinkTime, 0.f, 1.f);
	if (Shrink >= 1.f)
	{
		for (UStaticMeshComponent* const Chunk : Chunks)
		{
			if (Chunk)
			{
				Chunk->DestroyComponent();
			}
		}
		Chunks.Reset();
		ChunkMaterial = nullptr;
		return false;
	}
	if (Shrink > 0.f)
	{
		for (UStaticMeshComponent* const Chunk : Chunks)
		{
			if (Chunk)
			{
				Chunk->SetWorldScale3D(ChunkScale * FMath::Max(0.01f, 1.f - Shrink));
			}
		}
	}
	return true;
}

void AknightMonsterCrystal::UpdateMaterial()
{
	for (UMaterialInstanceDynamic* const Instance : Materials)
	{
		Instance->SetScalarParameterValue(ContaminationParameter, Contamination);
		Instance->SetScalarParameterValue(PrimeParameter, Prime);
		Instance->SetScalarParameterValue(FormParameter, Form);
		Instance->SetScalarParameterValue(FormLineParameter, FormLine);
	}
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
			Crystals->ShowHintOnce(DeflectHint);
		}
	}
}

void AknightMonsterCrystal::Explode()
{
	if (State != EknightCrystalState::Priming)
	{
		return;
	}
	FinishRegrow();
	const FVector Center = GetActorLocation();
	SpawnChunks(Center);
	SetState(EknightCrystalState::Broken);
	Prime = 0.f;
	Contamination = 0.f;
	UpdateMaterial();
	Mesh->SetVisibility(false, true);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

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
		UknightCombatLibrary::ApplyAreaMeleeHits(this, Center, FCollisionShape::MakeSphere(ExplosionRadius), ExplosionHitParams, HitActors);
	}
	HitMonsters();
	UE_LOG(LogknightAI, Log, TEXT("%s: exploded (radius %.0f)."), *GetName(), ExplosionRadius);
	if (bSeed)
	{
		// 씨앗은 복구하지 않는다. 이펙트·피해 처리가 끝난 다음 프레임에 지운다(조각이 있으면 조각이 사라진 뒤).
		SetLifeSpan(Chunks.IsEmpty() ? 0.1f : ChunkLifetime + ChunkShrinkTime + 0.1f);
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
		if (Distance < 0.f || Distance > ExplosionRadius)
		{
			continue;
		}
		const bool bBroke = Monster->BreakEnrage();
		Monster->ApplyNearestPartDamage(Center, MonsterPartDamage, this);
		UE_LOG(LogknightAI, Log, TEXT("%s: %s caught in crystal explosion (%.0f cm, rage broken %d)."), *GetName(), *Monster->GetName(), Distance, bBroke);
	}
}

void AknightMonsterCrystal::HandleSourceEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		TryScheduleRestore();
	}
}

void AknightMonsterCrystal::TryScheduleRestore()
{
	if (State != EknightCrystalState::Broken)
	{
		return;
	}
	const AknightMonsterCharacterBase* const Monster = Source.Get();
	if (Monster && Monster->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		return;
	}
	GetWorldTimerManager().SetTimer(StateTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		// 기다리는 사이 다시 분노했으면 그 분노가 끝날 때까지 미룬다.
		const AknightMonsterCharacterBase* const Current = Source.Get();
		if (State == EknightCrystalState::Broken
			&& !(Current && Current->GetAbilitySystemComponent()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)))
		{
			Restore();
		}
	}), FMath::Max(RestoreDelay, KINDA_SMALL_NUMBER), false);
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
		TEXT("Primes the contaminated crystal nearest to the first living monster (as if hit by a heavy attack)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			const AknightMonsterCharacterBase* const Monster = FindMonster(World);
			AknightMonsterCrystal* Best = nullptr;
			double BestDistance = TNumericLimits<double>::Max();
			for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
			{
				const double Distance = Monster ? FVector::DistSquared(It->GetActorLocation(), Monster->GetActorLocation()) : 0.0;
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
