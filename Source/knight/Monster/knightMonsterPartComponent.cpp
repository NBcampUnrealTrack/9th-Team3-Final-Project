#include "Monster/knightMonsterPartComponent.h"

#include "Combat/knightCombatLibrary.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "GameFramework/PlayerController.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AnimationRuntime.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Interfaces/CombatInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterBreakPiece.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterPartData.h"
#include "Raid/knightRaidGameState.h"
#include "NiagaraFunctionLibrary.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "knight.h"
#include "knightCharacter.h"
#include "knightPerfCounters.h"

UknightMonsterPartComponent::UknightMonsterPartComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UknightMonsterPartComponent::InitializeParts(const UknightMonsterPartData* InPartData, UAbilitySystemComponent* InASC)
{
	UnbindASC();
	BoundASC = InASC;
	PartData = InPartData;
	PartStates.Reset();
	BoneToPart.Reset();
	ComponentTagToPart.Reset();
	if (PartData)
	{
		for (int32 Index = 0; Index < PartData->Parts.Num(); ++Index)
		{
			const FknightMonsterPartDefinition& Definition = PartData->Parts[Index];
			FknightMonsterPartState& State = PartStates.AddDefaulted_GetRef();
			State.PartTag = Definition.PartTag;
			if (InASC && !Definition.ExposedHintVoice.IsNull())
			{
				for (const FGameplayTag Tag : Definition.ExposedTags)
				{
					InASC->RegisterGameplayTagEvent(Tag).AddUObject(this, &ThisClass::HandleExposureChanged, Definition.ExposedHintVoice);
				}
			}
			for (const FName& Bone : Definition.Bones)
			{
				BoneToPart.Add(Bone, Index);
			}
			for (const FName& ComponentTag : Definition.ComponentTags)
			{
				ComponentTagToPart.Add(ComponentTag, Index);
			}
		}
	}

	if (const UknightCoreAttributeSet* const CoreSet = InASC ? InASC->GetSet<UknightCoreAttributeSet>() : nullptr)
	{
		CoreSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	}
	else
	{
		UE_LOG(LogknightCombat, Warning, TEXT("%s: part damage needs an ASC with UknightCoreAttributeSet."), *GetNameSafe(GetOwner()));
	}
}

void UknightMonsterPartComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindASC();
	Super::EndPlay(EndPlayReason);
}

void UknightMonsterPartComponent::UnbindASC()
{
	if (BoundASC.IsValid())
	{
		if (PartData)
		{
			for (const auto& Part : PartData->Parts)
			{
				if (Part.ExposedHintVoice.IsNull()) continue;
				for (const FGameplayTag Tag : Part.ExposedTags)
				{
					BoundASC->RegisterGameplayTagEvent(Tag).RemoveAll(this);
				}
			}
		}
		if (const UknightCoreAttributeSet* const CoreSet = BoundASC->GetSet<UknightCoreAttributeSet>())
		{
			CoreSet->OnDamaged.RemoveAll(this);
		}
	}
	BoundASC.Reset();
}

void UknightMonsterPartComponent::HandleExposureChanged(FGameplayTag Tag, int32 Count, TSoftObjectPtr<USoundBase> Voice)
{
	if (Count > 0)
	{
		if (auto* Raid = GetWorld()->GetGameState<AknightRaidGameState>())
		{
			Raid->AnnounceBossHintOnce(Voice);
		}
	}
}

namespace knightMonsterPartCVars
{
	static float CapsuleHitPartDistance = 100.f;
	static FAutoConsoleVariableRef CVarCapsuleHitPartDistance(TEXT("knight.Combat.CapsuleHitPartDistance"), CapsuleHitPartDistance,
		TEXT("이동 캡슐에만 맞은 타격(본 없음)을, 맞은 지점에서 이 거리(cm) 안의 가장 가까운 몸 바디 부위로 판정한다. 0이면 끔(부위 없음)."),
		ECVF_Cheat);
}

