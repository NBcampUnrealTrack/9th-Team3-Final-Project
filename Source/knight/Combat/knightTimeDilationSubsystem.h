#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightTimeDilationSubsystem.generated.h"

/**
 * 전체 게임 속도(Global Time Dilation)를 잠깐 늦추는 연출을 한곳에서 관리한다(패링 성공, 플레이어 피격 슬로).
 *
 * 요청마다 따로 타이머로 1.0에 되돌리면, 겹쳤을 때 먼저 끝난 요청이 나중 요청의 슬로를 끊었다.
 * 여기서는 살아 있는 요청 중 가장 느린 값을 적용하고, 모두 끝나면 시작하기 전 값으로 되돌린다.
 * 길이는 실제 시간 기준이라 슬로 세기와 상관없이 같다.
 */
UCLASS()
class KNIGHT_API UknightTimeDilationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Dilation(0..1, 작을수록 느림)으로 RealDuration(실제 시간, 초) 동안 늦춘다. */
	static void RequestSlowMotion(const UObject* WorldContext, float Dilation, float RealDuration);

	void AddRequest(float Dilation, float RealDuration);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FRequest
	{
		float Dilation = 1.f;
		double EndRealTime = 0.0;
	};

	/** 끝난 요청을 지우고 남은 것 중 가장 느린 값을 적용한다. 남은 것이 없으면 원래 값으로 되돌린다. */
	void Refresh();

	TArray<FRequest> Requests;
	/** 슬로를 걸기 전의 게임 속도. */
	float BaseDilation = 1.f;
	bool bApplied = false;
};
