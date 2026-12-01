#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "knightCameraModifier_KnightSilhouette.generated.h"

class APawn;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;

/**
 * 가려진 나이트 실루엣
 *
 * 나이트가 보스 몸(다리·날개)이나 바위 뒤로 가려지면, 가려진 화소에만 나이트 윤곽선과 옅은 색을 얹는다(후처리 M_PP_KnightOccluded).
 * 거대 보스 근접전에서 다리·날개가 화면을 덮어 나이트가 안 보이던 문제. 보스를 흐리지 않으므로 보스 공격 동작은 그대로 보인다.
 * 흐름:
 *   1. 보고 있는 폰(나이트)과 거기 붙은 액터(무기 등)의 메시를 커스텀 뎁스로 그린다. 장착이 바뀌어 새로 생긴 메시는
 *      MeshRefreshInterval마다 다시 찾아 켠다. 이 모디파이어가 켠 메시만 기억했다가 끌 때 되돌린다.
 *   2. 후처리 머티리얼이 화소마다 커스텀 뎁스(나이트)와 씬 뎁스(그 화소에서 가장 앞 물체)를 비교해, 앞 물체가 DepthBias보다
 *      가까우면 가려진 나이트로 칠한다. 나이트 화소는 커스텀 뎁스가 카메라~나이트 깊이 ± DepthWindow 안인 것만 친다
 *      (다른 시스템이 켠 커스텀 뎁스 물체와 섞이지 않게).
 *   3. 카메라가 나이트를 보고 있지 않으면(컷신·처형 시네 카메라) 끈다. SuppressingMaterials 후처리가 화면에 있는 동안에도
 *      끄고 나이트 커스텀 뎁스를 내린다(잔향 어둠은 몬스터 윤곽선에 커스텀 뎁스를 쓴다).
 * 조절: 카메라 매니저(knightPlayerCameraManager)의 KnightSilhouetteClass. 값을 바꾸려면 이 클래스를 상속한 블루프린트를 만들어 지정한다.
 * 확인: 콘솔 knight.Camera.KnightSilhouette 0/1(끄고 켜서 비교), 출력 로그 LogknightCamera의 "knight silhouette" 줄(켜짐·꺼짐과 이유).
 */
UCLASS(Blueprintable)
class KNIGHT_API UknightCameraModifier_KnightSilhouette : public UCameraModifier
{
	GENERATED_BODY()

public:
	UknightCameraModifier_KnightSilhouette();

	/** 처음 켤 때 읽는 에셋. 카메라 매니저가 미리 불러 첫 프레임이 끊기지 않게 한다. */
	void GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const;

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
	virtual void ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings) override;

protected:
	/** 아래 값을 받는 후처리 머티리얼(M_PP_KnightOccluded). 화면 노출과 상관없이 보이도록 톤 매핑 뒤에 그린다. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** 실루엣 색. 기본 테두리 빛(흰색)·상태이상 색(주황)과 헷갈리지 않게 차가운 하늘색. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette")
	FLinearColor Tint = FLinearColor(0.7f, 0.82f, 1.f, 1.f);

	/** 가려진 몸 안쪽을 칠하는 진하기(0 = 윤곽선만). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, ClampMax=1))
	float FillOpacity = 0.18f;

	/** 가려진 몸 윤곽선 진하기. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, ClampMax=1))
	float EdgeOpacity = 0.85f;

	/** 윤곽선 굵기(렌더 해상도 화소). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.5, ClampMax=6))
	float EdgeThickness = 2.f;

	/** 나이트보다 이만큼(cm) 이상 앞에 있는 물체만 가림으로 친다(갑옷 겹침·바닥에 닿은 발이 칠해지지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, Units="cm"))
	float DepthBias = 25.f;

	/** 카메라~나이트 깊이에서 앞뒤로 이 범위(cm)의 커스텀 뎁스만 나이트로 본다(무기를 휘둘러 뻗은 칼끝까지 들어가게). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=50, Units="cm"))
	float DepthWindow = 250.f;

	/** 나이트를 다시 보게 됐을 때(컷신이 끝남) 실루엣이 나타나는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 0.2f;

	/** 장착이 바뀌어 새로 생긴 메시를 찾아 커스텀 뎁스를 켜는 간격. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.05, Units="s"))
	float MeshRefreshInterval = 0.5f;

	/** 이 후처리 머티리얼이 화면에 있는 동안은 실루엣과 나이트 커스텀 뎁스를 끈다(커스텀 뎁스를 따로 쓰는 화면 효과). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette")
	TArray<TSoftObjectPtr<UMaterialInterface>> SuppressingMaterials;

private:
	/** SuppressingMaterials 중 하나가 이번 프레임 앞선 모디파이어의 후처리에 들어 있는지. */
	bool IsSuppressedByOtherPostProcess() const;

	/** Pawn과 붙은 액터의 메시 중 커스텀 뎁스가 꺼진 것을 켜고 기억한다. */
	void EnableCustomDepth(APawn& Pawn);

	/** 이 모디파이어가 켠 커스텀 뎁스만 되돌린다. */
	void RestoreCustomDepth();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaterialInstance;

	TArray<TWeakObjectPtr<UPrimitiveComponent>> EnabledComponents;
	TWeakObjectPtr<APawn> CustomDepthPawn;
	double NextMeshRefreshTime = 0.0;
	/** 0 = 안 보임, 1 = 다 보임. */
	float Alpha = 0.f;
	bool bWasActive = false;
	FString LastOffReason;
};
