#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_StanceSwitch.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotify_GroundImpact.h"
#include "Animation/knightAnimNotify_MeleeArea.h"
#include "Character/knightStatusFeedbackComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightTimeDilationSubsystem.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "Item/knightPartsComponent.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

namespace knightWeaponSkill
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Skill, "InputTag.Skill", "Weapon skill (E). Fires the equipped weapon's skill for the current stance.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack_Skill, "Ability.Attack.Skill", "Weapon skill. Granted by the weapon's ability set, one per stance.");
}

TMap<UknightGameplayAbility_WeaponSkill::FCooldownKey, TPair<double, float>> UknightGameplayAbility_WeaponSkill::CooldownEnds;

UknightGameplayAbility_WeaponSkill::FCooldownKey UknightGameplayAbility_WeaponSkill::MakeCooldownKey(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo)
{
	UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const FGameplayAbilitySpec* const Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const UObject* const Source = Spec ? Spec->SourceObject.Get() : nullptr;
	// 같은 무기(SourceObject)에서 받은 한손·양손 스킬은 같은 키를 쓴다. 무기가 없으면 스킬마다 따로.
	return FCooldownKey(FObjectKey(ASC), Source ? Source->GetPathName() : Handle.ToString());
}

void UknightGameplayAbility_WeaponSkill::ResetEquippedWeaponCooldown() const
{
	CooldownEnds.Remove(MakeCooldownKey(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo()));
}

void UknightGameplayAbility_WeaponSkill::ResetCooldowns(const UAbilitySystemComponent* ASC)
{
	const FObjectKey Owner(ASC);
	for (auto It = CooldownEnds.CreateIterator(); It; ++It)
	{
		if (It.Key().Key == Owner)
		{
			It.RemoveCurrent();
		}
	}
}

UknightGameplayAbility_WeaponSkill::UknightGameplayAbility_WeaponSkill(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationPolicy = EknightAbilityActivationPolicy::OnInputTriggered;
	// 일반 공격과 같은 규칙: 공격 중에 누르면 입력 버퍼에서 기다렸다가 캔슬 창에서 나간다.
	ActivationGroup = EknightAbilityActivationGroup::Exclusive_Replaceable;
	SetAssetTags(FGameplayTagContainer(knightWeaponSkill::Ability_Attack_Skill));
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_HitReact);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Airborne);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Overheated);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Repairing);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Stance_Switching);
	// 사용 조건의 행동 에너지 쪽: 다 남아 있어야 쓴다(가불 없음).
	StaminaCost = 30.f;
	bRequireFullStaminaCost = true;
}

double UknightGameplayAbility_WeaponSkill::GetWorldTime(const FGameplayAbilityActorInfo* ActorInfo)
{
	const AActor* const Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	const UWorld* const World = Avatar ? Avatar->GetWorld() : nullptr;
	return World ? World->GetTimeSeconds() : 0.0;
}

bool UknightGameplayAbility_WeaponSkill::IsStanceMatching(const UAbilitySystemComponent* ASC) const
{
	const bool bTwoHanded = UknightGameplayAbility_StanceSwitch::IsTwoHanded(ASC);
	return (SkillStance == EknightSkillStance::TwoHanded) == bTwoHanded;
}

bool UknightGameplayAbility_WeaponSkill::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	// 같은 E 키에 한손·양손 스킬이 같이 묶여 있다. 지금 스탠스의 것만 나간다.
	if (!ASC || !IsStanceMatching(ASC))
	{
		return false;
	}
	// 스탠스는 칼을 든 동안에만 있다. 칼이 등에 있으면 스킬 대신 아무것도 하지 않는다(뽑기는 공격 키가 한다).
	if (!IsWeaponInHandFor(ActorInfo->AvatarActor.Get(), WeaponHandSocket, WeaponComponentTag))
	{
		return false;
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UknightGameplayAbility_WeaponSkill::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	UE_LOG(LogknightAbility, Log, TEXT("%s: weapon skill '%s' (%s, level %d, cooldown %.1fs, cost %.0f)"), *GetName(), *SkillName.ToString(),
		SkillStance == EknightSkillStance::TwoHanded ? TEXT("two-handed") : TEXT("one-handed"), GetAbilityLevel(Handle, ActorInfo),
		GetCooldownDurationForLevel(GetAbilityLevel(Handle, ActorInfo)), GetEffectiveStaminaCost(ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr));
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (IsActive())
	{
		SetWeaponAuraActive(ActorInfo, true);
		StartSkillFx();
	}
}

