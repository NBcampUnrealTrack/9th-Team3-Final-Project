#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightMonsterCrystalSubsystem.generated.h"

class AknightMonsterCrystal;

DECLARE_MULTICAST_DELEGATE_OneParam(FknightCrystalHint, const FText& /*Line*/);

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

	/** 결정 안내 문구를 한 판에 한 번만 보낸다. 같은 문구는 다시 보내지 않는다. */
	void ShowHintOnce(const FText& Line);

	const TArray<TWeakObjectPtr<AknightMonsterCrystal>>& GetCrystals() const { return Crystals; }

	/** HUD 메시지 로그가 받아 [AI] 줄로 띄운다. */
	FknightCrystalHint OnHint;

private:
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Crystals;
	TSet<FString> ShownHints;
};
