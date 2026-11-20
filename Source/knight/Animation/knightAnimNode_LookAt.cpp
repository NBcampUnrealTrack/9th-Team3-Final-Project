#include "Animation/knightAnimNode_LookAt.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"

namespace knightLookAt
{
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("knight.Anim.LookAt"), 1,
		TEXT("1 = monsters turn their neck and head toward the target while idle or moving (knight Look At anim node), 0 = off."),
		ECVF_Cheat);
}

void FAnimNode_knightLookAt::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	for (FknightLookAtBone& Entry : Bones)
	{
		Entry.Bone.Initialize(RequiredBones);
	}
}

bool FAnimNode_knightLookAt::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	// 엔진은 여기서 거짓이면 UpdateInternal도 부르지 않는다. 세기만 보면 0에서 올라가지 못하므로 볼 생각이 있을 때도 참으로 둔다.
	if (knightLookAt::CVarEnabled.GetValueOnAnyThread() == 0 || (!bWantLook && Strength <= UE_KINDA_SMALL_NUMBER))
	{
		return false;
	}
	return Bones.ContainsByPredicate([&RequiredBones](const FknightLookAtBone& Entry)
	{
		return Entry.Weight > 0.f && Entry.Bone.IsValidToEvaluate(RequiredBones);
	});
}

bool FAnimNode_knightLookAt::WantsToLook(const AknightMonsterCharacterBase& Monster, bool bDisableWhenAirborne)
{
	if (Monster.IsDead())
	{
		return false;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster.GetTargetingComponent();
	if (!Targeting || !Targeting->GetCurrentTarget())
	{
		return false;
	}
	const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
	if (!ASC)
	{
		return true;
	}
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)
		|| (bDisableWhenAirborne && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Airborne)))
	{
		return false;
	}
	// 공격 중에는 공격 모션의 머리 움직임을 그대로 둔다. 이동 행동(옆걸음, 물러나기)은 공격 태그도 갖지만 타깃을 보며 움직인다.
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.IsActive() && Spec.Ability)
		{
			const FGameplayTagContainer& Tags = Spec.Ability->GetAssetTags();
			if (Tags.HasTag(knightGameplayTags::Ability_Attack) && !Tags.HasTag(knightGameplayTags::Ability_Move))
			{
				return false;
			}
		}
	}
	return true;
}

