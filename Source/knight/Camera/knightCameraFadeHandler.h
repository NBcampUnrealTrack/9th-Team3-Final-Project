#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "UObject/Object.h"
#include "knightCameraFadeHandler.generated.h"

class APlayerController;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class EknightCameraFadeMode : uint8
{
	/**
	 * Writes a fade amount (0 = fully visible .. 1 - FadedOpacity) to each occluding primitive's custom primitive
	 * data under FadeParameterName. The material turns it into a dithered opacity mask (MF_Knight_CameraFade).
	 * Needs material support; shadows and collision are unaffected.
	 */
	DitherFade,
	/**
	 * Removes occluding primitives from this player's view only (APlayerController::HiddenPrimitiveComponents).
	 * Works with any material, but pops instead of fading.
	 */
	HideFromView,
	/**
	 * 가리는 스태틱 메시의 머티리얼을 잠깐 반투명 유령 머티리얼(GhostMaterial)로 바꾼다. 원래 머티리얼은 손대지 않고,
	 * 가림이 끝나면 되돌린다. 바위 윤곽(가장자리가 진한 반투명)이 남아 '무언가 있다'는 느낌을 준다.
	 * 디더는 점무늬로 뚫려 바위가 그냥 사라진 것처럼 보였다. 몬스터(스켈레탈)는 이 모드에서도 DitherFade 값만 쓴다.
	 */
	GhostMaterial
};

/** 유령 머티리얼로 바꾼 메시 하나(원래 머티리얼을 되돌리려고 기억한다). */
USTRUCT()
struct FknightCameraGhostedMesh
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<UPrimitiveComponent> Component;

	/** 바꾸기 전 각 칸에 보이던 머티리얼(되돌릴 때 그대로 다시 넣는다). */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> OriginalOverrides;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Ghost;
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

	/**
	 * 카메라가 뚫고 지나가도 되는(당겨지지 않고 반투명해지는) 바위·지형 메시인지.
	 * 스태틱 메시이고, 크기가 MaxStaticFadeRadius 이하일 때(DitherFade 모드면 모든 머티리얼이 FadeParameterName을 읽을 때만) 그렇다.
	 * 머티리얼이 지원하지 않거나 너무 큰 벽·랜드스케이프는 지금처럼 카메라를 당긴다(뚫고 나가면 맵 밖이 보이므로).
	 */
	bool IsPassThroughOccluder(const UPrimitiveComponent* Component, const AActor* ViewOwner) const;

protected:
	UPROPERTY(EditAnywhere, Category="Fade")
	EknightCameraFadeMode FadeMode = EknightCameraFadeMode::GhostMaterial;

	/**
	 * GhostMaterial 모드에서 가리는 메시에 입힐 반투명 머티리얼(M_Knight_CameraGhost). 스칼라 GhostOpacityParameter로
	 * 진하기를 받는다(1 = 바꾼 직후, FadedOpacity = 다 흐려진 상태).
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Ghost", meta=(EditCondition="FadeMode==EknightCameraFadeMode::GhostMaterial"))
	TObjectPtr<UMaterialInterface> GhostMaterial;

	UPROPERTY(EditAnywhere, Category="Fade|Ghost", meta=(EditCondition="FadeMode==EknightCameraFadeMode::GhostMaterial"))
	FName GhostOpacityParameter = TEXT("Opacity");

	/** Fade monsters and other lock-on targets. */
	UPROPERTY(EditAnywhere, Category="Fade")
	bool bFadeTargetableActors = true;

	/** Actors or components with this tag also fade (large props, trees). */
	UPROPERTY(EditAnywhere, Category="Fade")
	FName FadeTag = TEXT("CameraFade");

	/**
	 * 태그가 없어도 카메라와 나이트 사이의 바위·지형 스태틱 메시를 반투명하게 한다(머티리얼이 지원하는 것만).
	 * 이런 메시는 카메라를 앞으로 당기지 않는다(IsPassThroughOccluder).
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Static Mesh")
	bool bFadeStaticMeshes = true;

	/** 이보다 큰(바운드 반지름) 메시는 반투명하게 하지 않고 카메라를 당긴다. 동굴 벽처럼 뚫으면 맵 밖이 보이는 것. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Fade|Static Mesh", meta=(ClampMin=0, Units="cm", EditCondition="bFadeStaticMeshes"))
	float MaxStaticFadeRadius = 1500.f;

	UPROPERTY(EditAnywhere, Category="Fade")
	TArray<TEnumAsByte<EObjectTypeQuery>> FadeObjectTypes;

	/** Radius of the sweep from the camera to the Knight. 가리는 바위를 넉넉히 잡도록 40 → 60. */
	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=1, Units="cm"))
	float ProbeRadius = 60.f;

	/** 피벗 말고도 캡슐 가운데에서 위로 (반높이 x 이 값), 아래로 (반높이 x 아래 값) 지점까지 스윕해 머리·다리를 가리는 것도 잡는다. */
	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=0, ClampMax=1))
	float BodyProbeTopRatio = 0.9f;

	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=0, ClampMax=1))
	float BodyProbeBottomRatio = 0.6f;

	/** Anything this close to the camera fades too, which covers the camera ending up inside a mesh. */
	UPROPERTY(EditAnywhere, Category="Fade", meta=(ClampMin=0, Units="cm"))
	float CameraProximityRadius = 150.f;

	/** Opacity of a fully faded primitive (DitherFade). */
	UPROPERTY(EditAnywhere, Category="Fade|Dither", meta=(ClampMin=0, ClampMax=1))
	float FadedOpacity = 0.25f;

	/**
	 * Custom primitive data parameter name the materials read (MF_Knight_CameraFade).
	 * 값은 '흐려진 정도'(0 = 그대로, 1 = 다 사라짐)라서, 이 값을 한 번도 쓰지 않은 메시(기본 0)는 그대로 보인다.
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
	bool ShouldFade(const AActor* Actor, const UPrimitiveComponent* Component, const AActor* ViewOwner) const;
	void ApplyOpacity(UPrimitiveComponent* Component, float Opacity);
	/** 유령 머티리얼을 입히거나(Opacity < 1) 원래대로 되돌린다(Opacity >= 1). 스태틱 메시가 아니면 false. */
	bool ApplyGhost(UPrimitiveComponent* Component, float Opacity);
	void RestoreGhost(FknightCameraGhostedMesh& Entry);
	void SetHiddenFromView(UPrimitiveComponent* Component, bool bHidden);
	void UpdateParameterCollection(const AActor* ViewOwner, const FVector& PivotLocation, const FVector& CameraLocation, float DeltaTime);

	/** 머티리얼이 FadeParameterName을 읽는지(한 번 확인한 결과를 기억한다). */
	bool MaterialSupportsFade(UMaterialInterface* Material) const;
	mutable TMap<TWeakObjectPtr<UMaterialInterface>, bool> FadeSupportCache;

	UPROPERTY(Transient)
	TArray<FknightCameraGhostedMesh> GhostedMeshes;

	/** Current opacity per primitive this handler has touched. */
	TMap<TWeakObjectPtr<UPrimitiveComponent>, float> FadedComponents;
	TWeakObjectPtr<APlayerController> ViewController;
	float OcclusionAmount = 0.f;
	bool bAnyOccluder = false;
};
