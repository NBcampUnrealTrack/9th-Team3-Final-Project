#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterChargeRam.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/CapsuleComponent.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/RootMotionSource.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "knight.h"

namespace knightChargeRam
{
	constexpr float AimInterval = 1.f / 30.f;
}

void UknightGameplayAbility_MonsterChargeRam::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	bDashing = false;
	bFinished = false;
	bRollLessonSent = false;
	RollLessonImpactAt = 0.;
	DashForce = nullptr;
	DashTimer = nullptr;
	EvadedTargets.Reset();
	ClearEvadePassThrough();
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive())
	{
		return;
	}
	SetHeadDown(true);

	// 발을 구르는 동안 타깃을 따라 몸을 돌린다. 돌진 방향이 이 동안 보인다.
	UAbilityTask_Repeat* const Aim = UAbilityTask_Repeat::RepeatAction(this, knightChargeRam::AimInterval, FMath::CeilToInt(PawSeconds / knightChargeRam::AimInterval));
	Aim->OnPerformAction.AddDynamic(this, &ThisClass::UpdatePaw);
	Aim->ReadyForActivation();

	UAbilityTask_WaitDelay* const Paw = UAbilityTask_WaitDelay::WaitDelay(this, PawSeconds);
	Paw->OnFinish.AddDynamic(this, &ThisClass::StartDash);
	Paw->ReadyForActivation();

	// 부모도 같은 이벤트로 피해를 준다. 여기서는 돌진을 멈추는 데만 쓴다.
	UAbilityTask_WaitGameplayEvent* const Contact = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, knightGameplayTags::Event_Melee_Hit, nullptr, false, true);
	Contact->EventReceived.AddDynamic(this, &ThisClass::HandleContact);
	Contact->ReadyForActivation();
}

void UknightGameplayAbility_MonsterChargeRam::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	SetHeadDown(false);
	SetHornLevel(0.f);
	StopDashEffect();
	ClearEvadePassThrough();
	EvadedTargets.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterChargeRam::UpdatePaw(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (bDashing || bFinished)
	{
		return;
	}
	if (!Target)
	{
		return;
	}
	const float Desired = static_cast<float>((Target->GetActorLocation() - Monster->GetActorLocation()).Rotation().Yaw);
	const float Current = static_cast<float>(Monster->GetActorRotation().Yaw);
	const float Step = PawTurnRate * knightChargeRam::AimInterval * FMath::Max(Monster->CustomTimeDilation, 0.f);
	const float Delta = FMath::Clamp(FMath::FindDeltaAngleDegrees(Current, Desired), -Step, Step);
	Monster->SetActorRotation(FRotator(0.f, Current + Delta, 0.f));
}

