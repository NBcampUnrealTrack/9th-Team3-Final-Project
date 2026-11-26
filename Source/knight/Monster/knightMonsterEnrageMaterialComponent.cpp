#include "Monster/knightMonsterEnrageMaterialComponent.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AnimationRuntime.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "System/knightGameplayTags.h"

namespace knightEnrageMaterial
{
	const FName SpreadOrigin(TEXT("SpreadOrigin"));
	const FName SpreadRadius(TEXT("SpreadRadius"));
	const FName SpreadInvert(TEXT("SpreadInvert"));
	const FName SpreadOriginLocal(TEXT("SpreadOriginLocal"));
	const FName SpreadMaxLocal(TEXT("SpreadMaxLocal"));
	const FName SpreadProgress(TEXT("SpreadProgress"));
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
	CacheLocalSpread(*Mesh);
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
	StopLoopEffect();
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
	const EPhase OldPhase = Phase;
	Phase = NewPhase;
	if (NewPhase == EPhase::Entering)
	{
		// 포효 절정에서 번지기 시작할 때만 터진다. 되감던 중에 다시 분노하면 지속 효과만 다시 켠다.
		StartEffects(OldPhase == EPhase::Pending);
	}
	else if (NewPhase != EPhase::Enraged)
	{
		StopLoopEffect();
	}
	// 분노 중에도 돈다. 번짐은 월드에 놓인 구(SpreadOrigin, SpreadRadius)라, 시작점을 몸에 계속 맞추지 않으면
	// 다 번진 자리에 구가 남아 몬스터가 MaxRadius 밖으로 나갈 때 몸에 경계선이 지나가고 그 너머는 원래 색으로 보인다.
	SetComponentTickEnabled(Phase != EPhase::Normal);
}

void UknightMonsterEnrageMaterialComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 분노가 걸린 채 죽으면 태그가 남아도 몸의 기운은 끈다.
	if (LoopComponent)
	{
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetOwner());
		if (!Monster || Monster->IsDead())
		{
			StopLoopEffect();
		}
	}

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
	// 비늘 단위 전환: 진행도(0 ~ 1)만 넘기고, 칸별 지연·노이즈 여유는 머티리얼이 최대 거리에 더해 끝에서 모든 칸이 바뀌게 한다.
	Material->SetVectorParameterValue(knightEnrageMaterial::SpreadOriginLocal, FLinearColor(OriginLocal));
	Material->SetScalarParameterValue(knightEnrageMaterial::SpreadMaxLocal, MaxLocalDistance);
	Material->SetScalarParameterValue(knightEnrageMaterial::SpreadProgress, Eased);
}

void UknightMonsterEnrageMaterialComponent::CacheLocalSpread(const USkeletalMeshComponent& Mesh)
{
	// 비늘 칸은 머티리얼의 PreSkinnedPosition(기본 자세, 메시 로컬)에서 나눈다. 자세가 바뀌어도 칸과 번지는 순서가 몸에 붙어 있게,
	// 시작점과 거리도 같은 좌표로 구한다. 날개를 접어 가슴에 붙여도 날개 끝은 기본 자세 거리대로 늦게 바뀐다.
	const USkinnedAsset* const Asset = Mesh.GetSkinnedAsset();
	if (!Asset)
	{
		return;
	}
	const FReferenceSkeleton& RefSkeleton = Asset->GetRefSkeleton();
	TArray<FTransform> ComponentSpace;
	FAnimationRuntime::FillUpComponentSpaceTransforms(RefSkeleton, RefSkeleton.GetRefBonePose(), ComponentSpace);

	OriginLocal = FVector::ZeroVector;
	if (const USkeletalMeshSocket* const Socket = Asset->FindSocket(Settings.OriginSocket))
	{
		const int32 Bone = RefSkeleton.FindBoneIndex(Socket->BoneName);
		if (ComponentSpace.IsValidIndex(Bone))
		{
			OriginLocal = (Socket->GetSocketLocalTransform() * ComponentSpace[Bone]).GetLocation();
		}
	}
	else
	{
		const int32 Bone = RefSkeleton.FindBoneIndex(Settings.OriginSocket);
		if (ComponentSpace.IsValidIndex(Bone))
		{
			OriginLocal = ComponentSpace[Bone].GetLocation();
		}
	}

	// 뼈는 피부 안쪽에 있어서 날개막·꼬리 끝 피부가 조금 더 멀다. 메시 경계 상자 모서리까지 거리를 넘지 않는 선에서 여유를 둔다.
	float MaxBone = 0.f;
	for (const FTransform& Transform : ComponentSpace)
	{
		MaxBone = FMath::Max(MaxBone, static_cast<float>(FVector::Dist(Transform.GetLocation(), OriginLocal)));
	}
	const FBox Box = Asset->GetBounds().GetBox();
	float MaxCorner = 0.f;
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector Point((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
		MaxCorner = FMath::Max(MaxCorner, static_cast<float>(FVector::Dist(Point, OriginLocal)));
	}
	MaxLocalDistance = MaxCorner > 0.f ? FMath::Min(MaxBone * 1.1f, MaxCorner) : MaxBone * 1.1f;
}

void UknightMonsterEnrageMaterialComponent::StartEffects(bool bEnter)
{
	const ACharacter* const Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const FName Socket = !Settings.OriginSocket.IsNone() && Mesh->DoesSocketExist(Settings.OriginSocket) ? Settings.OriginSocket : NAME_None;
	if (bEnter && Settings.EnterEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(Settings.EnterEffect, Mesh, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, true, true, ENCPoolMethod::AutoRelease);
	}
	if (Settings.LoopEffect && !LoopComponent)
	{
		LoopComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(Settings.LoopEffect, Mesh, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, false, true, ENCPoolMethod::None);
	}
}

void UknightMonsterEnrageMaterialComponent::StopLoopEffect()
{
	if (LoopComponent)
	{
		// 끄면 새 입자만 멈추고 남은 입자는 마저 사라진다.
		LoopComponent->SetAutoDestroy(true);
		LoopComponent->Deactivate();
		LoopComponent = nullptr;
	}
}