void FAnimNode_knightLookAt::PreUpdate(const UAnimInstance* InAnimInstance)
{
	const bool bHadSprayAim = SprayBoneIndex != INDEX_NONE;
	if (bHadSprayAim)
	{
		CurrentYaw = LastSprayYawCorrection;
		CurrentPitch = LastSprayPitchCorrection;
		bBlendingOutSpray = true;
		SprayBoneIndex = INDEX_NONE;
	}
	bWantLook = false;
	const USkeletalMeshComponent* const Mesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const AknightMonsterCharacterBase* const Monster = Mesh ? Cast<AknightMonsterCharacterBase>(Mesh->GetOwner()) : nullptr;
	if (!Monster || Bones.IsEmpty() || knightLookAt::CVarEnabled.GetValueOnGameThread() == 0)
	{
		return;
	}
	ActorToComponent = Mesh->GetComponentQuat().Inverse() * Monster->GetActorQuat();
	// 공격이 머리 방향을 직접 정하면(브레스 쓸기, 물기 조준) 공격 중이어도 그 각도로 돌린다.
	// 위아래 한계는 공격 쪽이 정한다(물기는 아래로 크게 숙여야 닿는다). MaxPitch는 평소 고개 추적에만 쓴다.
	float AimYaw = 0.f;
	if (!Monster->IsDead() && Monster->GetHeadAimYaw(AimYaw))
	{
		// 공격이 0~360도로 넘겨도(-20도 = 340도) 오른쪽 한계로 잘리지 않게 -180~180도로 바꾼 뒤 자른다.
		const UAbilitySystemComponent* ASC = Monster->GetAbilitySystemComponent();
		const auto* Sweep = ASC ? Cast<UknightGameplayAbility_MonsterAreaAttack>(ASC->GetAnimatingAbility()) : nullptr;
		FName Socket;
		EAxis::Type Axis;
		float WorldYaw;
		// 바닥 교점이 잠시 사라져도 같은 쓸기 중에는 마지막 유효 각도를 쓴다.
		if (!bHadSprayAim)
		{
			SprayDesiredPitch.Reset();
		}
		if (Sweep && Sweep->GetSprayHeadAim(*Mesh, Socket, Axis, WorldYaw, SprayDesiredPitch))
		{
			const FName Bone = Mesh->GetSocketBoneName(Socket);
			SprayBoneIndex = Mesh->GetBoneIndex(Bone);
			if (!bHadSprayAim)
			{
				LastSprayPitchCorrection = 0.f;
			}
			if (SprayBoneIndex != INDEX_NONE)
			{
				SprayBoneAxis = Mesh->GetSocketTransform(Bone).InverseTransformVectorNoScale(Mesh->GetSocketTransform(Socket).GetUnitAxis(Axis));
				SprayDesiredYaw = FRotator::NormalizeAxis(WorldYaw - Monster->GetActorRotation().Yaw);
			}
		}
		DesiredYaw = FMath::Clamp(FRotator::NormalizeAxis(AimYaw), -MaxYaw, MaxYaw);
		DesiredPitch = FMath::Clamp(Monster->GetHeadAimPitch(), -89.f, 89.f);
		bWantLook = true;
		return;
	}
	if (!WantsToLook(*Monster, bDisableWhenAirborne))
	{
		return;
	}
	const AActor* const Target = Monster->GetTargetingComponent()->GetCurrentTarget();
	// 좌우는 체인 뿌리(목 시작)에서, 위아래는 마지막 뼈(머리) 높이에서 본다. 지난 프레임 포즈지만 방향을 정하는 데는 충분하다.
	// 머리 위치에서 좌우를 재면 고개를 돌린 만큼 머리가 옆으로 움직여, 머리 가까이 선 타깃을 지나쳤다 돌아오며 목이 좌우로 떨린다
	// (흑관은 머리가 목 뿌리에서 약 3 m 앞이라 머리 옆 2.5 m에서 초당 27번 방향이 뒤집혔다). 뿌리는 고개 돌리기로 움직이지 않는다.
	const FName HeadName = Bones.Last().Bone.BoneName;
	FVector Eye = Mesh->GetBoneIndex(HeadName) != INDEX_NONE ? Mesh->GetSocketLocation(HeadName) : Monster->GetActorLocation();
	int32 RootIndex = INDEX_NONE;
	for (const FknightLookAtBone& Entry : Bones)
	{
		const int32 Index = Mesh->GetBoneIndex(Entry.Bone.BoneName);
		if (Index != INDEX_NONE && (RootIndex == INDEX_NONE || Index < RootIndex))
		{
			RootIndex = Index;
		}
	}
	if (RootIndex != INDEX_NONE)
	{
		const FVector Root = Mesh->GetBoneTransform(RootIndex).GetLocation();
		Eye.X = Root.X;
		Eye.Y = Root.Y;
	}
	const FVector ToTargetLocal = Monster->GetActorQuat().UnrotateVector(Target->GetActorLocation() - Eye);
	if (ToTargetLocal.IsNearlyZero())
	{
		return;
	}
	DesiredYaw = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(ToTargetLocal.Y, ToTargetLocal.X)), -MaxYaw, MaxYaw);
	DesiredPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(ToTargetLocal.Z, ToTargetLocal.Size2D())), -MaxPitch, MaxPitch);
	bWantLook = true;
}

void FAnimNode_knightLookAt::UpdateInternal(const FAnimationUpdateContext& Context)
{
	FAnimNode_SkeletalControlBase::UpdateInternal(Context);
	const float DeltaTime = Context.GetDeltaTime();
	Strength = FMath::FInterpConstantTo(Strength, bWantLook ? 1.f : 0.f, DeltaTime, 1.f / BlendTime);
	// 풀리는 동안에는 마지막 방향을 유지한 채 세기만 줄인다. 정면으로 돌아오면서 동시에 풀리면 머리가 두 번 움직여 보인다.
	if (bWantLook)
	{
		bBlendingOutSpray = false;
		const float Step = TurnSpeed * DeltaTime;
		// FixedTurn은 0~360도를 돌려준다. 디버그 표시와 다음 비교가 -180~180도로 맞게 다시 바꾼다.
		CurrentYaw = FRotator::NormalizeAxis(FMath::FixedTurn(CurrentYaw, DesiredYaw, Step));
		CurrentPitch = FRotator::NormalizeAxis(FMath::FixedTurn(CurrentPitch, DesiredPitch, Step));
	}
	else if (Strength <= UE_KINDA_SMALL_NUMBER)
	{
		bBlendingOutSpray = false;
		CurrentYaw = 0.f;
		CurrentPitch = 0.f;
	}
}

