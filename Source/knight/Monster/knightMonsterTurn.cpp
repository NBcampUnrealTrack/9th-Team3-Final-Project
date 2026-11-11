#include "Monster/knightMonsterTurn.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "knight.h"

namespace knightMonsterTurn
{
	const FName WarpTargetName(TEXT("MonsterTurn"));

	float GetPlayRate(const UknightMonsterDefinition& Definition, float Turn, float TurnScale)
	{
		const float WarpDuration = Definition.TurnWarpEndTime - Definition.TurnWarpStartTime;
		float Rate = 1.f;
		if (Definition.TurnMontageMaxSpeed > 0.f && WarpDuration > 0.f && !FMath::IsNearlyZero(Turn))
		{
			Rate = FMath::Min(1.f, Definition.TurnMontageMaxSpeed * WarpDuration / FMath::Abs(Turn));
		}
		return Rate * TurnScale;
	}

	UAnimMontage* StartTurnMontage(AknightMonsterCharacterBase& Monster, const float Delta, const float MinAngle)
	{
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		const UknightMonsterMovementComponent* const Movement = Monster.GetMonsterMovementComponent();
		UMotionWarpingComponent* const MotionWarping = Monster.FindComponentByClass<UMotionWarpingComponent>();
		UAnimInstance* const AnimInstance = Monster.GetMesh() ? Monster.GetMesh()->GetAnimInstance() : nullptr;
		if (!Definition || !Movement || !MotionWarping || !AnimInstance || Movement->IsMovementLocked()
			|| FMath::Abs(Delta) < (MinAngle < 0.f ? Definition->TurnMontageMinAngle : MinAngle))
		{
			return nullptr;
		}
		UAnimMontage* const Montage = Delta < 0.f ? Definition->TurnLeftMontage : Definition->TurnRightMontage;
		if (!Montage)
		{
			return nullptr;
		}
		// 큰 각도는 최대 회전 속도에 맞춰 천천히, 탈진처럼 느려진 상태면 보간 회전과 같은 비율로 더 천천히 돈다.
		const float Turn = FMath::Sign(Delta) * FMath::Clamp(FMath::Abs(Delta), WarpMinAngle, Definition->TurnMontageMaxAngle);
		const float PlayRate = GetPlayRate(*Definition, Turn, Movement->GetTurnScale());
		if (PlayRate <= UE_KINDA_SMALL_NUMBER || AnimInstance->Montage_Play(Montage, PlayRate) <= 0.f)
		{
			return nullptr;
		}
		// 몽타주의 회전(90°)을 회전 구간 동안 실제로 돌 각도에 맞춘다. 이동은 애니메이션 그대로 둔다.
		URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(MotionWarping, Montage, Definition->TurnWarpStartTime, Definition->TurnWarpEndTime,
			WarpTargetName, EWarpPointAnimProvider::None, FTransform::Identity, NAME_None,
			/*bInWarpTranslation*/ false, /*bInIgnoreZAxis*/ true, /*bInWarpRotation*/ true);
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, Monster.GetActorLocation(),
			FRotator(0.f, Monster.GetActorRotation().Yaw + Turn, 0.f));
		UE_LOG(LogknightAI, Verbose, TEXT("%s: turn montage %s for %.0f deg at %.2fx."), *GetNameSafe(&Monster), *GetNameSafe(Montage), Delta, PlayRate);
		return Montage;
	}

	bool IsTurnMontagePlaying(const AknightMonsterCharacterBase& Monster, const UAnimMontage* Montage)
	{
		const UAnimInstance* const AnimInstance = Monster.GetMesh() ? Monster.GetMesh()->GetAnimInstance() : nullptr;
		const FAnimMontageInstance* const MontageInstance = AnimInstance && Montage ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr;
		return MontageInstance && !MontageInstance->IsStopped();
	}

	float UpdateTurnWarp(AknightMonsterCharacterBase& Monster, const UAnimMontage& Montage, const float FacingYaw, const float TurnStartYaw, const float TurnAmount)
	{
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		UMotionWarpingComponent* const MotionWarping = Monster.FindComponentByClass<UMotionWarpingComponent>();
		if (!Definition || !MotionWarping)
		{
			return TurnAmount;
		}
		const float RawTurn = FRotator::NormalizeAxis(FacingYaw - TurnStartYaw);
		float Turn = TurnAmount + FRotator::NormalizeAxis(RawTurn - TurnAmount);
		const float MaxAngle = Definition->TurnMontageMaxAngle;
		Turn = &Montage == Definition->TurnLeftMontage
			? FMath::Clamp(Turn, -MaxAngle, -WarpMinAngle)
			: FMath::Clamp(Turn, WarpMinAngle, MaxAngle);
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, Monster.GetActorLocation(), FRotator(0.f, TurnStartYaw + Turn, 0.f));

		// 돌 각도가 바뀌면 재생 속도도 다시 맞춘다.
		UAnimInstance* const AnimInstance = Monster.GetMesh() ? Monster.GetMesh()->GetAnimInstance() : nullptr;
		const UknightMonsterMovementComponent* const Movement = Monster.GetMonsterMovementComponent();
		if (AnimInstance && Movement)
		{
			AnimInstance->Montage_SetPlayRate(&Montage, GetPlayRate(*Definition, Turn, Movement->GetTurnScale()));
		}
		return Turn;
	}
}