void UknightGameplayAbility_WeaponSkill::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 끝났거나 회피·피격으로 끊겨도 오라·스킬 연출은 끈다.
	SetWeaponAuraActive(ActorInfo, false);
	StopSkillFx();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_WeaponSkill::SetWeaponAuraActive(const FGameplayAbilityActorInfo* ActorInfo, const bool bActive) const
{
	if (!bShowWeaponAura)
	{
		return;
	}
	const AActor* const Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	if (UknightPartsComponent* const Parts = Avatar ? Avatar->FindComponentByClass<UknightPartsComponent>() : nullptr)
	{
		Parts->SetWeaponAuraActive(bActive);
	}
}

float UknightGameplayAbility_WeaponSkill::GetCooldownDurationForLevel(const int32 AbilityLevel) const
{
	if (Cooldown <= 0.f)
	{
		return 0.f;
	}
	const int32 UpgradeSteps = FMath::Max(AbilityLevel - 1, 0);
	return FMath::Max(Cooldown - CooldownReductionPerLevel * UpgradeSteps, FMath::Min(MinCooldown, Cooldown));
}

bool UknightGameplayAbility_WeaponSkill::CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CheckCooldown(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}
	const TPair<double, float>* const Entry = CooldownEnds.Find(MakeCooldownKey(Handle, ActorInfo));
	if (Entry && GetWorldTime(ActorInfo) < Entry->Key)
	{
		if (OptionalRelevantTags)
		{
			OptionalRelevantTags->AddTag(knightGameplayTags::Ability_ActivateFail_Cooldown);
		}
		return false;
	}
	return true;
}

void UknightGameplayAbility_WeaponSkill::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	Super::ApplyCooldown(Handle, ActorInfo, ActivationInfo);
	const float Duration = GetCooldownDurationForLevel(GetAbilityLevel(Handle, ActorInfo));
	const FCooldownKey Key = MakeCooldownKey(Handle, ActorInfo);
	if (Duration <= 0.f)
	{
		CooldownEnds.Remove(Key);
		return;
	}
	CooldownEnds.Add(Key, TPair<double, float>(GetWorldTime(ActorInfo) + Duration, Duration));
}

void UknightGameplayAbility_WeaponSkill::GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	float& TimeRemaining, float& CooldownDuration) const
{
	TimeRemaining = 0.f;
	CooldownDuration = 0.f;
	if (const TPair<double, float>* const Entry = CooldownEnds.Find(MakeCooldownKey(Handle, ActorInfo)))
	{
		TimeRemaining = FMath::Max(static_cast<float>(Entry->Key - GetWorldTime(ActorInfo)), 0.f);
		CooldownDuration = Entry->Value;
	}
}

float UknightGameplayAbility_WeaponSkill::GetCooldownRemainingSeconds() const
{
	float Remaining = 0.f;
	float Duration = 0.f;
	GetCooldownTimeRemainingAndDuration(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), Remaining, Duration);
	return Remaining;
}

UTexture2D* UknightGameplayAbility_WeaponSkill::GetSkillIcon() const
{
	return SkillIcon;
}

float UknightGameplayAbility_WeaponSkill::GetSkillStaminaCost() const
{
	return GetEffectiveStaminaCost(GetAbilitySystemComponentFromActorInfo());
}

UknightGameplayAbility_WeaponSkill* UknightGameplayAbility_WeaponSkill::GetSkillForStance(UAbilitySystemComponent* ASC, const EknightSkillStance Stance)
{
	if (!ASC)
	{
		return nullptr;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		const UknightGameplayAbility_WeaponSkill* const SkillCDO = Cast<UknightGameplayAbility_WeaponSkill>(Spec.Ability);
		if (SkillCDO && SkillCDO->GetSkillStance() == Stance)
		{
			return Cast<UknightGameplayAbility_WeaponSkill>(Spec.GetPrimaryInstance());
		}
	}
	return nullptr;
}

