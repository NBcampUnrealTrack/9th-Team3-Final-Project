#include "Monster/knightMonsterTurn.h"

#include "Animation/AnimInstance.h"
#include "AbilitySystemComponent.h"
#include "System/knightGameplayTags.h"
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
		if (!FMath::IsNearlyZero(Turn))
		{
			// 몽타주 원래 회전(90°)보다 적게 돌면 그만큼 빨리 재생한다. 15°를 돌려고 90° 회전과 같은 시간 동안 발을 디디면 굼떠 보인다.
			Rate = FMath::Clamp(MontageTurnAngle / FMath::Abs(Turn), 1.f, FMath::Max(1.f, Definition.TurnMontageMaxRate));
			if (Definition.TurnMontageMaxSpeed > 0.f && WarpDuration > 0.f)
			{
				Rate = FMath::Min(Rate, Definition.TurnMontageMaxSpeed * WarpDuration / FMath::Abs(Turn));
			}
		}
		return Rate * TurnScale;
	}

	float GetWarpMinAngle(const UknightMonsterDefinition& Definition)
	{
		return FMath::Clamp(Definition.TurnMontageMinAngle, 1.f, WarpMinAngle);
	}

	float GetEaseScale(const UknightMonsterDefinition& Definition, const UAnimMontage& Montage, const float Position)
	{
		const float MinRate = FMath::Clamp(Definition.TurnEaseMinRate, 0.05f, 1.f);
		auto Ease = [MinRate](const float Time, const float Window)
		{
			return Window > 0.f ? FMath::Lerp(MinRate, 1.f, FMath::SmoothStep(0.f, 1.f, Time / Window)) : 1.f;
		};
		const float Remaining = FMath::Max(0.f, Montage.GetPlayLength() - Position);
		return FMath::Min(Ease(FMath::Max(0.f, Position), Definition.TurnEaseInTime), Ease(Remaining, Definition.TurnEaseOutTime));
	}

	UAnimMontage* StartTurnMontage(AknightMonsterCharacterBase& Monster, const float Delta, const float MinAngle)
	{
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		UknightMonsterMovementComponent* const Movement = Monster.GetMonsterMovementComponent();
		UMotionWarpingComponent* const MotionWarping = Monster.FindComponentByClass<UMotionWarpingComponent>();
		UAnimInstance* const AnimInstance = Monster.GetMesh() ? Monster.GetMesh()->GetAnimInstance() : nullptr;
		const UAbilitySystemComponent* const ASC = Monster.GetAbilitySystemComponent();
		// 문턱 공격 사이에 AI 회전 몽타주가 공격과 같은 슬롯을 다시 차지하지 않게 한다.
		if (!Definition || !Movement || !MotionWarping || !AnimInstance || Movement->IsMovementLocked()
			|| Monster.IsAttackBlockedByEnrageThreshold(nullptr)
			|| (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Aiming))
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
		const float Turn = FMath::Sign(Delta) * FMath::Clamp(FMath::Abs(Delta), GetWarpMinAngle(*Definition), Definition->TurnMontageMaxAngle);
		const float PlayRate = GetPlayRate(*Definition, Turn, Movement->GetTurnScale());
		if (PlayRate <= UE_KINDA_SMALL_NUMBER || AnimInstance->Montage_Play(Montage, PlayRate * GetEaseScale(*Definition, *Montage, 0.f)) <= 0.f)
		{
			return nullptr;
		}
		// 처음·끝 감속은 이동 컴포넌트가 매 틱 몽타주 위치를 보고 적용한다.
		Movement->SetTurnMontage(Montage, PlayRate);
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

	bool IsTurnMontageInAttackExit(const AknightMonsterCharacterBase& Monster, const UAnimMontage* Montage)
	{
		const UknightMonsterDefinition* const Definition = Monster.GetMonsterDefinition();
		if (!Definition || Definition->TurnMontageAttackExitTime <= 0.f || !Montage)
		{
			return false;
		}
		const UAnimInstance* const AnimInstance = Monster.GetMesh() ? Monster.GetMesh()->GetAnimInstance() : nullptr;
		const FAnimMontageInstance* const MontageInstance = AnimInstance ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr;
		return MontageInstance && !MontageInstance->IsStopped()
			&& MontageInstance->GetPosition() >= Montage->GetPlayLength() - Definition->TurnMontageAttackExitTime;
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
			? FMath::Clamp(Turn, -MaxAngle, -GetWarpMinAngle(*Definition))
			: FMath::Clamp(Turn, GetWarpMinAngle(*Definition), MaxAngle);
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, Monster.GetActorLocation(), FRotator(0.f, TurnStartYaw + Turn, 0.f));

		// 돌 각도가 바뀌면 재생 속도도 다시 맞춘다(처음·끝 감속은 이동 컴포넌트가 곱한다).
		if (UknightMonsterMovementComponent* const Movement = Monster.GetMonsterMovementComponent())
		{
			Movement->SetTurnMontage(&Montage, GetPlayRate(*Definition, Turn, Movement->GetTurnScale()));
		}
		return Turn;
	}
}
