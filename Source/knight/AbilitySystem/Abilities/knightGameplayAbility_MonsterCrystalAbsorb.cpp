#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterCrystalAbsorb.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_TrueDamage.h"
#include "Combat/knightCombatTypes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterPartComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "knightCrystalAbsorb"

UknightGameplayAbility_MonsterCrystalAbsorb::UknightGameplayAbility_MonsterCrystalAbsorb(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	BlastDamageEffect = UknightGameplayEffect_TrueDamage::StaticClass();
	// 분노 마무리로만 나온다. AI가 직접 고르지 않는다.
	Selection.bOnlyAsFollowUp = true;
	// 결정을 거두는 동안 플레이어를 쫓거나 돌지 않는다.
	bHoldPosition = true;
	Selection.MaxRange = 99999.f;
	Selection.MaxAngle = 180.f;
	// 제자리에서 시전한다.
	bAutoFaceTarget = false;
	WeakPointHint = LOCTEXT("WeakPointHint", "흑관이 결정을 거두고 있습니다. 목 아래 드러난 약점을 공격하거나, 오염된 결정을 먼저 부수십시오.");
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	Tethered.Reset();
	TetherComponents.Reset();
	Absorbed.Reset();
	Lost.Reset();
	BrokenAtStart = 0;
	WeakPointDamage = 0.f;
	bCharging = false;
	bReleased = false;
	bBlasted = false;
	bWeakPointBroken = false;

	if (Montage)
	{
		UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
		MontageTask->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageEnded);
		MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageEnded);
		MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageEnded);
		MontageTask->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageEnded);
		MontageTask->ReadyForActivation();
	}

	// 결정 폭발·그로기로 분노가 풀리면 시전도 끊긴다.
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		EnragedHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleEnragedChanged);
	}

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.SetTimer(TetherTimer, FTimerDelegate::CreateUObject(this, &ThisClass::Tether), FMath::Max(TetherTime, KINDA_SMALL_NUMBER), false);
	const float ChargeStart = FMath::Max(GetSectionStartTime(LoopSection), TetherTime + 0.05f);
	Timers.SetTimer(ChargeTimer, FTimerDelegate::CreateUObject(this, &ThisClass::StartCharge), ChargeStart, false);
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb started (charge at %.2f s for %.1f s)."), *GetNameSafe(GetAvatarActorFromActorInfo()), ChargeStart, ChargeTime);
}

float UknightGameplayAbility_MonsterCrystalAbsorb::GetSectionStartTime(FName Section) const
{
	if (!Montage)
	{
		return 0.f;
	}
	const int32 Index = Montage->GetSectionIndex(Section);
	if (Index == INDEX_NONE)
	{
		return 0.f;
	}
	const float Rate = FMath::Max(Montage->RateScale, KINDA_SMALL_NUMBER);
	return Montage->GetAnimCompositeSection(Index).GetTime() / Rate;
}

