#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterCrystalAbsorb.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_TrueDamage.h"
#include "Combat/knightCombatTypes.h"
#include "Combat/KnightHapticsBridge.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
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
	Selection.Weight = 20.f;
	Selection.Cooldown = 100.f;
	Selection.MaxRange = 99999.f;
	Selection.MaxAngle = 180.f;
	Selection.RequiredOwnerTags.AddTag(knightGameplayTags::State_Monster_Enraged);
	Selection.BlockedOwnerTags.AddTag(knightGameplayTags::State_Monster_Airborne);
	Selection.BlockedOwnerTags.AddTag(knightGameplayTags::State_Monster_Exhausted);
	// 제자리에서 시전하되, 결정을 잇기 전(TetherTime)에 플레이어 쪽으로 돌아 목 아래 약점이 플레이어를 보게 한다.
	// 정면 공격 자동 회전(bAutoFaceTarget)은 MaxAngle 180이라 꺼지므로 직접 켠다.
	bAutoFaceTarget = false;
	bStartTurnToTarget = true;
	StartTurnMaxTime = 1.2f;
	// State.Monster.HoldPosition은 회전까지 잠그므로 발동 때 걸지 않는다. 결정을 이을 때(Tether) 걸어 그 뒤로는 쫓거나 돌지 않는다.
	bHoldPosition = false;
	WeakPointHint = LOCTEXT("WeakPointHint", "오염된 결정 흡수 감지, 목 아래 약점이 노출되었습니다.");
}

float UknightGameplayAbility_MonsterCrystalAbsorb::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	const float Weight = Super::GetSelectionWeight(Context);
	return Weight > 0.f && Context.MonsterASC && CanStartNormalAbsorb(*Context.MonsterASC) ? Weight : 0.f;
}

float UknightGameplayAbility_MonsterCrystalAbsorb::GetCooldownRemaining(double WorldTime) const
{
	return FMath::Max(0.f, static_cast<float>(LastNormalActivationTime + Selection.Cooldown - WorldTime));
}

bool UknightGameplayAbility_MonsterCrystalAbsorb::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged)
		&& !ASC->HasAnyMatchingGameplayTags(Selection.BlockedOwnerTags)
		&& Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)
		&& (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale) || CanStartNormalAbsorb(*ASC));
}

