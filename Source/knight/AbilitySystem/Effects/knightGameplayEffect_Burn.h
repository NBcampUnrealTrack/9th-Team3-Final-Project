#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "knightGameplayEffect_Burn.generated.h"

/**
 * 화상: 일정 시간 동안 주기마다 피해(Damage 메타 속성)를 준다. 방어력·가드 계산 없이 체력만 깎고, 지속 효과의 피해라
 * 피격 반응(움찔)은 일으키지 않는다(UknightHitReactionComponent). 다시 걸리면 겹치지 않고 남은 시간만 처음부터 센다.
 * 몬스터 영역 공격의 HitTargetEffect로 쓴다(잔열 브레스). 값은 블루프린트 하위 클래스에서 조정한다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_Burn : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_Burn(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 켜면 이 화상으로는 체력이 1 아래로 내려가지 않는다(죽지 않음, UknightCoreAttributeSet). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Burn")
	bool bNonLethal = false;

	/**
	 * 켜면 남은 체력 비율이 낮을수록 이 화상 피해를 줄인다: 피해 x Lerp(MinHealthScale, 1, 남은 체력/최대 체력).
	 * 예) MinHealthScale 0.2면 체력이 가득일 때 1배, 절반이면 0.6배, 거의 없으면 0.2배(UknightCoreAttributeSet). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Burn")
	bool bScaleByRemainingHealth = false;
	UPROPERTY(EditDefaultsOnly, Category="Burn", meta=(ClampMin=0, ClampMax=1, EditCondition="bScaleByRemainingHealth"))
	float MinHealthScale = 0.2f;

	/**
	 * 처음 걸릴 때 파일럿 화상 경고(UknightUISettings BurnWarningVoice, "기체 표면 과열")를 낸다. 불이 아닌 지속 피해(흑관 가루 오라)는
	 * 자기 안내가 따로 있어 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Burn")
	bool bAnnounceBurnWarning = true;
};

/**
 * 잔열 노심 폭주의 약한 화상(익은 땅·작은 원 파동). 브레스 화상과 같은 방식이지만 더 약하다:
 * 2초 동안 0.5초마다 0.7(머무는 동안 계속 다시 걸려 초당 약 1.4). 지대에 머문다고 클리어를 못 할 만큼 세지 않게.
 * 값은 블루프린트 하위 클래스에서 조정한다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_CoreHeatBurn : public UknightGameplayEffect_Burn
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_CoreHeatBurn(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 잔열 노심 폭주 화염지대 화상: 노심 화상보다 조금 약하고(0.5초마다 0.5, 머무는 동안 초당 약 1.0) 죽이지는 않는다(체력 1에서 멈춤).
 * 남은 체력이 적을수록 약해진다(체력 절반이면 0.6배, 거의 없으면 0.2배). 화염지대에 오래 머물러 패턴을 보다 죽지 않게. 값은 블루프린트 하위 클래스에서 조정한다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_CoreZoneBurn : public UknightGameplayEffect_CoreHeatBurn
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_CoreZoneBurn(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

