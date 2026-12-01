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
class UStaticMesh;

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

	/**
	 * 지난 갱신에서 몬스터 피격 바디가 기사 몸 표본 선(5개)을 막은 비율 중 가장 큰 값(0~1)과 그 몬스터.
	 * 흐리기 기준(MinBlockedSamples)에 못 미쳐도 일부 가린 것을 알 수 있다. 카메라 컴포넌트의 보스 가림 구도가 읽는다.
	 */
	float GetMonsterCoverFraction() const { return MonsterCoverFraction; }
	AActor* GetMonsterCoverActor() const { return MonsterCoverActor.Get(); }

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

	/**
	 * 나이트가 바운드 박스 안에 들어가 있는 메시(터널·통로·방을 이루는 껍데기 조각)는 크기가 작아도 뚫지 않고 카메라를 당긴다.
	 * 튜토리얼 터널처럼 10m 단위 조각으로 만든 통로에서 카메라가 벽을 뚫고 나가 맵 밖이 보이던 문제.
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Static Mesh", meta=(EditCondition="bFadeStaticMeshes"))
	bool bBlockEnclosingMeshes = true;

	/** 이 태그가 붙은 액터·컴포넌트는 크기와 상관없이 카메라를 당긴다(자동 판정으로 안 잡히는 얇은 벽 등을 레벨에서 지정). */
	UPROPERTY(EditAnywhere, Category="Fade|Static Mesh", meta=(EditCondition="bFadeStaticMeshes"))
	FName BlockTag = TEXT("CameraBlock");

	/**
	 * 이 폴더(하위 폴더 포함)의 스태틱 메시 에셋을 쓰는 메시는 어디에 놓였든 반투명하게 하지 않고 카메라를 당긴다(터널·통로 껍데기).
	 * 나이트가 옆 조각에 서 있으면 위 감싸기 판정에 안 걸려 조각이 통째로 투명해지던 문제
	 * (튜토리얼 터널: /Game/UndergroundTunnel/Meshes/Structural).
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Static Mesh", meta=(EditCondition="bFadeStaticMeshes", ContentDir))
	TArray<FDirectoryPath> BlockMeshFolders;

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

	/**
	 * 카메라가 몬스터 피격 바디 안으로 이 깊이 이상 들어가면 그 몬스터를 기다림 없이(MonsterFadeDelay 무시) 바로 다 흐린다.
	 * 카메라는 몬스터를 뚫고 지나가는데, 안에 들어간 동안 표본 선이 바디 안에서 시작해 가림으로 치지 않아 몸속이 그대로 보였다.
	 * 피격 바디가 보이는 몸보다 통통하므로 배 밑을 스치는 얕은 겹침은 무시하도록 깊이로 본다. 0이면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Fade|Monster", meta=(ClampMin=0, Units="cm"))
	float MonsterCameraInsideDepth = 30.f;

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
	/** 지금 기사를 가리는 몬스터(MinBlockedSamples 이상, 또는 카메라가 몸 안). OutInside = 그중 카메라가 몸 안 깊이 들어간 몬스터. */
	void GatherCoveringMonsters(const AActor* ViewOwner, const FVector& CameraLocation, TSet<AActor*>& OutMonsters, TSet<AActor*>& OutInside);
	/**
	 * 몬스터별 가림 지연(MonsterFadeDelay·MonsterClearDelay)을 거쳐 흐릴 몬스터의 보이는 프리미티브를 OutOccluders에 넣는다.
	 * Inside 몬스터는 지연 없이 넣고 그 프리미티브를 OutInstant에도 넣는다(바로 다 흐림).
	 */
	void UpdateMonsterCover(const TSet<AActor*>& Covering, const TSet<AActor*>& Inside, float DeltaTime,
		TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutOccluders, TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutInstant);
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

	struct FMonsterCover
	{
		float CoveredTime = 0.f;
		float ClearTime = 0.f;
		bool bFading = false;
	};
	TMap<TWeakObjectPtr<AActor>, FMonsterCover> MonsterCover;

	float OcclusionAmount = 0.f;
	bool bAnyOccluder = false;

	/** GetMonsterCoverFraction·GetMonsterCoverActor 값(GatherCoveringMonsters가 매번 새로 채운다). */
	float MonsterCoverFraction = 0.f;
	TWeakObjectPtr<AActor> MonsterCoverActor;
};
