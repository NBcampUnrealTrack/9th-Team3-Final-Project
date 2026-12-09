#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Monster/knightMonsterPartComponent.h"
#include "knightMonsterPartShellComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class USkeletalMeshComponent;
class USceneCaptureComponent2D;

/**
 * 부위 와이어프레임 셸. 부위 데이터의 PartShellMesh(몬스터 메시를 단순화해 파괴 가능한 부위만 남긴 메시)를 몬스터 메시에
 * 리더 포즈로 붙여, 몸 윤곽을 따라가는 각진 선으로 부위를 그린다. 선 색이 부위 상태(정상 · 빈사 · 파괴)를 보여 준다.
 *
 * 락온하면 그 부위 셸이 LockShowTime 동안 보였다가 꺼진다. 부위 상태가 바뀌면(빈사, 파괴) 그 부위가 StateChangeShowTime 동안
 * 다시 보인다. 파괴할 수 없는 부위는 셸이 없다. 첫 조우(처음 플레이어를 타깃으로 잡을 때)에 그 자리에서 바닥 스캔 링을 쏜다.
 * bRevealPartsOnScan을 켜면 링이 몬스터에 닿을 때 RevealTime 동안 모든 부위 셸이 벽 너머로도 보인다.
 *
 * 셸 머티리얼은 부위 번호 마스크(MaskCapture)와 장면 깊이를 함께 본다. 이 부위가 가장 앞 셸 면이고 실제 몸 표면과
 * DepthTolerance 안에 있는 픽셀에만 등고선·훑기 띠를 그리고, 그 영역 경계에 외곽선을 긋는다. 날개·다른 다리·플레이어에
 * 가려진 곳이나 단순화된 셸이 몸 밖으로 삐져나온 허공에는 선이 그려지지 않는다.
 *
 * 셸 메시는 knightPartShellBaker.BakePartShell로 굽는다. 머티리얼은 부위 번호(UV1.x)로 부위마다 불투명도와 색을 고른다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterPartShellComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterPartShellComponent();

	/** 락온한 부위. LockShowTime 동안 셸을 보여 준다. 셸이 없는 부위(파괴 불가)나 빈 태그면 락온 셸을 끈다. */
	void SetLockedPart(FGameplayTag PartTag);

	/** 모든 부위 셸을 RevealTime 동안 벽 너머로도 보인다. 스캔 링이 몬스터에 닿을 때 부른다. */
	void PlayScanReveal();

	/** 테스트용: 셸 부위 순서(PartShellParts)의 Index번 부위를 락온한 것처럼 켠다. 범위 밖이면 끈다. */
	void DebugLockShellPart(int32 Index);

	/** 테스트용: 셸 머티리얼 스칼라 값을 바꾼다(Style, BandDensity, LineWidth 등). */
	void DebugSetMaterialScalar(FName Name, float Value);

	/** Origin 위치에서 스캔을 쏜다. 첫 조우에 자동으로 부르며, 테스트용으로 직접 불러도 된다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster")
	void StartScanFrom(const AActor* Origin);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 깊이 테스트를 하는 셸 머티리얼(락온). */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	TSoftObjectPtr<UMaterialInterface> ShellMaterial;

	/** 깊이 테스트를 끈 셸 머티리얼(스캔). 파라미터는 ShellMaterial과 같다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	TSoftObjectPtr<UMaterialInterface> ShellXRayMaterial;

	/** 스캔 링 포스트 프로세스 머티리얼. 파라미터: ScanOrigin, ScanRadius, ScanAlpha. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	TSoftObjectPtr<UMaterialInterface> ScanMaterial;

	/** 발광 색(HDR). 빨강이 '위험'으로 읽히게, 멀쩡한 부위는 청록이다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	FLinearColor NormalColor = FLinearColor(0.1f, 2.4f, 3.f);

	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	FLinearColor CriticalColor = FLinearColor(4.f, 0.35f, 0.1f);

	UPROPERTY(EditAnywhere, Category="Knight|PartShell")
	FLinearColor BrokenColor = FLinearColor(0.35f, 0.36f, 0.4f);

	/** 셸을 몸 표면에서 띄우는 거리(월드 cm, 법선 방향). 선이 살에 묻히지 않을 만큼만. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0, Units="cm"))
	float SurfaceOffset = 6.f;

	/** 외곽선·등고선 굵기(화면 픽셀). 1이면 외곽선이 1픽셀이다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0.1))
	float LineWidth = 1.f;

	/** Encodes the IDs of visible parts for the screen-space outline. */
	UPROPERTY()
	TSoftObjectPtr<UMaterialInterface> PartMaskMaterial;

	/** 락온한 부위 셸을 보여 주는 시간(페이드 아웃 포함). 계속 켜 두면 몸을 가려 번잡하다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0, Units="s"))
	float LockShowTime = 3.5f;

	/** 부위 상태가 바뀌었을 때(빈사, 파괴) 그 부위 셸을 다시 보여 주는 시간. 락온하지 않은 부위도 보인다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0, Units="s"))
	float StateChangeShowTime = 2.5f;

	/** 스캔으로 모든 부위를 보여 주는 시간(페이드 아웃 포함). */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0, Units="s"))
	float RevealTime = 3.f;

	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0.01, Units="s"))
	float FadeInTime = 0.12f;

	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0.01, Units="s"))
	float FadeOutTime = 0.6f;

	/** 빈사 깜빡임 한 주기. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0.1, Units="s"))
	float CriticalBlinkPeriod = 0.8f;

	UPROPERTY(EditAnywhere, Category="Knight|PartShell", meta=(ClampMin=0, ClampMax=1))
	float CriticalBlinkMinOpacity = 0.3f;

	/** 첫 조우에 스캔을 쏜다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell|Scan")
	bool bScanOnEngage = true;

	/**
	 * 스캔 링이 몬스터에 닿을 때 모든 부위 셸을 벽 너머로 보여 준다. 끄면 조우 스캔은 바닥 링만 남고,
	 * 부위 셸은 락온한 부위만 보인다.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell|Scan")
	bool bRevealPartsOnScan = false;

	/** 스캔 링이 퍼지는 속도. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell|Scan", meta=(ClampMin=1, Units="cm/s"))
	float ScanSpeed = 9000.f;

	/**
	 * 링이 퍼지는 최대 반경. 실제로는 이 몬스터를 다 덮을 만큼(몬스터까지 거리 + 몸 크기 + ScanRangePastMonster)만 퍼지고,
	 * 이 값은 그 상한이다. 맵 끝까지 퍼지면 몬스터와 상관없는 먼 지형까지 훑어 산만했다.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell|Scan", meta=(ClampMin=1, Units="cm"))
	float ScanMaxRadius = 15000.f;

	/** 링이 몬스터 몸 끝을 지나 더 퍼지는 거리. 마지막 구간에서 옅어지며 사라진다. */
	UPROPERTY(EditAnywhere, Category="Knight|PartShell|Scan", meta=(ClampMin=0, Units="cm"))
	float ScanRangePastMonster = 2500.f;

