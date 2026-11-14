#include "Monster/knightMonsterSkeletalMeshComponent.h"

#include "HAL/IConsoleManager.h"

FBoxSphereBounds UknightMonsterSkeletalMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (bCachedWorldSpaceBoundsUpToDate || bCachedLocalBoundsUpToDate || GetClothingSimulationInstances().IsEmpty())
	{
		return Super::CalcBounds(LocalToWorld);
	}

	FVector RootBoneOffset = RootBoneTranslation;
	if (LeaderPoseComponent.IsValid())
	{
		const USkinnedMeshComponent* const LeaderPoseComponentInst = LeaderPoseComponent.Get();
		if (LeaderPoseComponentInst && LeaderPoseComponentInst->GetSkinnedAsset() && LeaderPoseComponentInst->bComponentUseFixedSkelBounds)
		{
			if (const USkeletalMeshComponent* const BaseComponent = Cast<USkeletalMeshComponent>(LeaderPoseComponentInst))
			{
				RootBoneOffset = BaseComponent->RootBoneTranslation;
			}
		}
	}

	static IConsoleVariable* const CVarCacheLocalSpaceBounds = IConsoleManager::Get().FindConsoleVariable(TEXT("a.CacheLocalSpaceBounds"));
	const bool bCacheLocalSpaceBounds = !CVarCacheLocalSpaceBounds || CVarCacheLocalSpaceBounds->GetInt() != 0;
	const FTransform CachedBoundsTransform = bCacheLocalSpaceBounds ? FTransform::Identity : LocalToWorld;

	FBoxSphereBounds NewBounds = CalcMeshBound(FVector3f(RootBoneOffset), bHasValidBodies, CachedBoundsTransform);

	if (bIncludeComponentLocationIntoBounds)
	{
		const FVector ComponentLocation = GetComponentLocation();
		const FBoxSphereBounds ComponentLocationBounds(ComponentLocation, FVector(1.0f), 1.0f);
		if (bCacheLocalSpaceBounds)
		{
			NewBounds = NewBounds.TransformBy(LocalToWorld);
			NewBounds = NewBounds + ComponentLocationBounds;
			NewBounds = NewBounds.TransformBy(LocalToWorld.ToInverseMatrixWithScale());
		}
		else
		{
			NewBounds = NewBounds + ComponentLocationBounds;
		}
	}

	// Chaos 클로스는 로컬 공간 시뮬레이션일 때 이미 컴포넌트 스케일이 반영된 바운드를 돌려준다.
	// 나중에 LocalToWorld가 다시 곱해지므로, 클로스 바운드에는 역스케일을 곱해 더해 이중 스케일을 막는다.
	const FVector Scale = LocalToWorld.GetScale3D();
	const FVector InvScale(
		FMath::Abs(Scale.X) > UE_KINDA_SMALL_NUMBER ? 1.0 / Scale.X : 1.0,
		FMath::Abs(Scale.Y) > UE_KINDA_SMALL_NUMBER ? 1.0 / Scale.Y : 1.0,
		FMath::Abs(Scale.Z) > UE_KINDA_SMALL_NUMBER ? 1.0 / Scale.Z : 1.0);
	AddClothingBounds(NewBounds, FTransform(FQuat::Identity, FVector::ZeroVector, InvScale) * CachedBoundsTransform);

	CachedWorldOrLocalSpaceBounds = NewBounds;
	bCachedLocalBoundsUpToDate = bCacheLocalSpaceBounds;
	bCachedWorldSpaceBoundsUpToDate = !bCacheLocalSpaceBounds;

	if (bCacheLocalSpaceBounds)
	{
		CachedWorldToLocalTransform.SetIdentity();
		return NewBounds.TransformBy(LocalToWorld);
	}

	CachedWorldToLocalTransform = LocalToWorld.ToInverseMatrixWithScale();
	return NewBounds;
}
