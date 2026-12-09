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
 * 나이트가 몬스터·바위·벽 뒤로 일부만 가려지면, 가려진 화소에만 나이트 윤곽선을 얹는다(후처리 M_PP_KnightOccluded).
 * 가리는 것을 투명하게 하지 않으므로 보스 공격 동작·엄폐 바위 모양이 그대로 보인다.
 * 전부 가렸을 때는 카메라 페이드가 가리는 것을 투명하게 하고(바위·소품 유령 반투명, 몬스터 디더, 보스 가림 부분 투명) 실루엣은 끈다.
 * 투명하게 할 수 없는 큰 벽·지형은 가리는 양과 상관없이 실루엣만 쓴다.
 * 흐름:
 *   1. 보고 있는 폰(나이트)과 거기 붙은 액터(무기 등)의 메시를 커스텀 뎁스로 그린다. 장착이 바뀌어 새로 생긴 메시는
 *      MeshRefreshInterval마다 다시 찾아 켠다. 이 모디파이어가 켠 메시만 기억했다가 끌 때 되돌린다.
 *   2. 보여 줄지: 카메라 컴포넌트의 페이드 핸들러(UknightCameraFadeHandler)가 카메라에서 나이트 몸 표본 7곳으로 그은 선으로
 *      가림을 판정한다. 일부만 가렸거나 벽·지형이 가리면 보인다(WantsKnightSilhouette). 피격 바디가 없는 날개막 대비로,
 *      거대 몬스터(락온 반지름 MinMonsterRadius 이상) 메시 경계 상자(MonsterBoundsMargin만큼 넓힘)가 카메라~나이트 선분을 지나도 보인다
 *      (카메라 페이드로 흐려진 몬스터는 뺀다). 보스 가림 부분 투명 마스크가 켜지는 동안은 끈다(점무늬 위에 윤곽선이 얼룩거렸다).
 *      들어올 때 FadeInTime, 빠질 때 FadeOutTime에 걸쳐 바뀐다.
 *      이 모디파이어가 켜져 있으면 매 프레임 페이드 핸들러에 알린다(ReportSilhouetteAvailable). 알림이 끊기면(콘솔 0, 아래 4의 화면 효과)
 *      페이드 핸들러는 예전처럼 사이에 있기만 해도 흐린다.
 *   3. 후처리 머티리얼이 화소마다 커스텀 뎁스(나이트)와 씬 뎁스(그 화소에서 가장 앞 물체)를 비교해, 앞 물체가 DepthBias보다
 *      가까우면 가려진 나이트로 칠한다. 나이트 화소는 커스텀 스텐실이 KnightStencilValue인 것만 친다
 *      (레벨·다른 시스템이 커스텀 뎁스를 켠 벽·몬스터와 섞이지 않게. 프로젝트 설정 r.CustomDepth=3 '스텐실 포함' 필요). 가린 면이 위를 향하고(법선 Z > GroundNormalZ) 나이트 발에서
 *      GroundBand 아래에 있으면 물·바닥·풀로 보고 칠하지 않는다(물에 들어가도 다리는 그대로).
 *      이 패스는 업스케일 뒤(출력 해상도)에 돌지만 스텐실·뎁스는 렌더 해상도라, 한 점만 보고 0/1로 그리면 렌더 배율이 낮을 때
 *      선이 렌더 화소 계단으로 깨지고 지터로 떨린다. 그래서 반지름 EdgeThickness 원 안 12점에서 나이트 비율을 재서 경계에 걸친
 *      부드러운 선으로 그리고, 가린 몬스터가 디더로 흐려져 생긴 구멍에서 선이 끊기지 않게 원 안 나이트 점의 1/3만 가려져도 가린 것으로 친다.
 *   4. 카메라가 나이트를 보고 있지 않으면(컷신·처형 시네 카메라) 끈다. SuppressingMaterials 후처리가 화면에 있는 동안에도
 *      끄고 나이트 커스텀 뎁스를 내린다(잔향 어둠은 몬스터 윤곽선에 커스텀 뎁스를 쓴다).
 * 조절: 카메라 매니저(knightPlayerCameraManager)의 KnightSilhouetteClass. 값을 바꾸려면 이 클래스를 상속한 블루프린트를 만들어 지정한다.
 *       가림 판정 값은 BP_Knight 카메라 컴포넌트의 FadeHandler(Fade|Full Cover).
 * 확인: 콘솔 knight.Camera.KnightSilhouette 0/1(끄면 가리는 것을 예전처럼 흐림), 2 = 사이에 든 거대 몬스터 경계 상자와 판정 글자.
 *       knight.Camera.DebugFade 1 = 몸 표본 선(파랑 벽, 빨강 몬스터, 노랑 바위·소품, 초록 보임)과 전부 가림 여부.
 *       출력 로그 LogknightCamera의 "knight silhouette" 줄(켜짐·꺼짐과 이유, 보임·숨김은 Verbose: log LogknightCamera Verbose).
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

	/** 가려진 몸 안쪽을 칠하는 진하기(0 = 윤곽선만). 안쪽까지 칠하면 바위·보스 위에 덧칠한 것처럼 보여 윤곽선만 쓴다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, ClampMax=1))
	float FillOpacity = 0.f;

	/** 가려진 몸 윤곽선 진하기. 윤곽선만 쓰므로 끝까지 올려 잘 보이게. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, ClampMax=1))
	float EdgeOpacity = 1.f;

	/** 윤곽선 굵기: 나이트 비율을 재는 원의 반지름(렌더 해상도 화소). 선은 경계 안팎으로 대략 이 값만큼씩 걸친다. 얇을수록 자연스럽다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.5, ClampMax=6))
	float EdgeThickness = 1.2f;

	/**
	 * 나이트보다 이만큼(cm) 이상 앞에 있는 물체만 가림으로 친다(갑옷 겹침·바닥에 닿은 발이 칠해지지 않게).
	 * 보스를 벨 때 몸에 살짝 박힌 칼끝까지 윤곽선이 떠서 25에서 올렸다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0, Units="cm"))
	float DepthBias = 50.f;

	/** 나이트 발에서 이 높이(cm) 아래의 위를 향한 면(물·바닥·풀)이 가린 곳은 칠하지 않는다. 잔향 물 깊이보다 넉넉하게. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Ground", meta=(ClampMin=0, Units="cm"))
	float GroundBand = 100.f;

	/** 가린 면의 법선 Z가 이보다 크면 위를 향한 면(물·바닥)으로 본다. 보스 다리·날개 옆면은 이보다 작아 남는다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Ground", meta=(ClampMin=0, ClampMax=1))
	float GroundNormalZ = 0.5f;

	/** 락온 반지름이 이 이상인 몬스터는 메시 경계 상자로도 본다(피격 바디가 없는 날개막 대비). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Monster", meta=(ClampMin=0, Units="cm"))
	float MinMonsterRadius = 500.f;

	/** 몬스터 메시 경계 상자를 이만큼 넓혀 선분과 겹치는지 본다(휘두르는 날개 끝이 상자 밖으로 살짝 나가도 잡게). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Monster", meta=(ClampMin=0, Units="cm"))
	float MonsterBoundsMargin = 100.f;

	/** 나이트에서 이 거리 안의 몬스터만 후보로 둔다(후보는 MeshRefreshInterval마다 다시 모은다). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Monster", meta=(ClampMin=0, Units="cm"))
	float MonsterSearchRadius = 6000.f;

	/** 카메라 페이드 정도(커스텀 프리미티브 데이터 CameraFadeParameterName)가 이 값을 넘는 몬스터는 사이에 있어도 뺀다. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Monster", meta=(ClampMin=0, ClampMax=1))
	float FadedMonsterThreshold = 0.3f;

	/** 카메라 페이드 핸들러의 FadeParameterName과 같아야 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette|Monster")
	FName CameraFadeParameterName = TEXT("CameraFadeAmount");

	/**
	 * 나이트와 붙은 액터(무기 등) 메시에 넣는 커스텀 스텐실 값. 후처리는 이 값인 화소만 나이트로 본다.
	 * 다른 시스템이 같은 값을 쓰면 섞이니 겹치지 않는 값으로 둔다(1~255). 끌 때는 원래 값으로 되돌린다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=1, ClampMax=255))
	int32 KnightStencilValue = 200;

	/** 몬스터가 카메라와 나이트 사이에 들어오거나 컷신이 끝났을 때 실루엣이 나타나는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 0.2f;

	/** 사이에 있던 몬스터가 빠졌을 때 실루엣이 사라지는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.01, Units="s"))
	float FadeOutTime = 0.25f;

	/** 장착이 바뀌어 새로 생긴 메시를 찾아 커스텀 뎁스를 켜는 간격. */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette", meta=(ClampMin=0.05, Units="s"))
	float MeshRefreshInterval = 0.5f;

	/** 이 후처리 머티리얼이 화면에 있는 동안은 실루엣과 나이트 커스텀 뎁스를 끈다(커스텀 뎁스를 따로 쓰는 화면 효과). */
	UPROPERTY(EditDefaultsOnly, Category="Silhouette")
	TArray<TSoftObjectPtr<UMaterialInterface>> SuppressingMaterials;