private:
	/** 셸 메시의 부위 하나(PartShellParts 순서). */
	struct FShellPart
	{
		FGameplayTag Tag;
		EknightPartCondition Condition = EknightPartCondition::Normal;
		float Opacity = 0.f;
		/** 락온·상태 변화로 이 부위를 보여 줄 남은 시간. */
		float ShowRemaining = 0.f;
	};

	UFUNCTION()
	void HandleTargetChanged(AActor* OldTarget, AActor* NewTarget);
	UFUNCTION()
	void HandlePartConditionChanged(FGameplayTag PartTag, EknightPartCondition NewCondition);

	/** 셸 컴포넌트를 아직 안 만들었으면 만든다. 셸 메시가 없으면 false. */
	bool EnsureBuilt();
	void SetXRay(bool bInXRay);
	void ApplyColors();
	FLinearColor GetConditionColor(EknightPartCondition Condition) const;
	UMaterialInstanceDynamic* GetActiveMaterial() const;
	/** Tag 부위를 Duration 동안 보여 준다(이미 더 길게 남아 있으면 그대로). */
	void ShowPart(FGameplayTag Tag, float Duration);

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> ShellMesh;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> MaskMesh;

	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> MaskCapture;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MaskMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> XRayMaterial;

	TArray<FShellPart> Parts;
	FGameplayTag LockedPart;
	float RevealRemaining = 0.f;
	float BlinkTime = 0.f;
	bool bBuilt = false;
	bool bXRay = false;
	bool bScanned = false;
};
