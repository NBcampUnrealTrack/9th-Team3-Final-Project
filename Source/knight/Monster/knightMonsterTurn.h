#pragma once

#include "CoreMinimal.h"

class AknightMonsterCharacterBase;
class UAnimMontage;
class UknightMonsterDefinition;

/**
 * 제자리 회전 몽타주(몬스터 정의의 TurnLeft/RightMontage) 재생 도우미. 공격 전 조준(Knight Face Target)과
 * 걸어서 출발할 때의 회전(UknightMonsterMovementComponent, bTurnMontageBeforeMove)이 같이 쓴다.
 */
namespace knightMonsterTurn
{
	/** 회전 몽타주의 회전을 실제 각도에 맞추는 MotionWarping 목표 이름. */
	KNIGHT_API extern const FName WarpTargetName;

	/** 타깃이 반대편으로 넘어가도 회전 몽타주가 이 각도보다 덜 돌지는 않는다(발 디딤과 회전이 크게 어긋나지 않게). */
	constexpr float WarpMinAngle = 30.f;

	/** 회전 몽타주 재생 속도. 회전 구간 동안 Turn(도)을 돌 때 TurnMontageMaxSpeed를 넘지 않게 늦추고, TurnScale(탈진)을 곱한다. */
	KNIGHT_API float GetPlayRate(const UknightMonsterDefinition& Definition, float Turn, float TurnScale);

	/**
	 * 지금 바라보는 방향에서 Delta(도, 음수 = 왼쪽)만큼 도는 회전 몽타주를 재생하고, 회전 구간의 회전량을 Delta에 맞추는 워프를 건다.
	 * 몬스터 정의에 그쪽 몽타주가 없거나, Delta가 TurnMontageMinAngle보다 작거나, 이동이 잠겨 있으면 재생하지 않고 nullptr.
	 * 도는 동안 목표가 바뀌면 WarpTargetName 목표를 다시 넣고 재생 속도를 GetPlayRate로 맞춘다.
	 */
	KNIGHT_API UAnimMontage* StartTurnMontage(AknightMonsterCharacterBase& Monster, float Delta);
}
