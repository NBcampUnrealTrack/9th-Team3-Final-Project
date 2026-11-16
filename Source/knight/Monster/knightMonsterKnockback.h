#pragma once

#include "CoreMinimal.h"

/**
 * 몬스터 돌진·몸통 박치기에 맞은 대상을 몬스터 진행 경로 밖(대상이 있던 쪽 옆)으로 날려 보낸다.
 * 앞쪽 성분을 크게 주면 대상이 달려오는 머리와 같은 속도로 밀려 몸 앞에 붙어 끌려가 보이므로 옆으로 주로 민다.
 * 세기가 약해도(가드) 몬스터 몸 옆(두 캡슐 반지름 + SideMargin)까지는 밀어 낸다. 한쪽이 벽에 막히면 반대쪽으로
 * 한 번 바꾸고, 남은 시간 안에 경로를 건너 반대쪽 몸 옆까지 가도록 옆 속도를 올린다.
 *
 * 플레이어 피격 몽타주의 루트 모션이 캐릭터 무브먼트의 속도(LaunchCharacter, 루트 모션 소스)보다 우선하므로
 * 위치를 직접 옮긴다. 쓰는 쪽이 Start 뒤 매 틱 Tick을 부른다.
 *
 * 속도는 런치처럼 처음에 세게 튀어 나갔다가 마찰로 점점 느려진다(DecayExponent). 밀리는 총 거리는 Speed x Time으로 같다.
 */
struct FknightMonsterKnockback
{
	void Start(const AActor& Monster, AActor& Target, float Speed, float Time);
	/** 몬스터 중심에서 대상 쪽 바깥으로 곧장 날린다(돌풍·충격파). 벽에 막혀도 방향을 바꾸지 않는다. */
	void StartAway(const AActor& Monster, AActor& Target, float Speed, float Time);
	/** 정한 수평 방향으로 곧장 날린다(던진 바위처럼 몬스터 몸이 아닌 것에서 밀려날 때). Source는 로그와 기준용이다. */
	void StartDirection(const AActor& Source, AActor& Target, const FVector& Direction, float Speed, float Time);
	bool IsActive() const { return Remaining > 0.f && Actor.IsValid(); }
	void Tick(float DeltaTime);
	void Reset() { Remaining = 0.f; }

private:
	/** 감속 곡선 v(t) = v0 x (1 - t / T)^n의 n. 0이면 일정한 속도, 클수록 초반에 더 세게 튀고 끝이 길게 미끄러진다. */
	static constexpr float DecayExponent = 2.f;

	/** 지금 감속 곡선에서 지난 시간 비율만큼 이미 간 거리 비율(0~1). */
	float GetTravelFraction(float Time) const;

	TWeakObjectPtr<const AActor> SourceMonster;
	TWeakObjectPtr<AActor> Actor;
	FVector Velocity = FVector::ZeroVector;
	FVector Side = FVector::ZeroVector;
	/** 몬스터 중심선에서 대상이 벗어나야 하는 옆 거리. */
	float Clearance = 0.f;
	float Remaining = 0.f;
	/** 지금 감속 곡선의 길이와 지난 시간. Velocity는 이 구간의 평균 속도다. */
	float Duration = 0.f;
	float Elapsed = 0.f;
	bool bFlipped = false;
};