void UknightGameplayAbility_MonsterChargeRam::StartDash()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Monster || bFinished)
	{
		return;
	}
	// 출발할 때 한 번만 방향을 정한다. 달리는 중에 꺾으면 옆으로 피해도 따라와서 피할 타이밍이 사라진다.
	const FVector ToTarget = Target ? Target->GetActorLocation() - Monster->GetActorLocation() : Monster->GetActorForwardVector() * MinDashDistance;
	// 튜토리얼 구르기 수업: 발을 구르는 사이 플레이어가 붙어 오면 달리는 시간이 없어 안내 중에 부딪힌다.
	// 돌진은 그대로 하고 이번 돌진의 수업만 건너뛴다고 알린다(튜토리얼이 다음 돌진으로 미룬다). 겨눈 뒤 멈추면 캔슬로 보인다.
	if (bRollLesson && Target)
	{
		UknightTutorialMonsterComponent* const Trainer = Monster->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (Trainer && ToTarget.Size2D() < Trainer->GetChargeLessonMinRange())
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: %s charges without the roll lesson, target %.0f cm < %.0f cm."), *Monster->GetName(), *GetName(),
				ToTarget.Size2D(), Trainer->GetChargeLessonMinRange());
			// 이번 돌진에서는 구르기 안내(DiveApproach)를 보내지 않는다.
			bRollLessonSent = true;
			Trainer->NotifyPausePoint(UknightTutorialMonsterComponent::ChargeTooClose);
		}
	}
	ChargeDirection = ToTarget.GetSafeNormal2D();
	if (ChargeDirection.IsNearlyZero())
	{
		ChargeDirection = Monster->GetActorForwardVector().GetSafeNormal2D();
	}
	Monster->SetActorRotation(ChargeDirection.Rotation());

	const float Distance = FMath::Clamp(static_cast<float>(ToTarget.Size2D()) + OvershootDistance, MinDashDistance, MaxDashDistance);
	const float Duration = Distance / DashSpeed;
	bDashing = true;
	JumpToSection(DashSection, DashPlayRate);
	DashForce = ApplyForce(TEXT("ChargeDash"), Distance, Duration);
	DashTimer = UAbilityTask_WaitDelay::WaitDelay(this, Duration);
	DashTimer->OnFinish.AddDynamic(this, &ThisClass::StartBrake);
	DashTimer->ReadyForActivation();

	// 판정이 켜지는 순간 뿔이 한 번 번쩍이고 HornFlashTime 동안 꺼진다.
	HornFlashElapsed = 0.f;
	SetHornLevel(1.f);
	UAbilityTask_Repeat* const Flash = UAbilityTask_Repeat::RepeatAction(this, knightChargeRam::AimInterval,
		FMath::CeilToInt(HornFlashTime / knightChargeRam::AimInterval) + 1);
	Flash->OnPerformAction.AddDynamic(this, &ThisClass::UpdateHornFlash);
	Flash->ReadyForActivation();

	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (DashEffect && EffectsQuality >= 2)
	{
		USkeletalMeshComponent* const Mesh = Monster->GetMesh();
		UNiagaraComponent* const Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(DashEffect, Mesh, DashEffectSocket, FVector::ZeroVector,
			FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false);
		if (Effect)
		{
			// 몸 스케일(철산 2.2배)을 받지 않고, 돌진 방향을 보게 둔다.
			Effect->SetUsingAbsoluteScale(true);
			Effect->SetUsingAbsoluteRotation(true);
			Effect->SetWorldScale3D(FVector(DashEffectScale));
			Effect->SetWorldRotation(ChargeDirection.Rotation());
			Effect->SetWorldLocation(Mesh->GetSocketLocation(DashEffectSocket) + ChargeDirection.Rotation().RotateVector(DashEffectOffset));
			Effect->SetUsingAbsoluteLocation(false);
			DashEffectComponent = Effect;
		}
	}

	if (DashShellMesh && DashShellMaterial && EffectsQuality >= 1)
	{
		USkeletalMeshComponent* const Mesh = Monster->GetMesh();
		UStaticMeshComponent* const Shell = NewObject<UStaticMeshComponent>(Monster, NAME_None, RF_Transient);
		Shell->SetStaticMesh(DashShellMesh);
		UMaterialInstanceDynamic* const Material = UMaterialInstanceDynamic::Create(DashShellMaterial, Shell);
		Material->SetScalarParameterValue(TEXT("Intensity"), DashShellIntensity);
		Material->SetScalarParameterValue(TEXT("BowWeight"), 1.f);
		Material->SetScalarParameterValue(TEXT("StreakWeight"), EffectsQuality >= 2 ? 1.f : 0.f);
		Material->SetScalarParameterValue(TEXT("ExtraStreakWeight"), EffectsQuality >= 3 ? 1.f : 0.f);
		Shell->SetMaterial(0, Material);
		Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shell->SetCastShadow(false);
		Shell->SetupAttachment(Mesh, DashEffectSocket);
		// 몸 스케일·흔들림을 받지 않고 돌진 방향으로 길게 놓는다.
		Shell->SetUsingAbsoluteRotation(true);
		Shell->SetUsingAbsoluteScale(true);
		Shell->RegisterComponent();
		Shell->SetWorldRotation(ChargeDirection.Rotation());
		Shell->SetWorldScale3D(DashShellScale);
		DashShellComponent = Shell;
	}

	if (bRollLesson && Target && !bRollLessonSent)
	{
		// 타깃에 닿기 RollLessonLead초 전에 튜토리얼에 알린다(구르기 안내). 이미 그보다 가까우면 바로 알리고,
		// 튜토리얼은 GetRollLessonSecondsToImpact로 실제 남은 시간만큼만 느려진다.
		const float ToContact = FMath::Max(0.f, static_cast<float>(ToTarget.Size2D()) - RollLessonContactDistance) / DashSpeed;
		RollLessonImpactAt = Monster->GetWorld()->GetTimeSeconds() + ToContact;
		if (ToContact <= RollLessonLead)
		{
			// WaitDelay(0)은 다음 틱이라 그 사이에 부딪힐 수 있다.
			NotifyRollLesson();
		}
		else
		{
			UAbilityTask_WaitDelay* const Lesson = UAbilityTask_WaitDelay::WaitDelay(this, ToContact - RollLessonLead);
			Lesson->OnFinish.AddDynamic(this, &ThisClass::NotifyRollLesson);
			Lesson->ReadyForActivation();
		}
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: %s dash %.0f cm over %.2f s."), *Monster->GetName(), *GetName(), Distance, Duration);
}