const int32* UknightMonsterPartComponent::FindCapsuleHitPart(const FHitResult& Hit) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (knightMonsterPartCVars::CapsuleHitPartDistance <= 0.f || !Mesh || !Character->GetCapsuleComponent()
		|| Hit.GetComponent() != Character->GetCapsuleComponent())
	{
		return nullptr;
	}
	// 캡슐은 몸 바디와 겹쳐 있지만 모양이 달라서, 칼이 캡슐에만 닿고 바디에는 안 닿는 곳이 있다(몸 옆·배 밑 등).
	// 그 지점 가까이에 부위 바디가 있으면 그 부위로 맞힌다. 멀면(빈 공간) 예전처럼 부위 없이 맞는다.
	FClosestPointOnPhysicsAsset Closest;
	if (!Mesh->GetClosestPointOnPhysicsAsset(Hit.ImpactPoint, Closest, false))
	{
		return nullptr;
	}
	const int32* const Index = Closest.Distance <= knightMonsterPartCVars::CapsuleHitPartDistance ? BoneToPart.Find(Closest.BoneName) : nullptr;
	UE_LOG(LogknightCombat, Verbose, TEXT("%s: capsule hit -> closest body %s %.0f cm away, part %s"), *GetNameSafe(GetOwner()),
		*Closest.BoneName.ToString(), Closest.Distance, Index && PartStates.IsValidIndex(*Index) ? *PartStates[*Index].PartTag.ToString() : TEXT("none"));
	return Index;
}

int32 UknightMonsterPartComponent::FindLockedCapsuleHitPart(const FHitResult& Hit) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	const UWorld* const World = GetWorld();
	if (CapsuleHitLockedPartDistance <= 0.f || !Mesh || !World || !Character->GetCapsuleComponent()
		|| Hit.GetComponent() != Character->GetCapsuleComponent())
	{
		return INDEX_NONE;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* const Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
		const UknightTargetLockComponent* const Lock = Pawn ? Pawn->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
		if (!Lock || Lock->GetLockedTarget() != GetOwner())
		{
			continue;
		}
		const int32 Index = FindPartIndex(Lock->GetLockedPartTag());
		const FknightMonsterPartDefinition* const Definition = GetDefinition(Index);
		// 부서졌거나 드러나지 않은 약점(일어나는 중이 아닌 공명기관)은 평소처럼 가까운 몸 바디로 맞는다.
		if (!Definition || PartStates[Index].bBroken || Definition->LockOnSocket.IsNone() || !Mesh->DoesSocketExist(Definition->LockOnSocket)
			|| (!Definition->ExposedTags.IsEmpty() && !(BoundASC.IsValid() && BoundASC->HasAnyMatchingGameplayTags(Definition->ExposedTags))))
		{
			continue;
		}
		const float Distance = FVector::Dist(Hit.ImpactPoint, Mesh->GetSocketLocation(Definition->LockOnSocket));
		UE_LOG(LogknightCombat, Verbose, TEXT("%s: capsule hit %.0f cm from locked part %s%s"), *GetNameSafe(GetOwner()), Distance,
			*Definition->PartTag.ToString(), Distance <= CapsuleHitLockedPartDistance ? TEXT(" -> that part") : TEXT(" (too far)"));
		if (Distance <= CapsuleHitLockedPartDistance)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool UknightMonsterPartComponent::SnapCapsuleHitToBody(FHitResult& Hit) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh || !Hit.BoneName.IsNone() || !Character->GetCapsuleComponent() || Hit.GetComponent() != Character->GetCapsuleComponent())
	{
		return false;
	}
	FClosestPointOnPhysicsAsset Closest;
	if (!Mesh->GetClosestPointOnPhysicsAsset(Hit.ImpactPoint, Closest, false) || Closest.Distance <= 0.f)
	{
		return false;
	}
	UE_LOG(LogknightCombat, Verbose, TEXT("%s: capsule hit point moved %.0f cm onto body %s."), *GetNameSafe(GetOwner()), Closest.Distance,
		*Closest.BoneName.ToString());
	Hit.ImpactPoint = Closest.ClosestWorldPosition;
	Hit.Location = Closest.ClosestWorldPosition;
	if (!Closest.Normal.IsNearlyZero())
	{
		Hit.ImpactNormal = Closest.Normal;
	}
	return true;
}

