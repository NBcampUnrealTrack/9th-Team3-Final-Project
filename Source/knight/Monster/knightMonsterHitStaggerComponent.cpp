#include "Monster/knightMonsterHitStaggerComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameplayEffect.h"
#include "Kismet/GameplayStatics.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

UknightMonsterHitStaggerComponent::UknightMonsterHitStaggerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.2f;
}

UAbilitySystemComponent* UknightMonsterHitStaggerComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

void UknightMonsterHitStaggerComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UknightMonsterHitStaggerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// 몬스터가 능력치를 BeginPlay 뒤에 받을 수 있어 틱에서 한 번 묶는다.
	UAbilitySystemComponent* const ASC = GetASC();
	const UknightCoreAttributeSet* const CoreSet = ASC ? ASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	if (CoreSet)
	{
		BoundASC = ASC;
		DamagedHandle = CoreSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		SetComponentTickEnabled(false);
	}
}

void UknightMonsterHitStaggerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		if (const UknightCoreAttributeSet* const CoreSet = ASC->GetSet<UknightCoreAttributeSet>())
		{
			CoreSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	EndStagger();
	Super::EndPlay(EndPlayReason);
}

void UknightMonsterHitStaggerComponent::HandleDamaged(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldValue, float NewValue)
{
	UAbilitySystemComponent* const ASC = BoundASC.Get();
	ACharacter* const Character = Cast<ACharacter>(GetOwner());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	const UWorld* const World = GetWorld();
	if (!ASC || !AnimInstance || !World || NewValue <= 1.f || Magnitude <= 0.f)
	{
		return;
	}
	// 공격 중(슈퍼아머 대신)이나 다른 반응(다운, 탈진, 포효 등) 중에는 경직하지 않는다.
	FGameplayTagContainer Busy;
	Busy.AddTag(knightGameplayTags::State_Monster_Reacting);
	Busy.AddTag(knightGameplayTags::State_HitReact);
	Busy.AddTag(knightGameplayTags::State_Monster_Exhausted);
	Busy.AddTag(knightGameplayTags::State_Dead);
	if (ASC->HasAnyMatchingGameplayTags(Busy))
	{
		return;
	}
	const FGameplayTagContainer AttackTags(knightGameplayTags::Ability_Attack);
	TArray<FGameplayAbilitySpec*> Attacks;
	ASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(AttackTags, Attacks, false);
	for (const FGameplayAbilitySpec* const Attack : Attacks)
	{
		if (Attack && Attack->IsActive())
		{
			return;
		}
	}
	const double Now = World->GetTimeSeconds();
	if (Now < ArmorUntil || Now - LastStaggerTime < MinInterval)
	{
		return;
	}

	// 맞은 자리(무기 판정 충돌 지점)가 있으면 그쪽, 없으면 때린 쪽.
	const FHitResult* const Hit = Spec ? Spec->GetContext().GetHitResult() : nullptr;
	const AActor* const Source = Instigator ? Instigator : Causer;
	if (!Hit && !Source)
	{
		return;
	}
	const FVector From = Hit ? FVector(Hit->ImpactPoint) : Source->GetActorLocation();
	const FVector Local = GetOwner()->GetActorTransform().InverseTransformVectorNoScale((From - GetOwner()->GetActorLocation()).GetSafeNormal2D());
	const TArray<TObjectPtr<UAnimSequence>>& Set = FMath::Abs(Local.X) >= FMath::Abs(Local.Y)
		? (Local.X >= 0.f ? Front : Back) : (Local.Y >= 0.f ? Right : Left);
	if (Set.IsEmpty())
	{
		return;
	}
	UAnimSequence* const Sequence = Set[VariantIndex++ % Set.Num()];
	if (!Sequence)
	{
		return;
	}

	ChainTimes.RemoveAll([Now, this](double Time) { return Now - Time > ChainWindow; });
	ChainTimes.Add(Now);
	if (ChainTimes.Num() >= MaxChain)
	{
		ArmorUntil = Now + ArmorTime;
		ChainTimes.Reset();
	}
	LastStaggerTime = Now;

	const UGameplayAbility* const SourceAbility = Spec ? Spec->GetContext().GetAbility() : nullptr;
	const bool bHeavy = SourceAbility && SourceAbility->GetAssetTags().HasAny(HeavyAttackTags);
	if (!bPlayStaggerAnimation)
	{
		if (StaggerSound)
		{
			UGameplayStatics::SpawnSoundAttached(StaggerSound, AnimInstance->GetSkelMeshComponent(), SoundAttachName);
		}
		if (!bStaggering)
		{
			bStaggering = true;
			ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Reacting);
		}
		World->GetTimerManager().SetTimer(EndTimer, this, &ThisClass::EndStagger, LightDuration, false);
		UE_LOG(LogknightAI, Log, TEXT("%s: hit stagger without animation %.2fs."), *GetOwner()->GetName(), LightDuration);
		return;
	}
	UAnimMontage* const Montage = AnimInstance->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.08f, bHeavy ? 0.2f : LightBlendOut, PlayRate);
	// 슬롯은 몽타주 무게가 1보다 작으면 나머지를 지금 자세로 채운다. 같은 애니메이션을 작게 보이게 한다.
	if (FAnimMontageInstance* const Instance = Montage ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr)
	{
		Instance->SetDesiredWeight(bHeavy ? HeavyWeight : LightWeight);
	}
	LightMontage = bHeavy ? nullptr : Montage;
	World->GetTimerManager().ClearTimer(CutTimer);
	if (!bHeavy && Montage)
	{
		World->GetTimerManager().SetTimer(CutTimer, this, &ThisClass::CutLightStagger, LightDuration, false);
	}
	if (StaggerSound)
	{
		UGameplayStatics::SpawnSoundAttached(StaggerSound, AnimInstance->GetSkelMeshComponent(), SoundAttachName);
	}
	if (!bStaggering)
	{
		bStaggering = true;
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Reacting);
	}
	const float Duration = bHeavy ? FMath::Max(Sequence->GetPlayLength() / PlayRate - RecoverEarly, 0.1f) : LightDuration + LightBlendOut * .5f;
	World->GetTimerManager().SetTimer(EndTimer, this, &ThisClass::EndStagger, Duration, false);
	UE_LOG(LogknightAI, Log, TEXT("%s: hit stagger %s %s %.2fs (local %.2f, %.2f)."), *GetOwner()->GetName(), bHeavy ? TEXT("heavy") : TEXT("light"),
		*Sequence->GetName(), Duration, Local.X, Local.Y);
}

void UknightMonsterHitStaggerComponent::CutLightStagger()
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (UAnimMontage* const Montage = LightMontage.Get(); Montage && AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_Stop(LightBlendOut, Montage);
	}
	LightMontage = nullptr;
}

void UknightMonsterHitStaggerComponent::EndStagger()
{
	if (!bStaggering)
	{
		return;
	}
	bStaggering = false;
	if (UAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Reacting);
	}
	if (const UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EndTimer);
		World->GetTimerManager().ClearTimer(CutTimer);
	}
}
