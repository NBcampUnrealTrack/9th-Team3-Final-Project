#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "KnightCombatHaptics.generated.h"

class APlayerController;
class UForceFeedbackEffect;

/** These indices are stored in the combat haptics profile. Append new events before Count. */
UENUM(BlueprintType)
enum class EKnightHapticEvent : uint8
{
	Light1H1, Light2H1, Light1H2, Light2H2, Light1H3, Light2H3, Light1H4, Light2H4,
	Charge1H, Charge2H,
	Run1H, Run2H, Lunge1H, Lunge2H, Jump1H, Jump2H, Plunge1H, Plunge2H, Counter1H, Counter2H,
	Danjeol1H, Danjeol2H, Janyeol1H, Janyeol2H, Janhyang1H, Janhyang2H, Heukgwan1H, Heukgwan2H,
	Damaged, Guarded, Parried,
	Count UMETA(Hidden)
};

UENUM(BlueprintType)
enum class EKnightHapticPattern : uint8
{
	Pulse UMETA(DisplayName="짧은 충격"),
	DoublePulse UMETA(DisplayName="두 번 울림"),
	HeavyImpact UMETA(DisplayName="묵직한 충격"),
	Sweep UMETA(DisplayName="점점 강해짐"),
	Rumble UMETA(DisplayName="지속 떨림")
};

USTRUCT(BlueprintType)
struct KNIGHTCOMBATHAPTICSRUNTIME_API FKnightHapticSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics")
	EKnightHapticPattern Pattern = EKnightHapticPattern::Pulse;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", ClampMax="1"))
	float Strength = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", Units="s"))
	float Duration = 0.12f;

	/** Strength of an uncharged release. Only used by Charge1H and Charge2H. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Haptics", meta=(ClampMin="0", ClampMax="1"))
	float MinStrength = 0.f;
};

UCLASS(BlueprintType)
class KNIGHTCOMBATHAPTICSRUNTIME_API UKnightHapticProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UKnightHapticProfile();

	UPROPERTY(EditAnywhere, EditFixedSize, BlueprintReadOnly, Category="Haptics")
	TArray<FKnightHapticSettings> Entries;
};

struct KNIGHTCOMBATHAPTICSRUNTIME_API FKnightCombatHaptics
{
	/** Returns the project's authored profile, or nullptr when it cannot be found. */
	static UKnightHapticProfile* LoadProfile();

	/** Builds a one-shot effect. Zero strength or duration mutes this event. */
	static UForceFeedbackEffect* MakeEffect(UObject* Outer, const FKnightHapticSettings& Settings,
		EKnightHapticEvent Event, float ChargeAlpha = 1.f);

	static void Play(APlayerController* Controller, EKnightHapticEvent Event, float ChargeAlpha = 1.f);
};