void UknightMonsterPartComponent::PlayHitSurfaceEffect(const FHitResult& PartHit, const FHitResult& Hit, bool bWeakpoint) const
{
	if (!PartData || PartData->HitSurfaceEffects.IsEmpty())
	{
		return;
	}
	const FknightMonsterPartDefinition* const Definition = GetDefinition(FindPartIndex(ResolvePart(PartHit)));
	const EknightHitSurface Surface = Definition && Definition->HitSurface != EknightHitSurface::Default
		? Definition->HitSurface : PartData->BodyHitSurface;
	const FknightHitSurfaceEffect* const Entry = PartData->HitSurfaceEffects.FindByPredicate(
		[Surface](const FknightHitSurfaceEffect& Candidate) { return Candidate.Surface == Surface; });
	UE_LOG(LogknightCombat, Verbose, TEXT("%s: hit surface %s (part %s) at %s."), *GetNameSafe(GetOwner()), *UEnum::GetValueAsString(Surface),
		Definition ? *Definition->PartTag.ToString() : TEXT("none"), *Hit.ImpactPoint.ToCompactString());
	if (!Entry || !Entry->Effect)
	{
		return;
	}
	const FVector Normal = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : FVector(Hit.ImpactNormal);
	// 몸집 배율: 이펙트는 캡슐 반지름 140cm 몬스터 기준으로 만들었다. 흑관(350cm)은 2.5배로 키운다.
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const float BodyScale = Capsule ? FMath::Clamp(Capsule->GetScaledCapsuleRadius() / 140.f, 0.6f, 3.f) : 1.f;
	const float Scale = BodyScale * Entry->Scale * (bWeakpoint ? Entry->WeakpointScale : 1.f);
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Entry->Effect, Hit.ImpactPoint, FRotationMatrix::MakeFromZ(Normal).Rotator(),
		FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
}

FGameplayTag UknightMonsterPartComponent::ResolvePart(const FHitResult& Hit) const
{
	const int32* Index = Hit.BoneName.IsNone() ? nullptr : BoneToPart.Find(Hit.BoneName);
	if (!Index && !ComponentTagToPart.IsEmpty())
	{
		if (const UPrimitiveComponent* const Component = Hit.GetComponent())
		{
			for (const FName& ComponentTag : Component->ComponentTags)
			{
				Index = ComponentTagToPart.Find(ComponentTag);
				if (Index)
				{
					break;
				}
			}
		}
	}
	// 락온한 드러난 부위가 가까우면 그 부위가 먼저다(캡슐 속에 묻힌 약점도 맞게).
	const int32 LockedIndex = !Index && Hit.BoneName.IsNone() ? FindLockedCapsuleHitPart(Hit) : INDEX_NONE;
	if (LockedIndex != INDEX_NONE)
	{
		Index = &LockedIndex;
	}
	if (!Index && Hit.BoneName.IsNone())
	{
		Index = FindCapsuleHitPart(Hit);
	}
	if (!Index || !PartStates.IsValidIndex(*Index))
	{
		return FGameplayTag();
	}
	// 드러나지 않은 약점은 덮고 있는 부위로 맞는다. 한 단계만 넘긴다.
	const FknightMonsterPartDefinition* const Definition = GetDefinition(*Index);
	if (Definition && !Definition->ExposedTags.IsEmpty() && !(BoundASC.IsValid() && BoundASC->HasAnyMatchingGameplayTags(Definition->ExposedTags)))
	{
		const int32 CoverIndex = FindPartIndex(Definition->CoveredByPart);
		return PartStates.IsValidIndex(CoverIndex) ? PartStates[CoverIndex].PartTag : FGameplayTag();
	}
	return PartStates[*Index].PartTag;
}

float UknightMonsterPartComponent::GetDamageMultiplier(const FGameplayTag& PartTag) const
{
	const int32 Index = FindPartIndex(PartTag);
	const FknightMonsterPartDefinition* const Definition = GetDefinition(Index);
	if (!Definition)
	{
		return 1.f;
	}
	return PartStates[Index].bBroken ? Definition->BrokenDamageMultiplier : Definition->DamageMultiplier;
}