void UknightGameplayAbility_MonsterCrystalAbsorb::Tether()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>();
	if (!Monster || !Crystals)
	{
		return;
	}
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Crystals->GetCrystals())
	{
		AknightMonsterCrystal* const Crystal = Weak.Get();
		if (!Crystal)
		{
			continue;
		}
		if (Crystal->GetState() == EknightCrystalState::Broken)
		{
			++BrokenAtStart;
			continue;
		}
		// 남은 결정을 모두 오염시켜, 거둬 가기 전에 강공격으로 터뜨릴 수 있게 한다.
		Crystal->Contaminate(Monster);
		Tethered.Add(Crystal);
		UNiagaraComponent* const Beam = TetherEffect
			? UNiagaraFunctionLibrary::SpawnSystemAttached(TetherEffect, Crystal->GetRootComponent(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false)
			: nullptr;
		TetherComponents.Add(Beam);
	}
	if (TetherEffect && !Tethered.IsEmpty())
	{
		UpdateTethers();
		GetWorld()->GetTimerManager().SetTimer(TetherTickTimer, FTimerDelegate::CreateUObject(this, &ThisClass::UpdateTethers), 0.05f, true);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb tethered %d crystals (%d already broken)."), *Monster->GetName(), Tethered.Num(), BrokenAtStart);
}

void UknightGameplayAbility_MonsterCrystalAbsorb::UpdateTethers()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		return;
	}
	const USkeletalMeshComponent* const Mesh = Character->GetMesh();
	const FVector End = Mesh && Mesh->DoesSocketExist(TetherSocket) ? Mesh->GetSocketLocation(TetherSocket) : Character->GetActorLocation();
	for (int32 Index = 0; Index < Tethered.Num(); ++Index)
	{
		const AknightMonsterCrystal* const Crystal = Tethered[Index].Get();
		UNiagaraComponent* const Beam = TetherComponents.IsValidIndex(Index) ? TetherComponents[Index].Get() : nullptr;
		if (!Beam)
		{
			continue;
		}
		if (!Crystal || Crystal->GetState() == EknightCrystalState::Broken)
		{
			ClearTether(Index);
			continue;
		}
		Beam->SetVariableVec3(TetherEndParameter, End);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ClearTether(int32 Index)
{
	if (TetherComponents.IsValidIndex(Index))
	{
		if (UNiagaraComponent* const Beam = TetherComponents[Index].Get())
		{
			Beam->DestroyComponent();
		}
		TetherComponents[Index].Reset();
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::StartCharge()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Character);
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!Monster || !ASC)
	{
		return;
	}
	bCharging = true;
	ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing);
	if (UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
	{
		PartHitHandle = Parts->OnPartHitNative.AddUObject(this, &ThisClass::HandlePartHit);
	}
	if (WeakPointEffect)
	{
		WeakPointComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(WeakPointEffect, Character->GetMesh(), WeakPointSocket, FVector::ZeroVector,
			FRotator::ZeroRotator, FVector(WeakPointEffectScale), EAttachLocation::SnapToTarget, false, ENCPoolMethod::None);
	}
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
	{
		Crystals->ShowHintOnce(WeakPointHint);
	}

	// 이어진 결정을 충전 시간 동안 고르게 나눠 거둔다. 마지막 결정은 충전이 끝나기 조금 전에.
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!Tethered.IsEmpty())
	{
		const float Interval = ChargeTime / (Tethered.Num() + 1);
		Timers.SetTimer(AbsorbTimer, FTimerDelegate::CreateUObject(this, &ThisClass::AbsorbNext), Interval, true);
	}
	Timers.SetTimer(ReleaseTimer, FTimerDelegate::CreateUObject(this, &ThisClass::StartRelease), ChargeTime, false);
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb charging, weak point %s exposed."), *Monster->GetName(), *WeakPointPart.ToString());
}

void UknightGameplayAbility_MonsterCrystalAbsorb::MarkLostCrystals()
{
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Tethered)
	{
		const AknightMonsterCrystal* const Crystal = Weak.Get();
		// 씨앗은 터지면 바로 사라진다.
		if (!Absorbed.Contains(Weak) && (!Crystal || Crystal->GetState() == EknightCrystalState::Broken || Crystal->GetState() == EknightCrystalState::Priming))
		{
			Lost.Add(Weak);
		}
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::AbsorbNext()
{
	MarkLostCrystals();
	for (int32 Index = 0; Index < Tethered.Num(); ++Index)
	{
		AknightMonsterCrystal* const Crystal = Tethered[Index].Get();
		if (!Crystal || Absorbed.Contains(Crystal) || Lost.Contains(Crystal))
		{
			continue;
		}
		const FVector Location = Crystal->GetActorLocation();
		if (!Crystal->Absorb())
		{
			continue;
		}
		Absorbed.Add(Crystal);
		ClearTether(Index);
		if (AbsorbEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), AbsorbEffect, Location, FRotator::ZeroRotator, FVector(AbsorbEffectScale));
		}
		if (AbsorbSound)
		{
			UGameplayStatics::PlaySoundAtLocation(GetWorld(), AbsorbSound, Location);
		}
		return;
	}
	GetWorld()->GetTimerManager().ClearTimer(AbsorbTimer);
}