void UknightGameplayAbility_MonsterChargeRam::HandleMeleeHit(FGameplayEventData Payload)
{
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	AActor* const Target = Hit && Hit->GetActor() ? Hit->GetActor() : const_cast<AActor*>(Payload.Target.Get());
	if (Target && EvadedTargets.Contains(Target))
	{
		return;
	}
	if (Target)
	{
		const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		if (TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable))
		{
			EvadedTargets.Add(Target);
			EnableEvadePassThrough(Target);
		}
	}
	Super::HandleMeleeHit(Payload);
}

void UknightGameplayAbility_MonsterChargeRam::HandleContact(FGameplayEventData Payload)
{
	if (!bDashing || bFinished)
	{
		return;
	}
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	AActor* const Target = Hit && Hit->GetActor() ? Hit->GetActor() : const_cast<AActor*>(Payload.Target.Get());
	if (Hit && Target && IsBlockedByRock(*Target))
	{
		return;
	}
	if (Target)
	{
		const UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
		if (EvadedTargets.Contains(Target) || (TargetASC && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable)))
		{
			EvadedTargets.Add(Target);
			EnableEvadePassThrough(Target);
			UE_LOG(LogknightAI, Log, TEXT("%s: %s charge evaded by %s; continuing dash."),
				*GetNameSafe(GetAvatarActorFromActorInfo()), *GetName(), *GetNameSafe(Target));
			return;
		}
	}
	bFinished = true;
	bDashing = false;
	if (DashForce)
	{
		DashForce->EndTask();
		DashForce = nullptr;
	}
	if (DashTimer)
	{
		DashTimer->EndTask();
		DashTimer = nullptr;
	}
	JumpToSection(ImpactSection, 1.f);
	SetHornLevel(0.f);
	StopDashEffect();
	if (ImpactPushDistance > 0.f)
	{
		ApplyForce(TEXT("ChargeImpact"), ImpactPushDistance, 0.15f);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: %s rammed the target."), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetName());
}

void UknightGameplayAbility_MonsterChargeRam::StartBrake()
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	bDashing = false;
	DashForce = nullptr;
	DashTimer = nullptr;
	ClearEvadePassThrough();
	SetHeadDown(false);
	SetHornLevel(0.f);
	StopDashEffect();
	JumpToSection(BrakeSection, 1.f);
	if (BrakeDistance > 0.f)
	{
		ApplyForce(TEXT("ChargeBrake"), BrakeDistance, BrakeTime);
	}
}