float UknightMonsterPartComponent::GetPoiseMultiplier(const FGameplayTag& PartTag) const
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(FindPartIndex(PartTag));
	return Definition ? Definition->PoiseMultiplier : 1.f;
}

bool UknightMonsterPartComponent::IsPartBroken(FGameplayTag PartTag) const
{
	const int32 Index = FindPartIndex(PartTag);
	return PartStates.IsValidIndex(Index) && PartStates[Index].bBroken;
}

FText UknightMonsterPartComponent::GetPartDisplayName(FGameplayTag PartTag) const
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(FindPartIndex(PartTag));
	return Definition ? Definition->DisplayName : FText::GetEmpty();
}

void UknightMonsterPartComponent::GetTargetPoints(TArray<FknightTargetPoint>& OutPoints) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkinnedMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	TArray<UPrimitiveComponent*> PartComponents;
	for (int32 Index = 0; Index < PartStates.Num(); ++Index)
	{
		const FknightMonsterPartDefinition* const Definition = GetDefinition(Index);
		if (!Definition)
		{
			continue;
		}
		// 드러나지 않은 약점(흑관 결정 거두기의 목 아래)은 드러난 동안에만 락온 대상이다.
		// bLockOnWhileCovered가 켜진 부위(잔향 공명기관)는 가려져 있어도 락온한다.
		if (!Definition->bLockOnWhileCovered && !Definition->ExposedTags.IsEmpty() && !(BoundASC.IsValid() && BoundASC->HasAnyMatchingGameplayTags(Definition->ExposedTags)))
		{
			continue;
		}
		// 잘려 나간 부위(숨겨진 본이나 컴포넌트)는 더 이상 락온 대상이 아니다.
		if (PartStates[Index].bBroken && (!Definition->HideBoneOnBreak.IsNone() || Definition->bHideComponentsOnBreak))
		{
			continue;
		}

		USceneComponent* PointComponent = nullptr;
		FName PointSocket = NAME_None;
		if (Definition->bLockOnComponent)
		{
			PartComponents.Reset();
			GetPartComponents(Index, PartComponents);
			PointComponent = PartComponents.Num() > 0 ? PartComponents[0] : nullptr;
		}
		else if (!Definition->LockOnSocket.IsNone())
		{
			PointComponent = Mesh;
			PointSocket = Definition->LockOnSocket;
		}
		if (!PointComponent)
		{
			continue;
		}
		FknightTargetPoint& Point = OutPoints.AddDefaulted_GetRef();
		Point.Component = PointComponent;
		Point.SocketName = PointSocket;
		Point.PartTag = Definition->PartTag;
	}
}

