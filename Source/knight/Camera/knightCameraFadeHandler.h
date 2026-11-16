#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "UObject/Object.h"
#include "knightCameraFadeHandler.generated.h"

class APlayerController;
class UMaterialParameterCollection;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class EknightCameraFadeMode : uint8
{
	/**
	 * Writes an opacity (FadedOpacity..1) to each occluding primitive's custom primitive data under
	 * FadeParameterName. The material turns it into a dithered opacity mask. Needs material support;
	 * shadows and collision are unaffected.
	 */
	DitherFade,
	/**
	 * Removes occluding primitives from this player's view only (APlayerController::HiddenPrimitiveComponents).
	 * Works with any material, but pops instead of fading.
	 */
	HideFromView
};

/**
 * Fades or hides what stands between the camera and the Knight: monsters (ITargetableInterface actors)
 * and anything tagged FadeTag. The occlusion handler keeps the camera out of walls; this one handles the
 * things the camera is allowed to pass through or behind.
 *
 * Optionally writes CameraLocation / PivotLocation / OcclusionAmount to a material parameter collection,
 * so materials can cut a soft hole along the camera-to-Knight line instead of fading a whole giant monster.
 */
UCLASS(EditInlineNew, DefaultToInstanced)
class KNIGHT_API UknightCameraFadeHandler : public UObject
{
	GENERATED_BODY()

public:
	void UpdateFade(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation, float DeltaTime);

	/** Restores every faded or hidden primitive (camera removed, view target changed). */
	void RestoreAll();

protected:
	UPROPERTY(EditAnywhere, Category="Fade")
	EknightCameraFadeMode FadeMode = EknightCameraFadeMode::DitherFade;

	/** Fade monsters and other lock-on targets. */
	UPROPERTY(EditAnywhere, Category="Fade")
	bool bFadeTargetableActors = true;

	/** Actors or components with this tag also fade (large props, trees). */
	UPROPERTY(EditAnywhere, Category="Fade")
	FName FadeTag = TEXT("CameraFade");

	UPROPERTY(EditAnywhere, Category="Fade")
	TArray<TEnumAsByte<EObjectTypeQuery>> FadeObjectTypes;

	/** Radius of the sweep from the camera to the Knight. */
	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=1, Units="cm"))
	float ProbeRadius = 40.f;

	/** Tagged props this close to the camera fade too, which covers the camera ending up inside a mesh. */
	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=0, Units="cm"))
	float CameraProximityRadius = 150.f;

	/**
	 * 몬스터(타깃 가능한 액터)는 화면에서 기사를 실제로 가릴 때만 흐린다: 카메라에서 기사 몸의 표본 5곳(머리·가슴·발·좌우)으로 그은 선 중
	 * 이 개수 이상을 몬스터 메시의 피격 바디(MonsterBlockObjectTypes)가 가려야 한다. 몬스터 근처로 가기만 해도 흐려지던 것을 막는다.
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Monster", meta=(ClampMin=1, ClampMax=5))
	int32 MinBlockedSamples = 3;

	/** 표본 선을 막는지 볼 몬스터 쪽 오브젝트 타입. 이동 캡슐(Pawn)은 몸보다 훨씬 커서 넣지 않는다. */
	UPROPERTY(EditAnywhere, Category="Fade|Monster")
	TArray<TEnumAsByte<EObjectTypeQuery>> MonsterBlockObjectTypes;

	/**
	 * 0보다 크면 카메라 둘레 이 반경이 몬스터 피격 바디에 겹칠 때 표본과 상관없이 가린 것으로 본다.
	 * 피격 바디가 보이는 몸보다 통통해서 배 밑에 카메라가 들어가기만 해도 걸렸기 때문에 기본은 끈다.
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Monster", meta=(ClampMin=0, Units="cm"))
	float MonsterCameraInsideRadius = 0.f;

	/** 이 시간 동안 계속 가려야 흐려지기 시작한다(스치듯 지나가는 다리에 깜빡이지 않게). */
	UPROPERTY(EditAnywhere, Category="Fade|Monster", meta=(ClampMin=0, Units="s"))
	float MonsterFadeDelay = 0.15f;

	/** 가림이 풀린 뒤 이 시간이 지나야 되돌린다. */
	UPROPERTY(EditAnywhere, Category="Fade|Monster", meta=(ClampMin=0, Units="s"))
	float MonsterClearDelay = 0.3f;

	/** Opacity of a fully faded primitive (DitherFade). */
	UPROPERTY(EditAnywhere, Category="Fade|Dither", meta=(ClampMin=0, ClampMax=1))
	float FadedOpacity = 0.25f;

	/**
	 * 머티리얼이 읽는 커스텀 프리미티브 데이터 파라미터. 값은 불투명도가 아니라 페이드 정도(0 = 그대로, 1 = 다 지움, 1 - 불투명도)다.
	 * 한 번도 쓰지 않은 프리미티브는 커스텀 프리미티브 데이터가 0으로 읽혀서, 불투명도로 두면 페이드를 거치지 않은 몬스터가 통째로 사라진다.
	 * 머티리얼 쪽: OpacityMask = ShadowPassSwitch(Default = DitherTemporalAA(1 - CameraFadeAmount), Shadow = 1), 블렌드 모드 Masked.
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Dither")
	FName FadeParameterName = TEXT("CameraFadeAmount");

	UPROPERTY(EditAnywhere, Category="Fade|Dither", meta=(ClampMin=0))
	float FadeOutSpeed = 10.f;

	UPROPERTY(EditAnywhere, Category="Fade|Dither", meta=(ClampMin=0))
	float FadeInSpeed = 4.f;

	/** Optional. Receives vectors CameraLocation, PivotLocation and scalar OcclusionAmount (0..1). */
	UPROPERTY(EditAnywhere, Category="Fade|Material Collection")
	TObjectPtr<UMaterialParameterCollection> OcclusionParameterCollection;

public:
	UknightCameraFadeHandler();

private:
	void GatherOccluders(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation,
		TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders) const;
	/** 지금 기사를 가리는 몬스터(MinBlockedSamples 이상, 또는 카메라가 몸 안). */
	void GatherCoveringMonsters(const AActor* ViewOwner, const FVector& CameraLocation, TSet<AActor*>& OutMonsters) const;
	/** 몬스터별 가림 지연(MonsterFadeDelay·MonsterClearDelay)을 거쳐 흐릴 몬스터의 보이는 프리미티브를 OutOccluders에 넣는다. */
	void UpdateMonsterCover(const TSet<AActor*>& Covering, float DeltaTime, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders);
	bool ShouldFade(const AActor* Actor, const UPrimitiveComponent* Component, const AActor* ViewOwner) const;
	void ApplyOpacity(UPrimitiveComponent* Component, float Opacity) const;
	void SetHiddenFromView(UPrimitiveComponent* Component, bool bHidden);
	void UpdateParameterCollection(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation, float DeltaTime);

	/** Current opacity per primitive this handler has touched. */
	TMap<TWeakObjectPtr<UPrimitiveComponent>, float> FadedComponents;
	TWeakObjectPtr<APlayerController> ViewController;

	struct FMonsterCover
	{
		float CoveredTime = 0.f;
		float ClearTime = 0.f;
		bool bFading = false;
	};
	TMap<TWeakObjectPtr<AActor>, FMonsterCover> MonsterCover;

	float OcclusionAmount = 0.f;
	bool bAnyOccluder = false;
};