UknightGameplayAbility_WeaponSkill* UknightGameplayAbility_WeaponSkill::GetCurrentSkill(UAbilitySystemComponent* ASC)
{
	return GetSkillForStance(ASC, UknightGameplayAbility_StanceSwitch::IsTwoHanded(ASC) ? EknightSkillStance::TwoHanded : EknightSkillStance::OneHanded);
}

UMeshComponent* UknightGameplayAbility_WeaponSkill::FindWeaponMesh() const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character)
	{
		return nullptr;
	}
	TArray<UMeshComponent*> Meshes;
	Character->GetComponents<UMeshComponent>(Meshes);
	for (UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh != Character->GetMesh() && Mesh->ComponentHasTag(WeaponComponentTag))
		{
			return Mesh;
		}
	}
	return nullptr;
}

bool UknightGameplayAbility_WeaponSkill::GetBladeAttach(const UMeshComponent* WeaponMesh, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const
{
	if (!WeaponMesh || !WeaponMesh->DoesSocketExist(BladeStartSocket) || !WeaponMesh->DoesSocketExist(BladeEndSocket))
	{
		return false;
	}
	const FTransform WeaponTransform = WeaponMesh->GetComponentTransform();
	const FVector BladeStart = WeaponTransform.InverseTransformPosition(WeaponMesh->GetSocketLocation(BladeStartSocket));
	const FVector BladeEnd = WeaponTransform.InverseTransformPosition(WeaponMesh->GetSocketLocation(BladeEndSocket));
	OutCenter = (BladeStart + BladeEnd) * 0.5f;
	OutLength = FVector::Distance(BladeStart, BladeEnd);
	OutRotation = FRotationMatrix::MakeFromZ((BladeEnd - BladeStart).GetSafeNormal()).Rotator();
	return OutLength > KINDA_SMALL_NUMBER;
}

UNiagaraComponent* UknightGameplayAbility_WeaponSkill::SpawnOnBlade(UNiagaraSystem* System, const TMap<FName, float>& ParamScale) const
{
	UMeshComponent* const WeaponMesh = FindWeaponMesh();
	FVector BladeCenter;
	FRotator BladeRotation;
	float BladeLength = 0.f;
	if (!System || !GetBladeAttach(WeaponMesh, BladeCenter, BladeRotation, BladeLength))
	{
		return nullptr;
	}
	UNiagaraComponent* const Fx = UNiagaraFunctionLibrary::SpawnSystemAttached(System, WeaponMesh, NAME_None,
		BladeCenter, BladeRotation, EAttachLocation::KeepRelativeOffset, true, false);
	if (!Fx)
	{
		return nullptr;
	}
	// 첫 프레임부터 칼날 길이로 나오게 값을 넣은 뒤 켠다.
	Fx->SetVariableFloat(TEXT("User.SwordLength"), BladeLength * BladeEffectLengthScale);
	if (!ParamScale.IsEmpty())
	{
		const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
		TArray<FNiagaraVariable> Variables;
		Store.GetUserParameters(Variables);
		for (const FNiagaraVariable& Variable : Variables)
		{
			FString Name = Variable.GetName().ToString();
			Name.RemoveFromStart(TEXT("User."));
			const float* const Scale = ParamScale.Find(FName(*Name));
			if (!Scale)
			{
				continue;
			}
			const FName SetName(*(TEXT("User.") + Name));
			if (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef())
			{
				Fx->SetVariableFloat(SetName, Store.GetParameterValue<float>(Variable) * *Scale);
			}
			else if (Variable.GetType() == FNiagaraTypeDefinition::GetIntDef())
			{
				Fx->SetVariableInt(SetName, FMath::Max(1, FMath::RoundToInt(Store.GetParameterValue<int32>(Variable) * *Scale)));
			}
		}
	}
	Fx->Activate(true);
	UknightCombatLibrary::MuteShowcaseEffectAudio(GetAvatarActorFromActorInfo(), Fx);
	return Fx;
}

float UknightGameplayAbility_WeaponSkill::FindImpactPosition(const UAnimMontage* Montage)
{
	if (!Montage)
	{
		return -1.f;
	}
	// 땅을 치는 순간: Ground Impact가 있으면 그것, 없으면 Melee Area, 둘 다 없으면 Melee Trace가 끝나는 위치.
	// Melee Trace는 휘두르기 시작부터 열리므로 시작 위치를 쓰면 칼이 아직 위에 있을 때 임팩트가 터진다.
	float GroundImpact = -1.f;
	float MeleeArea = -1.f;
	float TraceEnd = -1.f;
	const auto TakeEarliest = [](float& Slot, const float Time) { Slot = Slot < 0.f ? Time : FMath::Min(Slot, Time); };
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.Notify && Event.Notify->IsA<UknightAnimNotify_GroundImpact>())
		{
			TakeEarliest(GroundImpact, Event.GetTriggerTime());
		}
		else if (Event.Notify && Event.Notify->IsA<UknightAnimNotify_MeleeArea>())
		{
			TakeEarliest(MeleeArea, Event.GetTriggerTime());
		}
		else if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>())
		{
			TakeEarliest(TraceEnd, Event.GetEndTriggerTime());
		}
	}
	return GroundImpact >= 0.f ? GroundImpact : (MeleeArea >= 0.f ? MeleeArea : TraceEnd);
}

