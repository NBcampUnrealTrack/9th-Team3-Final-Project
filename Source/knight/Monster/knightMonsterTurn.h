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

	/** 회전 몽타주 애니메이션이 원래 도는 각도. */
	constexpr float MontageTurnAngle = 90.f;

	/** 회전 몽타주 재생 속도. 회전 구간 동안 Turn(도)을 돌 때 TurnMontageMaxSpeed를 넘지 않게 늦추고, TurnScale(탈진)을 곱한다. */
	KNIGHT_API float GetPlayRate(const UknightMonsterDefinition& Definition, float Turn, float TurnScale);

	/** 회전 몽타주가 워프로 줄여 도는 최소 각도. 보통 WarpMinAngle, 몬스터 정의의 TurnMontageMinAngle이 더 작으면 그 값. */
	KNIGHT_API float GetWarpMinAngle(const UknightMonsterDefinition& Definition);

	/**
	 * 몽타주 위치(Position, 초)에서 재생 속도에 곱할 값. 처음 TurnEaseInTime과 끝 TurnEaseOutTime 동안 TurnEaseMinRate에서 1까지
	 * 부드럽게 바뀌고, 그 사이는 1이다.
	 */
	KNIGHT_API float GetEaseScale(const UknightMonsterDefinition& Definition, const UAnimMontage& Montage, float Position);

	/**
	 * 지금 바라보는 방향에서 Delta(도, 음수 = 왼쪽)만큼 도는 회전 몽타주를 재생하고, 회전 구간의 회전량을 Delta에 맞추는 워프를 건다.
	 * 몬스터 정의에 그쪽 몽타주가 없거나, Delta가 MinAngle(음수면 TurnMontageMinAngle)보다 작거나, 이동이 잠겨 있으면 재생하지 않고 nullptr.
	 * 도는 동안 목표가 바뀌면 UpdateTurnWarp로 맞춘다.
	 */
	KNIGHT_API UAnimMontage* StartTurnMontage(AknightMonsterCharacterBase& Monster, float Delta, float MinAngle = -1.f);

	/** StartTurnMontage로 시작한 Montage가 아직 도는 중인가. 블렌드 아웃에 들어가면 끝난 것으로 본다(정지 동작의 꼬리는 기다리지 않는다). */
	KNIGHT_API bool IsTurnMontagePlaying(const AknightMonsterCharacterBase& Monster, const UAnimMontage* Montage);
	/** 회전 몽타주가 끝 TurnMontageAttackExitTime 안에 들어와, 남은 정지 동작을 공격에 넘겨도 되는가. 그 값이 0이면 항상 false. */
	KNIGHT_API bool IsTurnMontageInAttackExit(const AknightMonsterCharacterBase& Monster, const UAnimMontage* Montage);

	/**
	 * 도는 동안 바라볼 방향(FacingYaw, 월드)이 바뀌면 워프 목표와 재생 속도를 다시 맞추고, 새 회전량(TurnStartYaw 기준)을 돌려준다.
	 * 몽타주 방향과 최대 각도는 넘지 않는다. 각도는 직전 회전량(TurnAmount)에서 이어서 재야 바로 뒤를 지날 때
	 * +179°가 -179°로 바뀌어 반대 방향 최솟값으로 잘리는 일이 없다.
	 */
	KNIGHT_API float UpdateTurnWarp(AknightMonsterCharacterBase& Monster, const UAnimMontage& Montage, float FacingYaw, float TurnStartYaw, float TurnAmount);
}