private:
	/** SuppressingMaterials 중 하나가 이번 프레임 앞선 모디파이어의 후처리에 들어 있는지. */
	bool IsSuppressedByOtherPostProcess() const;

	/** 나이트 주변의 거대 몬스터를 MonsterCandidates에 다시 모은다. */
	void RefreshMonsterCandidates(const APawn& Pawn);

	/** 카메라~나이트 선분을 지나는 거대 몬스터(카메라 페이드로 흐려지지 않은 것). 없으면 nullptr. OutBox는 그 몬스터의 넓힌 경계 상자. */
	AActor* FindMonsterBetween(const APawn& Pawn, const FVector& CameraLocation, FBox& OutBox) const;

	/** Pawn과 붙은 액터의 메시 중 커스텀 뎁스가 꺼진 것을 켜고, 보이는 메시 모두에 KnightStencilValue를 넣고 원래 값을 기억한다. */
	void EnableCustomDepth(APawn& Pawn);

	/** 이 모디파이어가 켠 커스텀 뎁스와 바꾼 스텐실 값만 되돌린다. */
	void RestoreCustomDepth();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaterialInstance;

	TArray<TWeakObjectPtr<UPrimitiveComponent>> EnabledComponents;
	/** 스텐실 값을 바꾼 메시와 원래 값. */
	TMap<TWeakObjectPtr<UPrimitiveComponent>, int32> OriginalStencils;
	TWeakObjectPtr<APawn> CustomDepthPawn;
	double NextMeshRefreshTime = 0.0;
	/** 0 = 안 보임, 1 = 다 보임. */
	float Alpha = 0.f;
	bool bWasActive = false;
	FString LastOffReason;
	/** 나이트 주변 거대 몬스터(MeshRefreshInterval마다 갱신). */
	TArray<TWeakObjectPtr<AActor>> MonsterCandidates;
	/** 지난 프레임에 사이에 있던 몬스터(바뀔 때만 로그). */
	TWeakObjectPtr<AActor> LastBetweenMonster;
	/** 지난 프레임에 보이기로 했는지(바뀔 때만 로그). */
	bool bLastShown = false;
};