bool UknightMonsterPartComponent::GetPartLocation(const FGameplayTag& PartTag, FVector& OutLocation) const
{
	const int32 Index = FindPartIndex(PartTag);
	const FknightMonsterPartDefinition* const Definition = GetDefinition(Index);
	if (!Definition)
	{
		return false;
	}
	TArray<UPrimitiveComponent*> PartComponents;
	GetPartComponents(Index, PartComponents);
	if (PartComponents.Num() > 0)
	{
		OutLocation = PartComponents[0]->GetComponentLocation();
		return true;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkinnedMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (Mesh && Definition->Bones.Num() > 0)
	{
		OutLocation = Mesh->GetSocketLocation(Definition->Bones[0]);
		return true;
	}
	return false;
}

void UknightMonsterPartComponent::ApplyPartDamage(FGameplayTag PartTag, float Damage, AActor* DamageInstigator, float PoiseDamage)
{
	if (const auto* Monster = Cast<AknightMonsterCharacterBase>(GetOwner()); Monster && Monster->IsInFinalUltimate())
	{
		return;
	}
	if (const ICombatInterface* const CombatOwner = Cast<ICombatInterface>(GetOwner()); CombatOwner && CombatOwner->IsDead())
	{
		return;
	}
	const int32 Index = FindPartIndex(PartTag);
	const FknightMonsterPartDefinition* const Definition = GetDefinition(Index);
	if (!Definition || Damage <= 0.f)
	{
		return;
	}
	FknightMonsterPartState& State = PartStates[Index];
	const EknightPartCondition OldCondition = GetCondition(Index);
	State.DamageTaken += Damage;
	OnPartHitNative.Broadcast(State.PartTag, Damage, DamageInstigator, PoiseDamage);
	if (!Definition->bBreakable || State.bBroken)
	{
		return;
	}
	OnPartDamaged.Broadcast(State.PartTag, GetHealthRatio(Index));
	if (State.DamageTaken >= GetBreakDamage(*Definition))
	{
		BreakPart(Index, DamageInstigator);
		return;
	}
	const EknightPartCondition NewCondition = GetCondition(Index);
	if (NewCondition != OldCondition)
	{
		OnPartConditionChanged.Broadcast(State.PartTag, NewCondition);
	}
}

void UknightMonsterPartComponent::HandleDamaged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
	float Magnitude, float OldValue, float NewValue)
{
	const FHitResult* const Hit = EffectSpec ? EffectSpec->GetEffectContext().GetHitResult() : nullptr;
	if (!Hit)
	{
		return;
	}
	const FGameplayTag PartTag = ResolvePart(*Hit);
	if (PartTag.IsValid())
	{
		KNIGHT_PERF_COUNT("Combat.PartHits", 1);
		const UknightCoreAttributeSet* const CoreSet = BoundASC.IsValid() ? BoundASC->GetSet<UknightCoreAttributeSet>() : nullptr;
		const float PartDamage = CoreSet && CoreSet->GetLastHitDamage() > 0.f ? CoreSet->GetLastHitDamage() : Magnitude;
		ApplyPartDamage(PartTag, PartDamage, DamageInstigator, EffectSpec->GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, false, 0.f));
	}
	else
	{
		// 어느 부위에도 속하지 않는 곳에 맞은 타격(주로 이동 캡슐).
		KNIGHT_PERF_COUNT("Combat.UnresolvedPartHits", 1);
		const ACharacter* const Character = Cast<ACharacter>(GetOwner());
		if (NewValue > 0.f && Character && Hit->GetComponent() == Character->GetCapsuleComponent() && Hit->BoneName.IsNone())
		{
			static const FGameplayTag HindLegs = FGameplayTag::RequestGameplayTag(TEXT("Monster.Part.Heukgwan.HindLegs"));
			const AknightCharacter* const Knight = Cast<AknightCharacter>(DamageInstigator);
			if (Knight && FindPartIndex(HindLegs) != INDEX_NONE && !IsPartBroken(HindLegs))
			{
				if (UknightMeleeTraceComponent* const Trace = Knight->FindComponentByClass<UknightMeleeTraceComponent>())
				{
					Trace->RememberUnassignedPartDamage(*Hit, HindLegs, Magnitude);
				}
			}
		}
	}
}

