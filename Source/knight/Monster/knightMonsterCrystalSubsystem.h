#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightMonsterCrystalSubsystem.generated.h"

class AknightMonsterCrystal;

class USoundBase;

enum class EknightCrystalHint : uint8
{
	Absorb,
	Deflect,
	/** 분노 가루 오라에서 오염 게이지가 처음 차기 시작함. */
	AuraContamination
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FknightCrystalHint, const FText&, const TSoftObjectPtr<USoundBase>&);

/**
 * 맵에 놓인 결정(AknightMonsterCrystal)을 모아 둔다. 범위 공격의 엄폐 판정(공격 중심과 대상 사이에 결정이 있는가)과
 * 결정 안내 문구(HUD 메시지 로그의 [AI] 한 줄)를 맡는다.
 */
UCLASS()
class KNIGHT_API UknightMonsterCrystalSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(AknightMonsterCrystal* Crystal);
	void Unregister(AknightMonsterCrystal* Crystal);

	/**
	 * 위에서 본(수평) From → To 선분을 가로막는 결정을 모은다. 결정이 선분의 양 끝 사이에 있고, 선분까지 거리가 결정의 엄폐 반경
	 * 안이면 막는다. 높이는 보지 않는다(보스가 떠 있어도 땅의 결정 뒤는 안전하다). 막는 결정이 있으면 true.
	 */
	bool FindCoveringCrystals(const FVector& From, const FVector& To, TArray<AknightMonsterCrystal*>& OutCrystals) const;

	/** 브레스 불길 굵기의 절반. 불길이 멈춰 보이는 자리와 피해가 막히는 자리가 같도록 두 판정이 같은 값을 쓴다. */
	static constexpr float FlameHeightMargin = 300.f;

	/**
	 * From에서 Direction(단위 벡터)으로 MaxDistance까지 뻗은 선이 처음 닿는 엄폐 결정을 찾는다. 브레스 불길을 결정 앞에서 멈출 때 쓴다.
	 * 기준은 FindCoveringCrystals와 같다(위에서 본 선과 엄폐 반경). 다만 닿는 지점에서 선이 결정 꼭대기보다 HeightMargin 넘게 높으면
	 * 넘어간 것으로 본다(HeightMargin은 불길 굵기의 절반: 중심선이 꼭대기 위로 지나가도 불길 아래쪽은 결정에 닿는다).
	 * OutDistance는 From에서 닿는 지점까지 거리, OutNormal은 닿은 면이 바라보는 수평 방향. 없으면 nullptr.
	 */
	AknightMonsterCrystal* FindFirstCrystalAlong(const FVector& From, const FVector& Direction, float MaxDistance, float HeightMargin, float& OutDistance, FVector& OutNormal) const;

	/** 결정 안내를 종류별로 한 판에 한 번만 보낸다. */
	void ShowHintOnce(EknightCrystalHint Hint, const FText& Line, const TSoftObjectPtr<USoundBase>& Voice);

	const TArray<TWeakObjectPtr<AknightMonsterCrystal>>& GetCrystals() const { return Crystals; }

	/** HUD 메시지 로그가 받아 [AI] 줄로 띄운다. */
	FknightCrystalHint OnHint;

private:
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Crystals;
	TSet<EknightCrystalHint> ShownHints;
};