bool UknightGameplayAbility_MonsterCrystalAbsorb::CanStartNormalAbsorb(const UAbilitySystemComponent& ASC) const
{
	const UWorld* const World = ASC.GetWorld();
	if (!World || (MaxAbsorbCount > 0 && NormalActivationCount >= MaxAbsorbCount) || GetCooldownRemaining(World->GetTimeSeconds()) > 0.f)
	{
		return false;
	}
	const UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>();
	if (!Crystals)
	{
		return false;
	}
	int32 ContaminatedCount = 0;
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Crystals->GetCrystals())
	{
		const AknightMonsterCrystal* const Crystal = Weak.Get();
		if (!Crystal || !Crystal->IsCover() || Crystal->GetState() != EknightCrystalState::Contaminated)
		{
			continue;
		}
		if (++ContaminatedCount >= MinContaminatedCrystals)
		{
			return true;
		}
	}
	return false;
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
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
		Monster && ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale))
	{
		++NormalActivationCount;
		LastNormalActivationTime = GetWorld()->GetTimeSeconds();
		Monster->HoldEnrageForAbility(Handle);
	}
	// 제자리 고정 태그는 Tether에서 건다. 걷던 경로와 남은 속도는 지금 끊는다.
	if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		if (AAIController* const Controller = Cast<AAIController>(Character->GetController()))
		{
			Controller->StopMovement();
		}
		Character->GetCharacterMovement()->StopMovementImmediately();
	}

	Tethered.Reset();
	TetherComponents.Reset();
	Absorbed.Reset();
	Lost.Reset();
	BrokenAtStart = 0;
	WeakPointGauge = 0.f;
	bCharging = false;
	bReleased = false;
	bBlasted = false;
	bWeakPointBroken = false;
	ChargeStartTime = -1.f;
	SlotIndex = INDEX_NONE;
	LastTetherUpdate = -1.f;
	BreakingRings.Reset();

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
	if (ASC)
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
	// 여기서부터는 돌지 않는다(시작 회전이 덜 끝났어도 멈춘다).
	StopStartTurn();
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo(); ASC && !bTetherHoldApplied)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		bTetherHoldApplied = true;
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
		if (Crystal->GetState() == EknightCrystalState::Contaminated && !HeldCrystals.Contains(Weak))
		{
			HeldCrystals.Add(Weak);
			Crystal->SetAbsorptionHeld(true);
		}
		Crystal->SetDrain(BackgroundDrain);
		Tethered.Add(Crystal);
		UNiagaraComponent* const Beam = TetherEffect
			? UNiagaraFunctionLibrary::SpawnSystemAttached(TetherEffect, Crystal->GetRootComponent(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false)
			: nullptr;
		TetherComponents.Add(Beam);
	}
	if (bChargeGather)
	{
		SpawnChargeGather();
	}
	if (!Tethered.IsEmpty())
	{
		UpdateTethers();
		// 줄기 끝이 몸을 따라 끊김 없이 붙어 있도록, 차례인 결정의 균열·고리가 매끄럽게 차오르도록 매 프레임 가깝게 갱신한다.
		GetWorld()->GetTimerManager().SetTimer(TetherTickTimer, FTimerDelegate::CreateUObject(this, &ThisClass::UpdateTethers), 1.f / 60.f, true);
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
	if (AknightMonsterChargeGather* const Gather = ChargeGatherActor.Get())
	{
		const float Elapsed = ChargeStartTime >= 0.f ? GetWorld()->GetTimeSeconds() - ChargeStartTime : 0.f;
		Gather->SetProgress(bReleased ? 1.f : Elapsed / FMath::Max(ChargeTime, KINDA_SMALL_NUMBER));
	}
	const float Now = GetWorld()->GetTimeSeconds();
	UpdateBreakingRings(LastTetherUpdate >= 0.f ? Now - LastTetherUpdate : 0.f);
	LastTetherUpdate = Now;
	if (bCharging && !bReleased)
	{
		UpdateAbsorbSlot();
	}
	// 플레이어가 결정을 부수면 그 결정에서 흐름이 바로 끊기게 한다.
	RefreshAbsorbFeedback();
	const USkeletalMeshComponent* const Mesh = Character->GetMesh();
	const FVector End = Mesh && !ChargeGatherSettings.CoreAnchorSocket.IsNone()
		? ChargeGatherSettings.ResolveCoreAnchor(*Mesh, ChargeGatherSocket)
		: (Mesh && Mesh->DoesSocketExist(TetherSocket) ? Mesh->GetSocketLocation(TetherSocket) : Character->GetActorLocation());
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

void UknightGameplayAbility_MonsterCrystalAbsorb::SpawnChargeGather()
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	UWorld* const World = GetWorld();
	if (!Mesh || !World || ChargeGatherActor.IsValid())
	{
		return;
	}
	const FTransform Core(Mesh->DoesSocketExist(ChargeGatherSocket) ? Mesh->GetSocketLocation(ChargeGatherSocket) : Mesh->GetComponentLocation());
	AknightMonsterChargeGather* const Gather = World->SpawnActorDeferred<AknightMonsterChargeGather>(AknightMonsterChargeGather::StaticClass(), Core,
		Character, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Gather)
	{
		return;
	}
	Gather->Initialize(Mesh, ChargeGatherSocket, ChargeGatherSettings);
	Gather->FinishSpawning(Core);
	ChargeGatherActor = Gather;
	RefreshAbsorbFeedback();
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ReleaseChargeGather()
{
	if (AknightMonsterChargeGather* const Gather = ChargeGatherActor.Get())
	{
		Gather->Release();
	}
	ChargeGatherActor.Reset();
}

void UknightGameplayAbility_MonsterCrystalAbsorb::RefreshAbsorbFeedback()
{
	if (AknightMonsterChargeGather* const Gather = ChargeGatherActor.Get())
	{
		TArray<AActor*> Sources;
		for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Tethered)
		{
			AknightMonsterCrystal* const Crystal = Weak.Get();
			if (Crystal && !Absorbed.Contains(Weak) && Crystal->GetState() != EknightCrystalState::Broken)
			{
				Sources.Add(Crystal);
			}
		}
		Gather->SetRocks(Sources);
		AknightMonsterCrystal* const Focus = Tethered.IsValidIndex(SlotIndex) ? Tethered[SlotIndex].Get() : nullptr;
		const float Span = FMath::Max(SlotEnd - SlotStart, KINDA_SMALL_NUMBER);
		Gather->SetFocusRock(Focus, Focus ? FMath::Clamp((GetWorld()->GetTimeSeconds() - SlotStart) / Span, 0.f, 1.f) : 0.f);
	}
	if (UNiagaraComponent* const WeakFX = WeakPointComponent.Get())
	{
		const float Share = Tethered.IsEmpty() ? 0.f : static_cast<float>(Absorbed.Num()) / Tethered.Num();
		WeakFX->SetRelativeScale3D(FVector(WeakPointEffectScale * (1.f + WeakPointGrowth * Share)));
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::PlayScreenFeedback(const FVector& Location, float Shockwave, TSubclassOf<UCameraShakeBase> Shake) const
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	if (Shockwave > 0.f)
	{
		UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(World, Location, Shockwave);
	}
	if (Shake)
	{
		UGameplayStatics::PlayWorldCameraShake(World, Shake, Location, 1500.f, 9000.f);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ClearTether(int32 Index)
{
	if (Tethered.IsValidIndex(Index) && HeldCrystals.Remove(Tethered[Index]) > 0)
	{
		if (AknightMonsterCrystal* const Crystal = Tethered[Index].Get())
		{
			Crystal->SetAbsorptionHeld(false);
		}
	}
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
	ChargeStartTime = GetWorld()->GetTimeSeconds();
	ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing);
	if (AknightMonsterChargeGather* const Gather = ChargeGatherActor.Get())
	{
		Gather->SetVeinCueActive(true);
	}
	if (UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
	{
		PartHitHandle = Parts->OnPartHitNative.AddUObject(this, &ThisClass::HandlePartHit);
	}
	if (WeakPointEffect)
	{
		WeakPointComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(WeakPointEffect, Character->GetMesh(), WeakPointSocket, FVector::ZeroVector,
			FRotator::ZeroRotator, FVector(WeakPointEffectScale), EAttachLocation::SnapToTarget, false, ENCPoolMethod::None);
		RefreshAbsorbFeedback();
	}
	if (UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>())
	{
		Crystals->ShowHintOnce(EknightCrystalHint::Absorb, WeakPointHint, WeakPointHintVoice);
	}

	// 이어진 결정을 한 번에 하나씩, 남은 충전 시간을 나눠 거둔다(UpdateAbsorbSlot이 매 틱 진행).
	StartNextSlot();
	FTimerManager& Timers = GetWorld()->GetTimerManager();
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

bool UknightGameplayAbility_MonsterCrystalAbsorb::AbsorbCrystal(int32 Index, bool bFeedback)
{
	AknightMonsterCrystal* const Crystal = Tethered.IsValidIndex(Index) ? Tethered[Index].Get() : nullptr;
	if (!Crystal || Absorbed.Contains(Crystal) || Lost.Contains(Crystal))
	{
		return false;
	}
	const FVector Location = Crystal->GetActorLocation();
	if (!Crystal->Absorb())
	{
		return false;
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
	// 하나 거둘 때마다 몸에서 기운이 한 번 울리고 약점 빛이 커진다.
	if (bFeedback)
	{
		const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		if (const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr)
		{
			const FVector Core = ChargeGatherSettings.ResolveCoreAnchor(*Mesh, ChargeGatherSocket);
			PlayScreenFeedback(Core, AbsorbScreenShockwave, nullptr);
		}
	}
	RefreshAbsorbFeedback();
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb took %s (%d / %d)."), *GetNameSafe(GetAvatarActorFromActorInfo()), *Crystal->GetName(),
		Absorbed.Num(), Tethered.Num());
	return true;
}

bool UknightGameplayAbility_MonsterCrystalAbsorb::AbsorbNext()
{
	MarkLostCrystals();
	for (int32 Index = 0; Index < Tethered.Num(); ++Index)
	{
		if (AbsorbCrystal(Index, false))
		{
			return true;
		}
	}
	return false;
}

void UknightGameplayAbility_MonsterCrystalAbsorb::StartNextSlot()
{
	SlotIndex = INDEX_NONE;
	MarkLostCrystals();
	int32 Remaining = 0;
	int32 Next = INDEX_NONE;
	for (int32 Index = 0; Index < Tethered.Num(); ++Index)
	{
		const AknightMonsterCrystal* const Crystal = Tethered[Index].Get();
		if (Crystal && !Absorbed.Contains(Crystal) && !Lost.Contains(Crystal)
			&& (Crystal->GetState() == EknightCrystalState::Normal || Crystal->GetState() == EknightCrystalState::Contaminated))
		{
			++Remaining;
			if (Next == INDEX_NONE)
			{
				Next = Index;
			}
		}
	}
	if (Next == INDEX_NONE)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float ChargeEnd = ChargeStartTime + ChargeTime;
	SlotIndex = Next;
	SlotStart = Now;
	// 마지막 결정은 충전이 끝나는 순간 거둔다(방출 섹션으로 넘어가며 남은 것을 거두는 것과 겹치지 않게 조금 앞서).
	SlotEnd = Now + FMath::Max((ChargeEnd - Now) / Remaining - 0.05f, 0.2f);
	AknightMonsterCrystal* const Crystal = Tethered[Next].Get();
	SpawnSlotRing(*Crystal);
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb slot %s for %.2f s (%d left)."), *GetNameSafe(GetAvatarActorFromActorInfo()), *Crystal->GetName(),
		SlotEnd - SlotStart, Remaining);
}

void UknightGameplayAbility_MonsterCrystalAbsorb::UpdateAbsorbSlot()
{
	if (!Tethered.IsValidIndex(SlotIndex))
	{
		return;
	}
	AknightMonsterCrystal* const Crystal = Tethered[SlotIndex].Get();
	if (!Crystal || (Crystal->GetState() != EknightCrystalState::Normal && Crystal->GetState() != EknightCrystalState::Contaminated))
	{
		// 차례인 결정을 막았다: 흐름이 끊기고 고리가 깨진다. 남은 시간을 남은 결정에 다시 나눈다.
		UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb slot broken (%s)."), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetNameSafe(Crystal));
		ReleaseSlotRing(true);
		StartNextSlot();
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float Alpha = FMath::Clamp((Now - SlotStart) / FMath::Max(SlotEnd - SlotStart, KINDA_SMALL_NUMBER), 0.f, 1.f);
	// 처음엔 천천히, 거둘 때가 다가오면 빠르게 밝아진다.
	Crystal->SetDrain(FMath::Lerp(BackgroundDrain, 1.f, FMath::InterpEaseIn(0.f, 1.f, Alpha, 1.6f)));
	if (UMaterialInstanceDynamic* const Ring = SlotRingMaterial.Get())
	{
		Ring->SetScalarParameterValue(TEXT("Progress"), Alpha);
	}
	if (Now >= SlotEnd)
	{
		ReleaseSlotRing(false);
		AbsorbCrystal(SlotIndex, true);
		StartNextSlot();
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::SpawnSlotRing(const AknightMonsterCrystal& Crystal)
{
	ReleaseSlotRing(false);
	if (!RingDecalMaterial)
	{
		return;
	}
	const float Radius = Crystal.GetCoverRadius() * RingRadiusScale;
	UMaterialInstanceDynamic* const Material = UMaterialInstanceDynamic::Create(RingDecalMaterial, GetAvatarActorFromActorInfo());
	Material->SetScalarParameterValue(TEXT("Progress"), 0.f);
	Material->SetScalarParameterValue(TEXT("Break"), 0.f);
	// 바닥을 위에서 내려 비춘다. 결정 액터 원점이 바닥이다.
	UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Material, FVector(400.f, Radius, Radius), Crystal.GetActorLocation(),
		FRotator(-90.f, 0.f, 0.f));
	if (!Decal)
	{
		return;
	}
	Decal->SetFadeScreenSize(0.f);
	SlotRing = Decal;
	SlotRingMaterial = Material;
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ReleaseSlotRing(bool bBroken)
{
	UDecalComponent* const Decal = SlotRing.Get();
	if (Decal && bBroken)
	{
		FBreakingRing& Breaking = BreakingRings.AddDefaulted_GetRef();
		Breaking.Decal = Decal;
		Breaking.Material = SlotRingMaterial;
	}
	else if (Decal)
	{
		Decal->DestroyComponent();
	}
	SlotRing.Reset();
	SlotRingMaterial.Reset();
}

void UknightGameplayAbility_MonsterCrystalAbsorb::UpdateBreakingRings(float DeltaSeconds)
{
	for (int32 Index = BreakingRings.Num() - 1; Index >= 0; --Index)
	{
		FBreakingRing& Ring = BreakingRings[Index];
		Ring.Age += DeltaSeconds;
		const float Alpha = Ring.Age / FMath::Max(RingBreakTime, 0.05f);
		if (UMaterialInstanceDynamic* const Material = Ring.Material.Get())
		{
			Material->SetScalarParameterValue(TEXT("Break"), FMath::Min(Alpha, 1.f));
		}
		if (Alpha >= 1.f || !Ring.Decal.IsValid())
		{
			if (UDecalComponent* const Decal = Ring.Decal.Get())
			{
				Decal->DestroyComponent();
			}
			BreakingRings.RemoveAt(Index);
		}
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::ResetDrain()
{
	for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Tethered)
	{
		if (AknightMonsterCrystal* const Crystal = Weak.Get())
		{
			Crystal->SetDrain(0.f);
		}
	}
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
	// 충전이 끝날 때까지 서 있는 결정은 모두 거둔다(마지막 칸이 막 끝나는 결정 포함).
	ReleaseSlotRing(false);
	SlotIndex = INDEX_NONE;
	while (AbsorbNext())
	{
	}

	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing);
	}
	if (AknightMonsterChargeGather* const Gather = ChargeGatherActor.Get())
	{
		Gather->SetVeinCueActive(false);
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
	ReleaseChargeGather();
	PlayScreenFeedback(Ground, BlastScreenShockwave, BlastCameraShake);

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
		const bool bCanKnockDown = bBlastKnockdown && !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown);
		FKnightHapticKnockdownScope KnockdownHaptics(Pawn, bCanKnockDown ? Context.Get() : nullptr);
		SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data, TargetASC);
		if (bBlastKnockdown && !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
		{
			FGameplayEventData Payload;
			Payload.EventTag = knightCombat::Event_KnockedDown;
			Payload.Instigator = Avatar;
			Payload.Target = Pawn;
			Payload.ContextHandle = Context;
			TargetASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		}
		UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb blast hit %s for %.0f of max health %.0f (power %.0f%%, %d crystals broken)."),
			*Avatar->GetName(), *Pawn->GetName(), Damage, TargetCore->GetMaxHealth(), Power * 100.f, Broken);
	}
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Avatar))
	{
		if (const UknightMonsterCrystalSubsystem* const Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>();
			Crystals && EnragedCrystalRestoreDelay > 0.f)
		{
			const TArray<TWeakObjectPtr<AknightMonsterCrystal>> Snapshot = Crystals->GetCrystals();
			for (const TWeakObjectPtr<AknightMonsterCrystal>& Weak : Snapshot)
			{
				if (AknightMonsterCrystal* const Crystal = Weak.Get())
				{
					Crystal->ResetAfterCrystalAbsorb(*Monster, EnragedCrystalRestoreDelay);
				}
			}
		}
		Monster->ReleaseEnrageHold(GetCurrentAbilitySpecHandle());
	}
	if (!Montage)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterCrystalAbsorb::HandlePartHit(FGameplayTag PartTag, float Damage, AActor* DamageInstigator, float PoiseDamage)
{
	if (!bCharging || bWeakPointBroken || PartTag != WeakPointPart)
	{
		return;
	}
	// 피해량이 아니라 타격의 무게(기본 그로기 값)로 센다. 약한 공격 연타보다 무거운 공격이 빨리 깬다.
	WeakPointGauge += PoiseDamage;
	UE_LOG(LogknightAI, Log, TEXT("%s: crystal absorb weak point hit %.0f damage, gauge +%.0f (%.0f / %.0f)."), *GetNameSafe(GetAvatarActorFromActorInfo()),
		Damage, PoiseDamage, WeakPointGauge, WeakPointBreakGauge);
	if (WeakPointGauge >= WeakPointBreakGauge)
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
	if (Monster)
	{
		// 약점 자리에서 깨지는 빛과 충격으로, 맞혀서 끊었다는 것을 바로 알 수 있게 한다.
		const USkeletalMeshComponent* const Mesh = Monster->GetMesh();
		const FVector WeakPoint = Mesh && Mesh->DoesSocketExist(WeakPointSocket) ? Mesh->GetSocketLocation(WeakPointSocket) : Monster->GetActorLocation();
		if (CancelEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), CancelEffect, WeakPoint, Monster->GetActorRotation(), FVector(CancelEffectScale));
		}
		if (CancelSound)
		{
			UGameplayStatics::PlaySoundAtLocation(GetWorld(), CancelSound, WeakPoint);
		}
		PlayScreenFeedback(WeakPoint, CancelScreenShockwave, CancelCameraShake);
	}
	// 유예로 유지 중인 분노도 이 시점에는 살아 있으므로 파훼 경로로 종료한다.
	const bool bBrokeEnrage = Monster && Monster->BreakEnrage();
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
	}
	if (Monster && !bBrokeEnrage)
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
		Timers.ClearTimer(ReleaseTimer);
		Timers.ClearTimer(BlastTimer);
		Timers.ClearTimer(TetherTickTimer);
	}
	for (int32 Index = 0; Index < Tethered.Num(); ++Index)
	{
		ClearTether(Index);
	}
	ReleaseSlotRing(false);
	UpdateBreakingRings(RingBreakTime + 1.f);
	SlotIndex = INDEX_NONE;
	ResetDrain();
	if (UNiagaraComponent* const WeakFX = WeakPointComponent.Get())
	{
		WeakFX->DestroyComponent();
	}
	WeakPointComponent.Reset();
	ReleaseChargeGather();
	bCharging = false;
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_CrystalAbsorbing, ASC->GetTagCount(knightGameplayTags::State_Monster_CrystalAbsorbing));
		if (bTetherHoldApplied)
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
			bTetherHoldApplied = false;
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(EnragedHandle);
	}
	EnragedHandle.Reset();
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		if (UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
		{
			Parts->OnPartHitNative.Remove(PartHitHandle);
		}
		Monster->ReleaseEnrageHold(Handle);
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