void UknightMonsterPartComponent::BreakPart(int32 PartIndex, AActor* BreakInstigator)
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(PartIndex);
	if (!Definition)
	{
		return;
	}
	PartStates[PartIndex].bBroken = true;
	// 남은 체력을 함께 남겨, 한 판 플레이 로그로 부위가 전투의 어느 시점에 부서지는지(BreakDamage 조정) 본다.
	const UknightCoreAttributeSet* const CoreSet = BoundASC.IsValid() ? BoundASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	const bool bLethalHit = CoreSet && CoreSet->GetHealth() <= 0.f;
	const float HealthRatio = CoreSet && CoreSet->GetMaxHealth() > 0.f ? CoreSet->GetHealth() / CoreSet->GetMaxHealth() : -1.f;
	UE_LOG(LogknightCombat, Log, TEXT("%s: part %s broken by %s (damage %.0f / break %.0f, monster health %.0f%%)."), *GetNameSafe(GetOwner()),
		*Definition->PartTag.ToString(), *GetNameSafe(BreakInstigator), PartStates[PartIndex].DamageTaken, GetBreakDamage(*Definition),
		HealthRatio * 100.f);

	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkinnedMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	FVector BreakLocation = GetOwner()->GetActorLocation();

	TArray<UPrimitiveComponent*> PartComponents;
	GetPartComponents(PartIndex, PartComponents);
	if (PartComponents.Num() > 0)
	{
		BreakLocation = PartComponents[0]->GetComponentLocation();
	}
	if (Definition->bHideComponentsOnBreak)
	{
		for (UPrimitiveComponent* const Component : PartComponents)
		{
			Component->SetVisibility(false, true);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	if (Mesh)
	{
		const FName LocationBone = !Definition->HideBoneOnBreak.IsNone() ? Definition->HideBoneOnBreak
			: (Definition->Bones.Num() > 0 ? Definition->Bones[0] : NAME_None);
		if (!LocationBone.IsNone())
		{
			BreakLocation = Mesh->GetSocketLocation(LocationBone);
		}
		if (!Definition->HideBoneOnBreak.IsNone())
		{
			SpawnBreakPiece(*Definition, Mesh);
			Mesh->HideBoneByName(Definition->HideBoneOnBreak, PBO_Term);
			AttachStumpCap(*Definition, Mesh);
		}
		// 상처는 마지막 일격으로 부서져도 남긴다(사망 후 래그돌에도 보이게).
		ShowWound(*Definition, Mesh);
	}
	if (!bLethalHit)
	{
		if (Definition->BreakSound && !UknightCombatLibrary::IsShowcaseMuted(this))
		{
			UGameplayStatics::PlaySoundAtLocation(this, Definition->BreakSound, BreakLocation);
		}
		if (Definition->BreakVisual && GetNetMode() != NM_DedicatedServer)
		{
			const FRotator Facing = GetOwner() ? FRotator(0.f, GetOwner()->GetActorRotation().Yaw, 0.f) : FRotator::ZeroRotator;
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Definition->BreakVisual, BreakLocation, Facing,
				FVector(Definition->BreakVisualScale), true, true, ENCPoolMethod::AutoRelease);
		}
		UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(GetWorld(), BreakLocation, Definition->BreakScreenShockwave);
	}

	if (UAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		if (!bLethalHit && Definition->BreakEffect)
		{
			ASC->ApplyGameplayEffectToSelf(Definition->BreakEffect->GetDefaultObject<UGameplayEffect>(), 1.f, ASC->MakeEffectContext());
		}
		if (!Definition->GrantedTagsOnBreak.IsEmpty())
		{
			ASC->AddLooseGameplayTags(Definition->GrantedTagsOnBreak);
		}
		if (PartData)
		{
			for (const FknightMonsterPartBreakCombo& Combo : PartData->BreakCombos)
			{
				if (!Combo.RequiredTags.IsEmpty() && ASC->HasAllMatchingGameplayTags(Combo.RequiredTags) && !ASC->HasAllMatchingGameplayTags(Combo.GrantedTags))
				{
					ASC->AddLooseGameplayTags(Combo.GrantedTags);
				}
			}
		}

		if (!bLethalHit)
		{
			FGameplayCueParameters CueParams;
			CueParams.Location = BreakLocation;
			CueParams.Instigator = BreakInstigator;
			CueParams.AggregatedSourceTags.AddTag(Definition->PartTag);
			ASC->ExecuteGameplayCue(knightGameplayTags::GameplayCue_PartBreak, CueParams);

			FGameplayEventData Payload;
			Payload.EventTag = knightGameplayTags::Event_PartBroken;
			Payload.Instigator = BreakInstigator;
			Payload.Target = GetOwner();
			Payload.TargetTags.AddTag(Definition->PartTag);
			ASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		}
	}

	OnPartConditionChanged.Broadcast(Definition->PartTag, EknightPartCondition::Broken);
	OnPartBroken.Broadcast(Definition->PartTag, BreakInstigator);
	OnPartBrokenNative.Broadcast(Definition->PartTag, BreakInstigator, GetOwner());
}

