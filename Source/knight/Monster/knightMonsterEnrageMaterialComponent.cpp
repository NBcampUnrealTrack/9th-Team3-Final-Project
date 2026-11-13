#include "Monster/knightMonsterEnrageMaterialComponent.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "System/knightGameplayTags.h"

namespace knightEnrageMaterial
{
	const FName SpreadOrigin(TEXT("SpreadOrigin"));
	const FName SpreadRadius(TEXT("SpreadRadius"));
	const FName SpreadInvert(TEXT("SpreadInvert"));
}

UknightMonsterEnrageMaterialComponent::UknightMonsterEnrageMaterialComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UknightMonsterEnrageMaterialComponent::Initialize()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	if (!Definition || !Definition->EnrageMaterial.Material || !Mesh || !ASC)
	{
		return;
	}
	Settings = Definition->EnrageMaterial;
	Material = Mesh->CreateDynamicMaterialInstance(Settings.MaterialIndex, Settings.Material);
	if (!Material)
	{
		return;
	}
	Progress = 0.f;
	Apply();
	EnragedHandle = ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &ThisClass::HandleEnragedChanged);
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
	{
		HandleEnragedChanged(knightGameplayTags::State_Monster_Enraged, 1);
	}
}

void UknightMonsterEnrageMaterialComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner()))
	{
		if (UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent())
		{
			ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Monster_Enraged, EGameplayTagEventType::NewOrRemoved).Remove(EnragedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UknightMonsterEnrageMaterialComponent::HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (!Material)
	{
		return;
	}
	if (NewCount > 0)
	{
		if (Phase == EPhase::Normal || Phase == EPhase::Exiting)
		{
			// 해제 전환 중에 다시 분노하면 원래 색으로 되돌린 뒤 포효를 기다린다.
			Progress = 0.f;
			PendingElapsed = 0.f;
			SetPhase(EPhase::Pending);
		}
		else if (Phase == EPhase::Reverting)
		{
			SetPhase(EPhase::Entering);
		}
	}
	else
	{
		switch (Phase)
		{
		case EPhase::Pending:
			SetPhase(EPhase::Normal);
			break;
		case EPhase::Entering:
			// 다 번지기 전에 풀리면 번진 만큼 되감는다. 해제 번짐으로 바꾸면 아직 안 번진 곳이 한순간 분노 색이 된다.
			SetPhase(EPhase::Reverting);
			break;
		case EPhase::Enraged:
			Progress = 0.f;
			SetPhase(EPhase::Exiting);
			break;
		default:
			break;
		}
	}
	Apply();
}

void UknightMonsterEnrageMaterialComponent::SetPhase(EPhase NewPhase)
{
	Phase = NewPhase;
	// 분노 중에도 돈다. 번짐은 월드에 놓인 구(SpreadOrigin, SpreadRadius)라, 시작점을 몸에 계속 맞추지 않으면
	// 다 번진 자리에 구가 남아 몬스터가 MaxRadius 밖으로 나갈 때 몸에 경계선이 지나가고 그 너머는 원래 색으로 보인다.
	SetComponentTickEnabled(Phase != EPhase::Normal);
}

void UknightMonsterEnrageMaterialComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	switch (Phase)
	{
	case EPhase::Pending:
	{
		PendingElapsed += DeltaTime;
		const ACharacter* const Character = Cast<ACharacter>(GetOwner());
		const UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
		const UAnimMontage* const Trigger = Settings.TriggerMontage;
		const bool bRoarPlaying = Trigger && AnimInstance && AnimInstance->Montage_IsPlaying(Trigger);
		if (!Trigger
			|| (bRoarPlaying && AnimInstance->Montage_GetPosition(Trigger) >= Settings.TriggerTime)
			|| (!bRoarPlaying && PendingElapsed >= Settings.FallbackDelay))
		{
			SetPhase(EPhase::Entering);
		}
		break;
	}
	case EPhase::Entering:
		Progress = FMath::Min(1.f, Progress + DeltaTime / Settings.EnterTime);
		if (Progress >= 1.f)
		{
			SetPhase(EPhase::Enraged);
		}
		break;
	case EPhase::Reverting:
		Progress = FMath::Max(0.f, Progress - DeltaTime / Settings.ExitTime);
		if (Progress <= 0.f)
		{
			SetPhase(EPhase::Normal);
		}
		break;
	case EPhase::Exiting:
		Progress = FMath::Min(1.f, Progress + DeltaTime / Settings.ExitTime);
		if (Progress >= 1.f)
		{
			// 원래 색이 다 번졌으면 처음 상태(반경 0, 반전 없음)와 같다.
			Progress = 0.f;
			SetPhase(EPhase::Normal);
		}
		break;
	default:
		break;
	}
	Apply();
}

void UknightMonsterEnrageMaterialComponent::Apply()
{
	if (!Material)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	if (const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr)
	{
		const FVector Origin = Settings.OriginSocket.IsNone() ? Mesh->GetComponentLocation() : Mesh->GetSocketLocation(Settings.OriginSocket);
		Material->SetVectorParameterValue(knightEnrageMaterial::SpreadOrigin, FLinearColor(Origin));
	}
	// 처음엔 천천히, 몸통을 지나며 빨라졌다가 끝에서 잦아든다.
	const float Eased = FMath::SmoothStep(0.f, 1.f, Progress);
	Material->SetScalarParameterValue(knightEnrageMaterial::SpreadRadius, Eased * Settings.MaxRadius);
	Material->SetScalarParameterValue(knightEnrageMaterial::SpreadInvert, Phase == EPhase::Exiting ? 1.f : 0.f);
}
