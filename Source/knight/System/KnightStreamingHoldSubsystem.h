#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "LoadingProcessInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "KnightStreamingHoldSubsystem.generated.h"

class AActor;

/**
 * 맵에 들어간 뒤 텍스처·메시가 늦게 입혀지는 모습을 가리는 공통 로딩 대기.
 *
 * 하는 일
 *  - 게임 월드(패키지 게임·PIE)마다 하나 생긴다. 맵이 시작되면(OnWorldBeginPlay) CommonLoadingScreen에 로딩 처리기로 등록해
 *    준비가 끝날 때까지 로딩 화면을 붙잡는다.
 *  - 대기하는 동안 월드의 캐릭터(플레이어·정비소 메뉴 나이트·몬스터)의 모든 메시 컴포넌트(파츠 포함)에
 *    텍스처·메시 LOD 미리 올리기를 요청한다. 나중에 생긴 플레이어 폰도 대기 중이면 같이 요청한다.
 *  - 준비 = 요청한 해상도와 올라온 해상도가 다른 텍스처·메시 0 · 비동기 패키지 로딩 0 · (에디터) 셰이더 컴파일 0 이
 *    StableTime 동안 계속 유지될 때. 대기 중엔 0.25초마다 스트리밍 판단을 처음부터 다시 돌려 아직 안 센 것이 없게 한다.
 *  - 준비되거나 MaxTime이 지나면 처리기 등록을 풀고 아무것도 하지 않는다(플레이 중 비용 없음).
 *  - 레이드의 기존 대기(AknightRaidGameMode::TickLoadingHold)는 그대로 두고 그 위에 같이 붙는다.
 *
 * 조정 값(콘솔 변수, 바뀔 수 있는 값)
 *  - knight.Loading.StreamingHold      0이면 끔(기본 1)
 *  - knight.Loading.MinHoldTime        최소 대기 초(기본 0.3)
 *  - knight.Loading.StableTime         준비 상태가 이만큼 계속돼야 닫음(기본 0.5초)
 *  - knight.Loading.MaxHoldTime        이 시간이 지나면 준비 안 돼도 닫음(기본 10초)
 *  - knight.Loading.PrestreamSeconds   미리 올린 텍스처·LOD를 붙잡아 두는 시간(기본 15초)
 */
UCLASS()
class KNIGHT_API UKnightStreamingHoldSubsystem : public UWorldSubsystem, public ILoadingProcessInterface
{
	GENERATED_BODY()

public:
	//~ UWorldSubsystem
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	//~ ILoadingProcessInterface
	virtual bool ShouldShowLoadingScreen(FString& OutReason) const override;

	/** 아직 로딩 화면을 붙잡고 있는지. */
	bool IsHolding() const { return bHolding; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** 매 프레임: 새 캐릭터 미리 올리기 + 준비 판정. false를 돌려주면 티커가 빠진다. */
	bool TickHold(float DeltaTime);

	/** 아직 요청 안 한 캐릭터의 메시에 미리 올리기를 요청한다. 새로 요청했으면 true. */
	bool PrestreamNewCharacters();

	/** 등록을 풀고 대기를 끝낸다. */
	void ReleaseHold(bool bReady, int32 InFlight, int32 AsyncPackages, int32 ShaderJobs);

	bool bHolding = false;
	double HoldStartTime = 0.0;

	/** 준비 상태가 시작된 시각(음수면 아직 준비 안 됨). */
	double ReadySince = -1.0;

	/** 마지막으로 스트리밍 판단을 처음부터 다시 돌린 시각. 0이면 다음 틱에 바로 돌린다. */
	double LastFullUpdateTime = 0.0;

	/** 대기 중 가장 많았던 미완료 스트리밍 수(로그용). */
	int32 MaxInFlightSeen = 0;

	/** 스트리밍 판단을 처음부터 다시 돌리는 간격(초). 로딩 화면 동안만. */
	static constexpr double FullUpdateInterval = 0.25;

	FTSTicker::FDelegateHandle HoldTicker;

	TSet<TWeakObjectPtr<AActor>> PrestreamedActors;
};