void UknightGameplayAbility_WeaponSkill::StartSkillFx()
{
	StopSkillFx();
	UWorld* const World = GetWorld();
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!World || !Character)
	{
		return;
	}
	ActiveBladeFX = SpawnOnBlade(SkillBladeEffect, BladeEffectParamScale);
	ActiveSwingTrailFX = SpawnOnBlade(SkillSwingTrail, TMap<FName, float>());
	if (SkillBodyAura && Character->GetMesh())
	{
		ActiveBodyAuraFX = UNiagaraFunctionLibrary::SpawnSystemAttached(SkillBodyAura, Character->GetMesh(), NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator, FVector(BodyAuraScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, true);
		UknightCombatLibrary::MuteShowcaseEffectAudio(Character, ActiveBodyAuraFX);
	}
	// 내려찍는 순간·검신 끄기·슈퍼아머 빛남은 몽타주 재생 위치와 실제 시간으로 본다(배속·히트 스톱·선딜레이에 맞게).
	World->GetTimerManager().SetTimer(SkillFxTimer, this, &ThisClass::TickSkillFx, 0.02f, true);
	TickSkillFx();
}

void UknightGameplayAbility_WeaponSkill::AlignBodyAuraToGround()
{
	if (!ActiveBodyAuraFX || !bAlignBodyAuraToGround)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Character || !Character->GetMesh() || !World)
	{
		return;
	}
	// 한 점의 땅 찾기: 캡슐 가운데 높이에서 발밑(메시 원점)보다 BodyAuraGroundTraceDepth 아래까지(올라선 턱·내려선 턱 모두).
	const FVector Feet = Character->GetMesh()->GetComponentLocation();
	const double TopZ = Character->GetActorLocation().Z;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WeaponSkillAuraGround), false, Character);
	auto TraceGround = [&](const FVector& At, FHitResult& OutHit)
	{
		return World->LineTraceSingleByChannel(OutHit, FVector(At.X, At.Y, TopZ), FVector(At.X, At.Y, Feet.Z - BodyAuraGroundTraceDepth),
			ECC_Visibility, Params);
	};

	FHitResult CenterHit;
	if (!TraceGround(Feet, CenterHit))
	{
		// 공중: 예전처럼 메시 원점에 똑바로.
		ActiveBodyAuraFX->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		return;
	}

	// 기울기: 발밑 바닥 법선으로 시작하고, 둘레 네 점이 있으면 앞뒤·좌우 높이 차로 평균 기울기를 구한다(계단을 경사로처럼).
	FVector Up = CenterHit.ImpactNormal.GetSafeNormal();
	// 높이는 맞은 점들의 평균(계단에서 발밑 디딤판 하나에 맞추면 반 칸쯤 묻히거나 뜬다).
	double SumZ = CenterHit.ImpactPoint.Z;
	int32 NumZ = 1;
	const FVector Forward = Character->GetMesh()->GetForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	if (BodyAuraGroundSampleRadius > 0.f && !Forward.IsNearlyZero())
	{
		// 한쪽 점이 비면(낭떠러지 등) 그 축은 발밑 점과의 차로 잰다. 양쪽 다 비면 그 축은 평평하게 본다.
		auto AxisSlope = [&](const FVector& Axis, double& OutSlope)
		{
			FHitResult PlusHit, MinusHit;
			const bool bPlus = TraceGround(Feet + Axis * BodyAuraGroundSampleRadius, PlusHit);
			const bool bMinus = TraceGround(Feet - Axis * BodyAuraGroundSampleRadius, MinusHit);
			if (bPlus) { SumZ += PlusHit.ImpactPoint.Z; ++NumZ; }
			if (bMinus) { SumZ += MinusHit.ImpactPoint.Z; ++NumZ; }
			if (bPlus && bMinus)
			{
				OutSlope = (PlusHit.ImpactPoint.Z - MinusHit.ImpactPoint.Z) / (2.0 * BodyAuraGroundSampleRadius);
			}
			else if (bPlus || bMinus)
			{
				OutSlope = bPlus ? (PlusHit.ImpactPoint.Z - CenterHit.ImpactPoint.Z) / BodyAuraGroundSampleRadius
					: (CenterHit.ImpactPoint.Z - MinusHit.ImpactPoint.Z) / BodyAuraGroundSampleRadius;
			}
			else
			{
				return false;
			}
			return true;
		};
		double ForwardSlope = 0.0, RightSlope = 0.0;
		const bool bForward = AxisSlope(Forward, ForwardSlope);
		const bool bRight = AxisSlope(Right, RightSlope);
		if (bForward || bRight)
		{
			// 높이 z = 앞 기울기·앞 거리 + 옆 기울기·옆 거리 인 평면의 법선.
			Up = (FVector::UpVector - Forward * ForwardSlope - Right * RightSlope).GetSafeNormal();
		}
	}

	// 위쪽은 구한 법선, 앞쪽은 지금 붙어 있는 방향(메시 앞) → 바라보는 방향은 그대로 두고 기울기만 따른다.
	const FRotator GroundRotation = FRotationMatrix::MakeFromZX(Up, Character->GetMesh()->GetForwardVector()).Rotator();
	const FVector Center(CenterHit.ImpactPoint.X, CenterHit.ImpactPoint.Y, SumZ / NumZ);
	ActiveBodyAuraFX->SetWorldLocationAndRotation(Center + Up * BodyAuraGroundOffset, GroundRotation);
}