void UknightMonsterPartComponent::ShowWound(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const
{
	if (Definition.WoundMaterialParameter.IsNone() || !Mesh || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const int32 Slot = PartData ? PartData->WoundMaterialIndex : 0;
	if (Slot >= Mesh->GetNumMaterials())
	{
		return;
	}
	// 흑관은 분노 전환 컴포넌트가 이 칸에 다이내믹 머티리얼을 이미 만들어 둔다. 새로 만들면 분노 색 전환이 끊기므로 그대로 쓴다.
	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Slot));
	if (!Material)
	{
		Material = Mesh->CreateDynamicMaterialInstance(Slot);
	}
	if (Material)
	{
		Material->SetScalarParameterValue(Definition.WoundMaterialParameter, 1.f);
	}
}

void UknightMonsterPartComponent::AttachStumpCap(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const
{
	const USkinnedAsset* const Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	AActor* const Owner = GetOwner();
	if ((!Definition.StumpCapMesh && !Definition.StumpEffect) || !Asset || !Owner || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FReferenceSkeleton& RefSkeleton = Asset->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindBoneIndex(Definition.HideBoneOnBreak);
	const int32 ParentIndex = BoneIndex != INDEX_NONE ? RefSkeleton.GetParentIndex(BoneIndex) : INDEX_NONE;
	if (ParentIndex == INDEX_NONE)
	{
		return;
	}

	// 기준 자세에서 단면 자리를 정한 뒤 부모 뼈 기준 상대 위치로 붙인다. 숨긴 뼈는 크기가 0으로 눌리므로 그 뼈가 아니라 부모 뼈에 붙인다.
	const FTransform ParentRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, ParentIndex);
	const FTransform BoneRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex);
	const FVector Outward = (BoneRef.GetLocation() - ParentRef.GetLocation()).GetSafeNormal();
	if (Outward.IsNearlyZero())
	{
		return;
	}
	// 단면 틀: X = 잘려 나간 쪽, Y = 옆, Z = 위.
	const FQuat FrameRotation = FRotationMatrix::MakeFromXZ(Outward, FVector::UpVector).ToQuat();
	const FTransform Frame(FrameRotation, BoneRef.GetLocation() + FrameRotation.RotateVector(Definition.StumpCapOffset));
	const FName ParentBone = RefSkeleton.GetBoneName(ParentIndex);

	if (Definition.StumpCapMesh)
	{
		// 원통(축 Z)을 단면 틀의 X로 눕히고 반지름 50, 높이 100을 원하는 크기로 줄인다.
		const FTransform CapLocal(FRotator(-90.f, 0.f, 0.f), FVector::ZeroVector,
			FVector(Definition.StumpCapRadius.Y / 50.f, Definition.StumpCapRadius.X / 50.f, Definition.StumpCapThickness / 100.f));
		UStaticMeshComponent* const Cap = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Cap->SetStaticMesh(Definition.StumpCapMesh);
		if (Definition.StumpCapMaterial)
		{
			Cap->SetMaterial(0, Definition.StumpCapMaterial);
		}
		Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cap->SetGenerateOverlapEvents(false);
		Cap->SetCastShadow(false);
		Cap->SetupAttachment(Mesh, ParentBone);
		Cap->SetRelativeTransform((CapLocal * Frame).GetRelativeTransform(ParentRef));
		Cap->RegisterComponent();
	}
	if (Definition.StumpEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(Definition.StumpEffect, Mesh, ParentBone,
			Frame.GetRelativeTransform(ParentRef).GetLocation(), Frame.GetRelativeTransform(ParentRef).Rotator(),
			EAttachLocation::KeepRelativeOffset, false);
	}
}