void UknightGameplayAbility_MonsterChargeRam::EnableEvadePassThrough(AActor* Target)
{
	ACharacter* const Monster = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UCapsuleComponent* const MonsterCapsule = Monster ? Monster->GetCapsuleComponent() : nullptr;
	if (!bEvadePassThroughActive)
	{
		bEvadePassThroughActive = true;
		SavedBlockers.Reset();
		if (MonsterCapsule)
		{
			SavedCapsulePawnResponse = MonsterCapsule->GetCollisionResponseToChannel(ECC_Pawn);
			MonsterCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		}
		if (Monster)
		{
			TInlineComponentArray<UknightMonsterBodyBlockerComponent*> Blockers(Monster);
			for (UknightMonsterBodyBlockerComponent* const Blocker : Blockers)
			{
				if (Blocker)
				{
					SavedBlockers.Add({ Blocker, Blocker->GetCollisionEnabled() });
					Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				}
			}
		}
	}
	if (Target)
	{
		if (MonsterCapsule)
		{
			MonsterCapsule->IgnoreActorWhenMoving(Target, true);
		}
		if (const ACharacter* const TargetChar = Cast<ACharacter>(Target))
		{
			if (UCapsuleComponent* const TargetCapsule = TargetChar->GetCapsuleComponent(); TargetCapsule && Monster)
			{
				TargetCapsule->IgnoreActorWhenMoving(Monster, true);
			}
		}
		IgnoredPassThroughActors.AddUnique(Target);
	}
}

void UknightGameplayAbility_MonsterChargeRam::ClearEvadePassThrough()
{
	AActor* const MonsterActor = GetAvatarActorFromActorInfo();
	const ACharacter* const Monster = Cast<ACharacter>(MonsterActor);
	UCapsuleComponent* const MonsterCapsule = Monster ? Monster->GetCapsuleComponent() : nullptr;
	for (const TWeakObjectPtr<AActor>& WeakTarget : IgnoredPassThroughActors)
	{
		if (AActor* const Target = WeakTarget.Get())
		{
			if (MonsterCapsule)
			{
				MonsterCapsule->IgnoreActorWhenMoving(Target, false);
			}
			if (const ACharacter* const TargetChar = Cast<ACharacter>(Target))
			{
				if (UCapsuleComponent* const TargetCapsule = TargetChar->GetCapsuleComponent(); TargetCapsule && MonsterActor)
				{
					TargetCapsule->IgnoreActorWhenMoving(MonsterActor, false);
				}
			}
		}
	}
	IgnoredPassThroughActors.Reset();
	if (bEvadePassThroughActive)
	{
		if (MonsterCapsule)
		{
			MonsterCapsule->SetCollisionResponseToChannel(ECC_Pawn, SavedCapsulePawnResponse);
		}
		for (const FSavedBlockerCollision& Saved : SavedBlockers)
		{
			if (UPrimitiveComponent* const Blocker = Saved.Component.Get())
			{
				Blocker->SetCollisionEnabled(Saved.Enabled);
			}
		}
		SavedBlockers.Reset();
		bEvadePassThroughActive = false;
	}
}

void UknightGameplayAbility_MonsterChargeRam::JumpToSection(FName Section, float Rate) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance && Montage && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_JumpToSection(Section, Montage);
		AnimInstance->Montage_SetPlayRate(Montage, PlayRate * Rate);
		// 돌진은 끝날 때까지 반복하고, 부딪힘·급정거는 한 번 재생하고 끝낸다(몽타주에는 반복 구간을 하나만 둘 수 있다).
		AnimInstance->Montage_SetNextSection(Section, Section == DashSection ? DashSection : NAME_None, Montage);
	}
}

UAbilityTask_ApplyRootMotionConstantForce* UknightGameplayAbility_MonsterChargeRam::ApplyForce(FName Name, float Distance, float Duration)
{
	UAbilityTask_ApplyRootMotionConstantForce* const Task = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, Name, ChargeDirection, Distance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	Task->ReadyForActivation();
	return Task;
}

void UknightGameplayAbility_MonsterChargeRam::SetHeadDown(bool bDown) const
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster || FMath::IsNearlyZero(HeadDownPitch))
	{
		return;
	}
	if (bDown)
	{
		Monster->SetHeadAimYaw(0.f, HeadDownPitch);
	}
	else
	{
		Monster->ClearHeadAimYaw();
	}
}

float UknightGameplayAbility_MonsterChargeRam::GetRollLessonSecondsToImpact() const
{
	if (!bRollLesson)
	{
		return -1.f;
	}
	const UWorld* const World = GetWorld();
	return bDashing && World ? FMath::Clamp(static_cast<float>(RollLessonImpactAt - World->GetTimeSeconds()), 0.f, RollLessonLead) : RollLessonLead;
}