void UknightGameplayAbility_WeaponSkill::TickSkillFx()
{
	UWorld* const World = GetWorld();
	const FGameplayAbilityActorInfo* const ActorInfo = GetCurrentActorInfo();
	UAnimInstance* const Anim = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
	if (!IsActive() || !World || !Anim)
	{
		StopSkillFx();
		return;
	}

	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	SetSuperArmorOverlay(ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_SuperArmor));
	AlignBodyAuraToGround();

	// 선딜레이 자세 몽타주가 끝나고 공격 몽타주가 시작되면 그 몽타주에서 땅을 치는 위치를 찾는다.
	if (!ImpactMontage.IsValid())
	{
		UAnimMontage* const Current = Anim->GetCurrentActiveMontage();
		if (Current && (Current == AttackMontage || Current == OneHandedAttackMontage))
		{
			ImpactMontage = Current;
			ImpactPosition = FindImpactPosition(Current);
		}
	}

	const double Now = World->GetRealTimeSeconds();
	if (!bImpactDone && ImpactMontage.IsValid() && ImpactPosition >= 0.f
		&& Anim->Montage_IsPlaying(ImpactMontage.Get()) && Anim->Montage_GetPosition(ImpactMontage.Get()) >= ImpactPosition)
	{
		bImpactDone = true;
		ImpactRealTime = Now;
		SpawnImpactFx();
		if (ActiveBodyAuraFX)
		{
			ActiveBodyAuraFX->Deactivate();
			ActiveBodyAuraFX = nullptr;
		}
	}
	if (bImpactDone)
	{
		if (ActiveSwingTrailFX && Now - ImpactRealTime >= SwingTrailLingerTime)
		{
			ActiveSwingTrailFX->Deactivate();
			ActiveSwingTrailFX = nullptr;
		}
		if (ActiveBladeFX && Now - ImpactRealTime >= BladeEffectLingerTime)
		{
			ActiveBladeFX->Deactivate();
			ActiveBladeFX = nullptr;
		}
	}
}

