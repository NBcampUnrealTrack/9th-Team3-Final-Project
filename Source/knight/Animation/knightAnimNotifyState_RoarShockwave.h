#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "KnightCombatHaptics.h"
#include "knightAnimNotifyState_RoarShockwave.generated.h"

/**
 * 포효 구간. 구간 동안 플레이어 화면에 몬스터 위치에서 퍼지는 파동(왜곡, 색수차, 지글거림, 약한 흔들림)을 일정 간격으로 내보낸다.
 *
 * 파동 횟수는 구간 길이로 정해진다(간격은 UknightCameraModifier_RoarShockwave 기본값 0.4초, 구간이 열리면 첫 파동이 바로 나간다). 포효 소리가 실제로 나는 부분에만 깐다.
 * 파동 사이에 쉬는 틈을 두려면 0.4초보다 짧은 구간을 띄엄띄엄 여러 개 깐다(구간 하나 = 파동 하나).
 * 몽타주가 끊기면 NotifyEnd가 불려서 새 파동은 멈추고, 이미 나간 파동은 마저 퍼진다.
 */
UCLASS(meta=(DisplayName="Knight Roar Shockwave"))
class KNIGHT_API UknightAnimNotifyState_RoarShockwave : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 이 포효 구간이 시작될 때 한 번 재생할 패드 진동. */
	UPROPERTY(EditAnywhere, Category="Haptics")
	EKnightHapticEvent HapticEvent = EKnightHapticEvent::Count;

	/** 파동이 시작되는 소켓(보통 머리). 없으면 메시 중심에서 시작한다. */
	UPROPERTY(EditAnywhere, Category="Roar")
	FName Socket = TEXT("head");

	/** 파동 고리를 내보낸다. 끄면 화면 일렁임과 약한 흔들림만 남는다. */
	UPROPERTY(EditAnywhere, Category="Roar")
	bool bPulses = true;

	/** 파동 고리·지글거림·흔들림의 세기 배율(1 = 기본). 몸집이 큰 몬스터가 화면을 너무 흔들 때 낮춘다. */
	UPROPERTY(EditAnywhere, Category="Roar", meta=(ClampMin=0, ClampMax=2))
	float Strength = 1.f;

	/** 화면 전체가 천천히 일렁이는 세기(1 = 기본). 0이면 일렁임 없음. */
	UPROPERTY(EditAnywhere, Category="Roar", meta=(ClampMin=0, ClampMax=3))
	float Wiggle = 0.f;

	/** 구간 동안 화면 색이 TintColor 쪽으로 가라앉는 정도(0~1, 분노 진입). 0이면 색 변화 없음. */
	UPROPERTY(EditAnywhere, Category="Roar", meta=(ClampMin=0, ClampMax=1))
	float Tint = 0.f;

	UPROPERTY(EditAnywhere, Category="Roar", meta=(EditCondition="Tint > 0"))
	FLinearColor TintColor = FLinearColor(1.f, 0.22f, 0.15f);

	/** 구간 동안 화면이 몬스터 쪽으로 빨려 드는 세기(1 = 기본, 흑관 궁극기 모으기). 0이면 없음. 구간이 끝나면 바로 풀린다. */
	UPROPERTY(EditAnywhere, Category="Roar|Pull", meta=(ClampMin=0, ClampMax=3))
	float Pull = 0.f;

	/** 빨려 드는 효과가 닿는 거리(cm, 수평). 이 밖에서는 10 m에 걸쳐 사라진다. 기술의 피해 범위에 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Roar|Pull", meta=(ClampMin=0, Units="cm", EditCondition="Pull > 0"))
	float PullRadius = 4500.f;

	/** 빨려 드는 효과가 최대가 되기까지의 시간(초). 모으는 동안 점점 세지게 구간 길이에 가깝게 둔다. */
	UPROPERTY(EditAnywhere, Category="Roar|Pull", meta=(ClampMin=0.01, Units="s", EditCondition="Pull > 0"))
	float PullRiseTime = 5.f;
};