void UknightGameplayAbility_MonsterCrystalAbsorb::StartRelease()
{
	if (bReleased)
	{
		return;
	}
	bReleased = true;
	bCharging = false;
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(AbsorbTimer);
	// 충전이 끝날 때까지 서 있는 결정은 모두 거둔다.
	int32 Remaining = 0;
	do
	{
		Remaining = Absorbed.Num();
		AbsorbNext();
	}
	while (Absorbed.Num() > Remaining);

	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing);
	}
	if (UNiagaraComponent* const WeakFX = WeakPointComponent.Get())
	{
		WeakFX->Deactivate();
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && Montage && Anim->Montage_IsPlaying(Montage))
	{
		Anim->Montage_JumpToSection(EndSection, Montage);
	}
	StartAttackWarning(BlastDelay);
	Timers.SetTimer(BlastTimer, FTimerDelegate::CreateUObject(this, &ThisClass::Blast), FMath::Max(BlastDelay, KINDA_SMALL_NUMBER), false);
}

int32 UknightGameplayAbility_MonsterCrystalAbsorb::CountBrokenCrystals() const
{
	return BrokenAtStart + Lost.Num();
}

void UknightGameplayAbility_MonsterCrystalAbsorb::Blast()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UAbilitySystemComponent* const SourceASC = GetAbilitySystemComponentFromActorInfo();
	if (!Avatar || !SourceASC || bBlasted)
	{
		return;
	}
	bBlasted = true;
	MarkLostCrystals();
	const int32 Broken = CountBrokenCrystals();
	const float Power = FMath::Max(MinPower, 1.f - PowerLossPerBrokenCrystal * Broken);

	const ACharacter* const Character = Cast<ACharacter>(Avatar);
	const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const FVector Ground = Capsule ? Capsule->GetComponentLocation() - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight()) : Avatar->GetActorLocation();
	if (BlastEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), BlastEffect, Ground, Avatar->GetActorRotation(), FVector(BlastEffectScale));
	}
	if (BlastSound)
	{
		UGameplayStatics::PlaySound2D(GetWorld(), BlastSound);
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* const Pawn = It->IsValid() ? (*It)->GetPawn() : nullptr;
		UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		const UknightCoreAttributeSet* const TargetCore = TargetASC ? TargetASC->GetSet<UknightCoreAttributeSet>() : nullptr;
		if (!TargetCore || !BlastDamageEffect || TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
		{
			continue;
		}
		const float Damage = TargetCore->GetMaxHealth() * BlastMaxHealthRatio * Power;
		FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
		Context.AddInstigator(Avatar, Avatar);
		Context.SetAbility(this);
		const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(BlastDamageEffect, 1.f, Context);
		if (!Spec.IsValid())
		{
			continue;
		}
		Spec.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, Damage);
		SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data, TargetASC);
		if (bBlastKnockdown && !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
		{
			FGameplayEventData Payload;
			Payload.EventTag = knightCombat::Event_KnockedDown;
			Payload.Instigator = Avatar;
			Payload.Target = Pawn;
			TargetASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb blast hit %s for %.0f of max health %.0f (power %.0f%%, %d crystals broken)."),
			*Avatar->GetName(), *Pawn->GetName(), Damage, TargetCore->GetMaxHealth(), Power * 100.f, Broken);
	}
	if (!Montage)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::HandlePartHit(FGameplayTag PartTag, float Damage, AActor* DamageInstigator)
{
	if (!bCharging || bWeakPointBroken || PartTag != WeakPointPart)
	{
		return;
	}
	WeakPointDamage += Damage;
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb weak point hit %.0f (%.0f / %.0f)."), *GetNameSafe(GetAvatarActorFromActorInfo()), Damage,
		WeakPointDamage, WeakPointBreakDamage);
	if (WeakPointDamage >= WeakPointBreakDamage)
	{
		bWeakPointBroken = true;
		// 피해 처리(어트리뷰트 콜백) 안에서 불린다. 효과를 거는 취소·탈진은 다음 틱에.
		GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &ThisClass::CancelByWeakPoint));
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::CancelByWeakPoint()
{
	if (!IsActive())
	{
		return;
	}
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb canceled by weak point."), *GetNameSafe(Monster));
	if (Monster && CancelSound)
	{
		UGameplayStatics::PlaySoundAtLocation(GetWorld(), CancelSound, Monster->GetActorLocation());
	}
	EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
	if (!Monster)
	{
		return;
	}
	// 분노 중이면 분노가 풀리며 탈진한다. 분노가 아니면(디버그로 직접 쓴 경우) 탈진만.
	if (!Monster->BreakEnrage())
	{
		const UknightMonsterDefinition* const Definition = Monster->GetMonsterDefinition();
		UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
		if (Definition && Definition->ExhaustEffect && ASC)
		{
			ASC->ApplyGameplayEffectToSelf(Definition->ExhaustEffect->GetDefaultObject<UGameplayEffect>(), 1.f, ASC->MakeEffectContext());
		}
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0 && IsActive() && !bBlasted)
	{
		UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb interrupted (enrage ended)."), *GetNameSafe(GetAvatarActorFromActorInfo()));
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::HandleMontageEnded()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, !bBlasted);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* const World = GetWorld())
	{
		FTimerManager& Timers = World->GetTimerManager();
		Timers.ClearTimer(TetherTimer);
		Timers.ClearTimer(ChargeTimer);
		Timers.ClearTimer(AbsorbTimer);
		Timers.ClearTimer(ReleaseTimer);
		Timers.ClearTimer(BlastTimer);
		Timers.ClearTimer(TetherTickTimer);
	}
	for (int32 Index = 0; Index < TetherComponents.Num(); ++Index)
	{
		ClearTether(Index);
	}
	if (UNiagaraComponent* const WeakFX = WeakPointComponent.Get())
	{
		WeakFX->DestroyComponent();
	}
	WeakPointComponent.Reset();
	bCharging = false;
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing, ASC->GetTagCount(knightGameplayTags::State_Monster_CrystalAbsorbing));
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(EnragedHandle);
	}
	EnragedHandle.Reset();
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		if (UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
		{
			Parts->OnPartHitNative.Remove(PartHitHandle);
		}
	}
	PartHitHandle.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

#if WITH_EDITOR
EDataValidationResult UknightGameplayAbility_MonsterCrystalAbsorb::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	if (!Montage)
	{
		Context.AddWarning(LOCTEXT("NoMontage", "Montage가 비어 있습니다. 충전 시작 시각을 섹션에서 읽지 못해 TetherTime 직후에 충전합니다."));
	}
	else
	{
		if (Montage->GetSectionIndex(LoopSection) == INDEX_NONE || Montage->GetSectionIndex(EndSection) == INDEX_NONE)
		{
			Context.AddError(FText::Format(LOCTEXT("NoSection", "Montage {0}에 {1} 또는 {2} 섹션이 없습니다."),
				FText::FromString(Montage->GetName()), FText::FromName(LoopSection), FText::FromName(EndSection)));
			Result = EDataValidationResult::Invalid;
		}
	}
	if (!WeakPointPart.IsValid())
	{
		Context.AddWarning(LOCTEXT("NoWeakPoint", "WeakPointPart가 비어 있어 약점으로 취소할 수 없습니다."));
	}
	return Result;
}
#endif

#undef LOCTEXT_NAMESPACE