void FAnimNode_knightLookAt::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();
	const FVector ForwardCS = ActorToComponent.RotateVector(FVector::ForwardVector);
	const FVector LookCS = ActorToComponent.RotateVector(FRotator(CurrentPitch, CurrentYaw, 0.f).Vector());
	const FQuat FullTurn = FQuat::FindBetweenNormals(ForwardCS, LookCS);
	bool bApplySprayTurn = bBlendingOutSpray;

	if (SprayBoneIndex != INDEX_NONE)
	{
		const FCompactPoseBoneIndex Index = BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(SprayBoneIndex));
		if (Index.IsValid())
		{
			const FVector AxisCS = Output.Pose.GetComponentSpaceTransform(Index).TransformVectorNoScale(SprayBoneAxis);
			const FRotator PoseAim = ActorToComponent.UnrotateVector(AxisCS).Rotation();
			LastSprayPoseYaw = PoseAim.Yaw;
			LastSprayYawCorrection = FMath::Clamp(FMath::FindDeltaAngleDegrees(PoseAim.Yaw, SprayDesiredYaw), -MaxYaw, MaxYaw);
			const float PitchCorrection = SprayDesiredPitch.IsSet()
				? FMath::FindDeltaAngleDegrees(PoseAim.Pitch, SprayDesiredPitch.GetValue()) : 0.f;
			constexpr float SprayPitchSpeed = 270.f;
			LastSprayPitchCorrection = FMath::FInterpConstantTo(LastSprayPitchCorrection, PitchCorrection,
				Output.AnimInstanceProxy->GetDeltaSeconds(), SprayPitchSpeed);
			bApplySprayTurn = true;
		}
	}

	// 뿌리부터 돌린다. 앞 뼈를 돌린 만큼(Accumulated) 다음 뼈도 따라 움직인 위치에서 자기 몫을 더 돌린다.
	TArray<TPair<FCompactPoseBoneIndex, float>, TInlineAllocator<8>> Chain;
	for (const FknightLookAtBone& Entry : Bones)
	{
		if (Entry.Weight > 0.f && Entry.Bone.IsValidToEvaluate(BoneContainer))
		{
			Chain.Emplace(Entry.Bone.GetCompactPoseIndex(BoneContainer), Entry.Weight);
		}
	}
	Chain.Sort([](const TPair<FCompactPoseBoneIndex, float>& A, const TPair<FCompactPoseBoneIndex, float>& B) { return A.Key < B.Key; });

	FTransform Accumulated = FTransform::Identity;
	float SprayYaw = LastSprayPoseYaw;
	for (int32 LinkIndex = 0; LinkIndex < Chain.Num(); ++LinkIndex)
	{
		const TPair<FCompactPoseBoneIndex, float>& Link = Chain[LinkIndex];
		const FTransform Original = Output.Pose.GetComponentSpaceTransform(Link.Key);
		const FVector Pivot = (Original * Accumulated).GetLocation();
		const float Weight = Link.Value * Strength;
		FQuat Share;
		if (bApplySprayTurn)
		{
			// 상하 회전이 긴 목 전체를 접으면 근거리에서 입이 바닥 아래로 들어간다. 대부분을 머리 쪽에 맡긴다.
			constexpr float NeckPitchWeight = 0.25f;
			const float PitchWeight = NeckPitchWeight * Weight + (LinkIndex == Chain.Num() - 1 ? (1.f - NeckPitchWeight) * Strength : 0.f);
			const float YawStep = LastSprayYawCorrection * Weight;
			SprayYaw += YawStep;
			const FVector Up = ActorToComponent.RotateVector(FVector::UpVector);
			const FVector Right = ActorToComponent.RotateVector(FRotator(0.f, SprayYaw, 0.f).RotateVector(FVector::RightVector));
			const FQuat Yaw(Up, FMath::DegreesToRadians(YawStep));
			const FQuat Pitch(Right, FMath::DegreesToRadians(-LastSprayPitchCorrection * PitchWeight));
			Share = Pitch * Yaw;
		}
		else
		{
			Share = FQuat::Slerp(FQuat::Identity, FullTurn, Weight);
		}
		Accumulated = Accumulated * FTransform(-Pivot) * FTransform(Share) * FTransform(Pivot);
		FTransform Result = Original * Accumulated;
		Result.NormalizeRotation();
		OutBoneTransforms.Emplace(Link.Key, Result);
	}
}

void FAnimNode_knightLookAt::GatherDebugData(FNodeDebugData& DebugData)
{
	DebugData.AddDebugItem(FString::Printf(TEXT("%s (Yaw %.1f, Pitch %.1f, Strength %.2f)"),
		*DebugData.GetNodeName(this), CurrentYaw, CurrentPitch, Strength));
	ComponentPose.GatherDebugData(DebugData);
}