void UknightGameplayAbility_WeaponSkill::SpawnImpactFx()
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!Avatar || !World)
	{
		return;
	}
	// 칼끝 아래 땅(물이면 물속 땅). 칼끝을 못 찾으면 캐릭터 앞 180cm.
	FVector Origin = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 180.f;
	if (const UMeshComponent* const WeaponMesh = FindWeaponMesh(); WeaponMesh && WeaponMesh->DoesSocketExist(BladeEndSocket))
	{
		const FVector Tip = WeaponMesh->GetSocketLocation(BladeEndSocket);
		Origin = FVector(Tip.X, Tip.Y, FMath::Max(Tip.Z, Avatar->GetActorLocation().Z));
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightWeaponSkillImpact), false, Avatar);
	FVector Ground = Origin - FVector(0.f, 0.f, 150.f);
	bool bUnderWater = false;
	float WaterSurfaceZ = 0.f;
	UknightCombatLibrary::TraceGroundBelowWater(World, Origin + FVector(0.f, 0.f, 150.f), Origin - FVector(0.f, 0.f, 500.f),
		QueryParams, Ground, bUnderWater, WaterSurfaceZ);

	const FRotator Rotation(0.f, Avatar->GetActorRotation().Yaw, 0.f);
	for (const FknightSkillImpactEffect& Effect : ImpactEffects)
	{
		if (Effect.System)
		{
			UknightCombatLibrary::MuteShowcaseEffectAudio(Avatar, UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect.System,
				Ground + FVector(0.f, 0.f, Effect.HeightOffset), Rotation, FVector(Effect.Scale), true, true, ENCPoolMethod::None));
		}
	}
	// 슬로모션은 월드 전체에 걸려서, 모션 전시 맵(전시 나이트)에서는 내지 않는다. 옆 줄 동작의 시간까지 늘어난다.
	if (ImpactSlowMoDuration > 0.f && ImpactSlowMoDilation < 1.f && !UknightCombatLibrary::IsShowcaseActor(Avatar))
	{
		UknightTimeDilationSubsystem::RequestSlowMotion(Avatar, ImpactSlowMoDilation, ImpactSlowMoDuration);
	}
}

void UknightGameplayAbility_WeaponSkill::SetSuperArmorOverlay(const bool bActive)
{
	if (bActive == AppliedOverlay.IsValid())
	{
		return;
	}
	if (!bActive)
	{
		// 그 사이 다른 겹치기(파괴 부위 그을림 등)로 바뀐 메시는 건드리지 않는다.
		for (const TWeakObjectPtr<UMeshComponent>& Mesh : OverlayMeshes)
		{
			if (Mesh.IsValid() && Mesh->GetOverlayMaterial() == AppliedOverlay.Get())
			{
				Mesh->SetOverlayMaterial(nullptr);
			}
		}
		OverlayMeshes.Reset();
		AppliedOverlay.Reset();
		return;
	}
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (!SuperArmorOverlayMaterial || !Avatar)
	{
		return;
	}
	TArray<UMeshComponent*> Meshes;
	Avatar->GetComponents<UMeshComponent>(Meshes, true);
	OverlayMeshes.Reset();
	for (UMeshComponent* const Mesh : Meshes)
	{
		// 비어 있거나 기본 테두리 빛만 있는 메시에 넣는다(테두리 빛은 덮고, 빠지면 상태이상 피드백 컴포넌트가 다시 켠다).
		if (Mesh && Mesh->IsVisible() && UknightStatusFeedbackComponent::CanTakeOverlay(Mesh))
		{
			Mesh->SetOverlayMaterial(SuperArmorOverlayMaterial);
			OverlayMeshes.Add(Mesh);
		}
	}
	AppliedOverlay = SuperArmorOverlayMaterial;
}

void UknightGameplayAbility_WeaponSkill::StopSkillFx()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SkillFxTimer);
	}
	for (TObjectPtr<UNiagaraComponent>* Fx : { &ActiveBladeFX, &ActiveBodyAuraFX, &ActiveSwingTrailFX })
	{
		if (*Fx)
		{
			(*Fx)->Deactivate();
			*Fx = nullptr;
		}
	}
	SetSuperArmorOverlay(false);
	ImpactMontage.Reset();
	ImpactPosition = -1.f;
	bImpactDone = false;
}