void UknightMonsterPartComponent::SpawnBreakPiece(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const
{
	const USkinnedAsset* const Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	UWorld* const World = GetWorld();
	if (!Definition.BreakPieceMesh || !Asset || !World)
	{
		return;
	}
	const FReferenceSkeleton& RefSkeleton = Asset->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindBoneIndex(Definition.HideBoneOnBreak);
	if (BoneIndex == INDEX_NONE)
	{
		return;
	}

	// 조각은 기준 자세의 메시 축 그대로 잘려 있다(피벗만 관절로 옮김). 기준 자세의 뼈 회전을 되돌린 뒤 지금 뼈 변환을 씌우면
	// 숨겨지는 원래 부위와 같은 자리, 같은 자세, 같은 크기(메시 배율)가 된다.
	const FQuat RefRotation = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex).GetRotation();
	const FTransform BoneTransform = Mesh->GetSocketTransform(Definition.HideBoneOnBreak, RTS_World);
	const FTransform SpawnTransform = FTransform(RefRotation.Inverse()) * BoneTransform;

	FActorSpawnParameters Params;
	Params.Owner = GetOwner();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UClass* const PieceClass = Definition.BreakPieceClass ? Definition.BreakPieceClass.Get() : AknightMonsterBreakPiece::StaticClass();
	if (AknightMonsterBreakPiece* const Piece = World->SpawnActor<AknightMonsterBreakPiece>(PieceClass, SpawnTransform, Params))
	{
		Piece->Launch(Definition.BreakPieceMesh, GetOwner()->GetVelocity(), BoneTransform.GetLocation() - GetOwner()->GetActorLocation(),
			Definition.BreakPieceLandSound);
	}
}

float UknightMonsterPartComponent::GetPartHealthRatio(FGameplayTag PartTag) const
{
	return GetHealthRatio(FindPartIndex(PartTag));
}

EknightPartCondition UknightMonsterPartComponent::GetPartCondition(FGameplayTag PartTag) const
{
	return GetCondition(FindPartIndex(PartTag));
}

float UknightMonsterPartComponent::GetHealthRatio(int32 PartIndex) const
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(PartIndex);
	if (!Definition || !Definition->bBreakable)
	{
		return 1.f;
	}
	const float BreakDamage = GetBreakDamage(*Definition);
	if (PartStates[PartIndex].bBroken || BreakDamage <= 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp(1.f - PartStates[PartIndex].DamageTaken / BreakDamage, 0.f, 1.f);
}

float UknightMonsterPartComponent::GetBreakDamage(const FknightMonsterPartDefinition& Definition) const
{
	// 어려움 의뢰는 보스 체력만 1.5배라 부위가 보통과 같은 피해에 부서져 너무 일찍 잘렸다. 부위 체력도 같은 배율을 따른다.
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	return Definition.BreakDamage * (Monster ? Monster->GetQuestDifficultyMultiplier() : 1.f);
}

EknightPartCondition UknightMonsterPartComponent::GetCondition(int32 PartIndex) const
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(PartIndex);
	if (!Definition || !Definition->bBreakable)
	{
		return EknightPartCondition::Unbreakable;
	}
	if (PartStates[PartIndex].bBroken)
	{
		return EknightPartCondition::Broken;
	}
	return GetHealthRatio(PartIndex) <= Definition->CriticalRatio ? EknightPartCondition::Critical : EknightPartCondition::Normal;
}

int32 UknightMonsterPartComponent::FindPartIndex(const FGameplayTag& PartTag) const
{
	if (!PartTag.IsValid())
	{
		return INDEX_NONE;
	}
	return PartStates.IndexOfByPredicate([&PartTag](const FknightMonsterPartState& State) { return State.PartTag == PartTag; });
}

const FknightMonsterPartDefinition* UknightMonsterPartComponent::GetDefinition(int32 PartIndex) const
{
	return PartData && PartData->Parts.IsValidIndex(PartIndex) && PartStates.IsValidIndex(PartIndex) ? &PartData->Parts[PartIndex] : nullptr;
}

void UknightMonsterPartComponent::GetPartComponents(int32 PartIndex, TArray<UPrimitiveComponent*>& OutComponents) const
{
	const FknightMonsterPartDefinition* const Definition = GetDefinition(PartIndex);
	if (!Definition || Definition->ComponentTags.IsEmpty() || !GetOwner())
	{
		return;
	}
	TArray<UPrimitiveComponent*> Components;
	GetOwner()->GetComponents<UPrimitiveComponent>(Components);
	for (UPrimitiveComponent* const Component : Components)
	{
		for (const FName& ComponentTag : Definition->ComponentTags)
		{
			if (Component->ComponentHasTag(ComponentTag))
			{
				OutComponents.Add(Component);
				break;
			}
		}
	}
}