void UknightGameplayAbility_MonsterChargeRam::NotifyRollLesson()
{
	if (!bDashing || bFinished || bRollLessonSent)
	{
		return;
	}
	bRollLessonSent = true;
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (UknightTutorialMonsterComponent* const Trainer = Avatar ? Avatar->FindComponentByClass<UknightTutorialMonsterComponent>() : nullptr)
	{
		Trainer->NotifyPausePoint(UknightTutorialMonsterComponent::DiveApproach);
	}
}

void UknightGameplayAbility_MonsterChargeRam::UpdateHornFlash(int32 ActionNumber)
{
	if (HornParts.IsEmpty())
	{
		return;
	}
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	HornFlashElapsed += knightChargeRam::AimInterval * FMath::Max(Avatar ? Avatar->CustomTimeDilation : 1.f, 0.f);
	const float Alpha = 1.f - FMath::Clamp(HornFlashElapsed / FMath::Max(HornFlashTime, 0.01f), 0.f, 1.f);
	SetHornLevel(Alpha * Alpha);
}

void UknightGameplayAbility_MonsterChargeRam::SetHornLevel(float Level)
{
	ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (Level <= 0.f || !Mesh)
	{
		for (const FHornPart& Part : HornParts)
		{
			if (UPointLightComponent* const Light = Part.Light.Get())
			{
				Light->DestroyComponent();
			}
			if (UMaterialBillboardComponent* const Glow = Part.Glow.Get())
			{
				Glow->DestroyComponent();
			}
		}
		HornParts.Reset();
		return;
	}
	if (HornParts.IsEmpty())
	{
		for (const FName Socket : HornSockets)
		{
			if (!Mesh->DoesSocketExist(Socket))
			{
				continue;
			}
			FHornPart& Part = HornParts.AddDefaulted_GetRef();
			UPointLightComponent* const Light = NewObject<UPointLightComponent>(Character, NAME_None, RF_Transient);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetCastShadows(false);
			Light->SetIntensityUnits(ELightUnits::Candelas);
			Light->SetLightColor(HornColor);
			Light->SetAttenuationRadius(HornLightRadius);
			Light->SetupAttachment(Mesh, Socket);
			Light->SetUsingAbsoluteScale(true);
			Light->RegisterComponent();
			Part.Light = Light;
			if (HornGlowMaterial)
			{
				UMaterialBillboardComponent* const Glow = NewObject<UMaterialBillboardComponent>(Character, NAME_None, RF_Transient);
				UMaterialInstanceDynamic* const Material = UMaterialInstanceDynamic::Create(HornGlowMaterial, Glow);
				Material->SetVectorParameterValue(TEXT("Color"), HornColor);
				Material->SetScalarParameterValue(TEXT("Push"), HornGlowSize * 0.5f);
				Glow->AddElement(Material, nullptr, false, HornGlowSize, HornGlowSize, nullptr);
				Glow->SetupAttachment(Mesh, Socket);
				Glow->SetUsingAbsoluteScale(true);
				Glow->SetCastShadow(false);
				Glow->RegisterComponent();
				Part.Glow = Glow;
				Part.Material = Material;
			}
		}
	}
	for (const FHornPart& Part : HornParts)
	{
		if (UPointLightComponent* const Light = Part.Light.Get())
		{
			Light->SetIntensity(HornLightIntensity * Level);
		}
		if (UMaterialInstanceDynamic* const Material = Part.Material.Get())
		{
			Material->SetScalarParameterValue(TEXT("Intensity"), HornGlowIntensity * Level);
		}
	}
}

void UknightGameplayAbility_MonsterChargeRam::StopDashEffect()
{
	if (UNiagaraComponent* const Effect = DashEffectComponent.Get())
	{
		Effect->Deactivate();
		Effect->SetAutoDestroy(true);
	}
	DashEffectComponent.Reset();
	if (UStaticMeshComponent* const Shell = DashShellComponent.Get())
	{
		Shell->DestroyComponent();
	}
	DashShellComponent.Reset();
}
