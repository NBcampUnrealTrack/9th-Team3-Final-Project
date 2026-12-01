#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "knightStatusFeedbackComponent.generated.h"

class UAbilitySystemComponent;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USkinnedAsset;
class USkyLightComponent;
class USoundBase;

/**
 * 상태이상 하나의 피드백 설정. 걸려 있는 동안 몸 색·테두리와 화면 가장자리 색을 내고, 걸릴 때·풀릴 때 한 번씩 알린다.
 * 값은 모두 조정용이다(데이터 에셋 UknightStatusFeedbackSet에서 고친다).
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightStatusFeedback
{
	GENERATED_BODY()

	/**
	 * 걸려 있는 동안 어빌리티 시스템에 붙어 있는 태그. 이 태그가 생기면 시작하고 없어지면 끝난다.
	 * 화상은 GameplayCue.Burn(화상 효과가 걸린 동안 켜 두는 큐 태그)을 쓴다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Status")
	FGameplayTag StatusTag;

	/** 몸에 겹쳐 그릴 머티리얼(본체·장착 파츠·무기). 비우면 몸 효과가 없다. BodyColorParameter·BodyIntensityParameter 값을 받는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	TObjectPtr<UMaterialInterface> BodyOverlay;

	/** 몸 테두리 색(가장자리만 빛난다. 굵기는 머티리얼 RimPower). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FLinearColor BodyColor = FLinearColor(6.f, 1.2f, 0.2f, 1.f);

	/** 몸 효과 세기(1 = 머티리얼 그대로). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0))
	float BodyIntensity = 0.3f;

	/** 몸 효과가 숨 쉬듯 밝아졌다 어두워지는 정도(0 = 고정, 0.3 = ±30%)와 한 번 오가는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0, ClampMax=1))
	float BodyPulseAmount = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body", meta=(ClampMin=0.05, Units="s"))
	float BodyPulseTime = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FName BodyColorParameter = TEXT("Color");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body")
	FName BodyIntensityParameter = TEXT("Intensity");

	/** 화면 테두리 전체에 끼는 색(바깥으로 갈수록 진함). 세기 0이면 화면 효과가 없다. 카메라 매니저의 상태이상 테두리(HoldStatusEdge)를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen")
	FLinearColor ScreenTint = FLinearColor(1.f, 0.25f, 0.05f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen", meta=(ClampMin=0, ClampMax=1))
	float ScreenStrength = 0.45f;

	/** 걸려 있는 동안 화면 가장자리가 한 번씩 조여 오는 간격(초). 지속 피해 주기와 맞추면 피해가 들어가는 박자로 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Screen", meta=(ClampMin=0.1, Units="s"))
	float ScreenPulseInterval = 0.5f;

	/** 걸리는 순간 몸 효과가 잠깐 이 배율로 밝아졌다가 ApplyFlashTime 동안 돌아온다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove", meta=(ClampMin=1))
	float ApplyFlashScale = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove", meta=(ClampMin=0.01, Units="s"))
	float ApplyFlashTime = 0.4f;

	/** 걸릴 때·풀릴 때 한 번 나는 소리. 비우면 소리 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove")
	TObjectPtr<USoundBase> ApplySound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Apply And Remove")
	TObjectPtr<USoundBase> RemoveSound;

	/** 중첩(2·3스택)마다 BodyIntensity에 추가로 더할 비율(0.45 = 1스택 1.0배, 2스택 1.45배, 3스택 1.9배). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Stacking", meta=(ClampMin=0))
	float StackBodyIntensityStep = 0.45f;

	/** 중첩(2·3스택)마다 맥동 속도를 빠르게 하는 비율(0.25 = 1스택 1.0배, 2스택 1.25배, 3스택 1.5배). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Stacking", meta=(ClampMin=0))
	float StackPulseSpeedStep = 0.25f;

	/** 중첩(2·3스택)마다 ScreenStrength에 추가로 더할 비율(0.35 = 1스택 1.0배, 2스택 1.35배, 3스택 1.7배). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Stacking", meta=(ClampMin=0))
	float StackScreenStrengthStep = 0.35f;

	/** 걸려 있는 동안 캐릭터 메시에 붙여 재생할 루프 나이아가라(선택 사항). 중첩에 따라 크기·밀도를 스케일링한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Stacking")
	TObjectPtr<UNiagaraSystem> LoopParticle;

	/** 중첩(2·3스택)마다 LoopParticle 크기·User.StackScale에 더할 비율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Stacking", meta=(ClampMin=0))
	float StackParticleScaleStep = 0.3f;
};

/** 상태이상별 피드백 목록. 새 상태이상은 여기에 한 줄 추가하면 된다. 여러 개가 같이 걸리면 위에 있는 것이 보인다. */
UCLASS(BlueprintType)
class KNIGHT_API UknightStatusFeedbackSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status", meta=(TitleProperty="StatusTag"))
	TArray<FknightStatusFeedback> Statuses;
};

/**
 * 상태이상(화상 등)에 걸린 것을 플레이어가 알아채게 한다. 연출 전용이다(피해·판정과 상관없음).
 *
 * 쓰는 법: 나이트(AknightCharacter)가 기본으로 가진다. BP_Knight의 StatusFeedback 컴포넌트에서 FeedbackSet을 고른다.
 * - 목록의 StatusTag가 어빌리티 시스템에 생기면: 걸리는 소리 + 몸에 겹치기 머티리얼(가장자리 빛) + 화면 가장자리 색.
 * - 걸려 있는 동안: 몸 효과가 숨 쉬듯 변하고, 화면 가장자리가 ScreenPulseInterval마다 조여 온다.
 * - 태그가 없어지면: 몸 효과를 지우고 풀리는 소리를 낸다. 화면 가장자리는 카메라 쪽에서 스스로 걷힌다.
 *
 * 몸 겹치기는 다른 겹치기(파괴 부위 그을림, 슈퍼아머 빛남)가 없는 메시에만 넣고, 슈퍼아머가 켜지는 동안에는 비켜 준다.
 * 화면 효과와 소리는 이 캐릭터를 조종하는 로컬 플레이어에게만 낸다.
 *
 * 기본 테두리 빛(bBaseRim): 상태이상이 없을 때도 몸 가장자리에 약한 빛을 늘 켜 둬서 어두운 곳에서 캐릭터가 배경에 묻히지 않게 한다.
 * 같은 겹치기 칸을 쓰지만 우선순위가 가장 낮다. 상태이상 몸 효과는 이것을 바꿔 끼우고, 슈퍼아머 빛남·파괴 부위 그을림은
 * CanTakeOverlay로 확인해 이것을 덮어쓴다. 그 겹치기가 빠지면 OverlayRefreshInterval 안에 다시 켜진다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightStatusFeedbackComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightStatusFeedbackComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * 이 메시에 다른 겹치기 머티리얼을 넣어도 되는지. 겹치기가 없거나 기본 테두리 빛(가장 낮은 우선순위)만 있으면 true.
	 * 슈퍼아머 빛남·파괴 부위 그을림처럼 겹치기를 넣는 쪽이 '비어 있는지' 대신 이것으로 확인한다.
	 */
	static bool CanTakeOverlay(const UMeshComponent* Mesh);

	/** 현재 주변 어둠 정도(0 = 밝은 야외, 1 = 어두운 통로·동굴·야간·암전). */
	float GetAmbientDarkness() const { return CurrentAmbientDarkness; }

	/** 현재 일반 파츠에 적용 중인 기본 프레넬 림 강도. */
	float GetEffectiveBaseRimIntensity() const { return EffectiveBaseRimIntensity; }

	/** 현재 흑관 망토 등 예외 파츠에 적용 중인 보조 프레넬 림 강도. */
	float GetEffectiveExcludedRimIntensity() const { return EffectiveExcludedRimIntensity; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 상태이상별 설정. 비우면 아무것도 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback")
	TObjectPtr<UknightStatusFeedbackSet> FeedbackSet;

	/** 장착이 바뀌어 새로 생긴 메시나 다른 겹치기가 빠진 메시에 몸 효과·기본 테두리 빛을 다시 입히는 간격(초). */
	UPROPERTY(EditDefaultsOnly, Category="Status Feedback", meta=(ClampMin=0.05, Units="s"))
	float OverlayRefreshInterval = 0.25f;

	/** 상태이상이 없을 때도 몸 가장자리에 약한 빛을 켜 둔다(어두운 맵에서 캐릭터가 묻히지 않게). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim")
	bool bBaseRim = true;

	/** 기본 테두리 빛 머티리얼. 상태이상 몸 효과와 같은 것을 쓰고 Color·Intensity·RimPower 값만 바꾼다. 비우면 기본 테두리 빛이 없다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim"))
	TObjectPtr<UMaterialInterface> BaseRimMaterial;

	/**
	 * 기본 테두리 빛 색. 상태이상 색(화상 주황)과 헷갈리지 않게 차가운 흰색으로 둔다.
	 * 하늘색(0.55, 0.75, 1)은 어두운 곳에서 파란 외곽선으로 보여서 거의 흰색으로 바꿨다(#872). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim"))
	FLinearColor BaseRimColor = FLinearColor(0.85f, 0.85f, 0.9f, 1.f);

	/**
	 * 기본 테두리 빛 세기(머티리얼 Intensity). BaseRimExposureCompensation이 1이면 화면에서 보이는 밝기 그대로라 맵마다 같다.
	 * 0.15는 어두운 맵에서 흑관 장비(어둡고 반짝이는 망토) 주름 전체에 빛이 덮여 0.05로 낮췄다(#872). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim", ClampMin=0))
	float BaseRimIntensity = 0.05f;

	/**
	 * 자동 노출 되돌리기(머티리얼 ExposureCompensation). 0 = 발광 그대로(어두운 맵일수록 자동 노출이 키워 하얗게 빛남),
	 * 1 = 맵 밝기와 상관없이 화면에서 같은 세기. 어두운 2·3번 맵에서 흑관 장비가 통째로 빛나던 것을 막으려고 1로 둔다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim", ClampMin=0, ClampMax=1))
	float BaseRimExposureCompensation = 1.f;

	/**
	 * 기본 테두리 빛 굵기(머티리얼 RimPower, 프레넬 지수). 작을수록 안쪽까지 넓게 번진다.
	 * 3은 망토 주름처럼 비스듬한 면마다 빛이 번져 5로 올려 실루엣 가장자리에만 남긴다(#872). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim", ClampMin=0.5))
	float BaseRimPower = 5.f;

	/**
	 * 기본 테두리 빛을 넣지 않을 메시(파츠). 흑관 몸통처럼 각진 면이 많은 망토는 면마다 테두리 빛이 얹혀
	 * 윤곽이 반들반들해 보여서 기본값으로 뺀다. 상태이상 몸 효과(화상 등)는 그대로 들어간다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim"))
	TArray<TSoftObjectPtr<USkinnedAsset>> BaseRimExcludedMeshes;

	/** BaseRimMaterial에서 세기·굵기를 받는 파라미터 이름. 색은 BaseRimColor를 상태이상과 같은 Color 파라미터로 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="Status Feedback|Base Rim", meta=(EditCondition="bBaseRim"))
	FName BaseRimPowerParameter = TEXT("RimPower");

	/** 주변 조명·천장 차폐·포스트프로세스에 따라 어두운 공간에서 프레넬 림 라이팅을 자동으로 보강한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim"))
	bool bAdaptiveDarkRim = true;

	/** 어두운 공간(동굴·통로·암전)에서의 기본 림 색. 번들거림을 피하기 위해 중립적인 은회색 톤을 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim"))
	FLinearColor DarkBaseRimColor = FLinearColor(0.86f, 0.86f, 0.88f, 1.f);

	/** 어두운 공간에서의 일반 파츠 프레넬 림 세기(과도한 광택 없이 실루엣만 은은히 분리). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim", ClampMin=0))
	float DarkBaseRimIntensity = 0.085f;

	/** 어두운 공간에서의 일반 파츠 프레넬 지수. 높게 유지해 갑옷 모서리의 반짝임을 억제한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim", ClampMin=0.5))
	float DarkBaseRimPower = 5.4f;

	/** 어두운 실내·암전에서 일반 파츠에 더하는 무광 미세 베이스 리프트(M_Knight_StatusOverlay의 Fill). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim", ClampMin=0, ClampMax=1))
	float DarkBaseRimFill = 0.14f;

	/** 밀폐된 어두운 실내·암전에서만 흑관 망토 등 예외 파츠에 프레넬 없는 미세 무광 리프트를 적용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim"))
	bool bSubtleRimOnExcludedMeshesInDark = true;

	/** 밀폐된 어두운 공간에서 예외 파츠(망토 등)에 적용할 무광 리프트 세기(각진 면 반짝임 차단). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim && bSubtleRimOnExcludedMeshesInDark", ClampMin=0))
	float DarkExcludedRimIntensity = 0.012f;

	/** 예외 파츠 보조 오버레이의 프레넬 지수. 매우 높게 잡아 다각형 면 단위 하이라이트를 제거한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim && bSubtleRimOnExcludedMeshesInDark", ClampMin=1.0))
	float DarkExcludedRimPower = 64.f;

	/** 어둠 정도가 바뀔 때 림 파라미터가 따라가는 보간 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Status Feedback|Base Rim|Adaptive", meta=(EditCondition="bBaseRim && bAdaptiveDarkRim", ClampMin=0.1))
	float DarkRimInterpSpeed = 2.5f;

private:
	/** 목록의 태그가 생기거나 없어질 때. */
	void HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount);

	/** 슈퍼아머가 켜지면 몸 겹치기를 비켜 주고, 꺼지면 다시 입힌다. */
	void HandleSuperArmorChanged(const FGameplayTag Tag, int32 NewCount);

	/** 지금 걸려 있는 것 중 목록에서 가장 위에 있는 것으로 보이는 효과를 맞춘다. */
	void RefreshActiveStatus(bool bPlaySounds);

	/** 겹치기가 없거나 이 컴포넌트 것만 있는 메시에 지금 보일 것(상태이상 몸 효과, 없으면 기본 테두리 빛)을 입힌다. */
	void ApplyOverlay();
	/** 이 메시가 BaseRimExcludedMeshes에 있는지(스켈레탈 메시 애셋으로 비교). */
	bool IsBaseRimExcluded(const UMeshComponent* Mesh) const;

	/** 이 컴포넌트가 입힌 몸 효과·기본 테두리 빛만 지운다(그 사이 다른 겹치기로 바뀐 메시는 그대로 둔다). */
	void ClearOverlay();

	/** 기본 테두리 빛 머티리얼 인스턴스를 만들고 값을 넣는다. */
	void CreateBaseRim();

	/** 현재 캐릭터 주변의 직사광·스카이라이트·천장 차폐·포스트프로세스·암전 상태를 바탕으로 어둠 정도(0~1)를 계산한다. */
	float EvaluateAmbientDarkness();

	/** 현재 CurrentAmbientDarkness에 맞춰 기본/보조 프레넬 림 머티리얼 파라미터를 갱신한다. */
	void UpdateBaseRimParameters(bool bForce = false);

	/** 월드 내 직사광·스카이라이트 캐시를 필요 시 갱신한다. */
	void RefreshWorldLightsCache();

	/** 이 캐릭터를 조종하는 로컬 플레이어인지. */
	bool IsLocallyViewed() const;

	const FknightStatusFeedback* GetActiveStatus() const;

	/** StatusTag를 부여한 활성 GameplayEffect의 최대 중첩 수를 조회한다(없으면 1). */
	int32 QueryStatusStackCount(const FGameplayTag& StatusTag) const;

	/** 활성 상태이상의 LoopParticle을 생성·제거하고 중첩 수에 맞춰 스케일을 갱신한다. */
	void StartStatusParticle(const FknightStatusFeedback& Status);
	void UpdateStatusParticleScale(const FknightStatusFeedback& Status) const;
	void ClearStatusParticle();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OverlayInstance;

	/** 기본 테두리 빛. 이름이 BaseRimInstanceName이라 CanTakeOverlay가 알아본다. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BaseRimInstance;

	/** 흑관 망토 등 예외 파츠용 얇은 최외곽 보조 테두리 빛. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SubtleBaseRimInstance;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> StatusParticleComponent;

	static const FName BaseRimInstanceName;
	static const FName SubtleBaseRimInstanceName;

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
	TArray<TWeakObjectPtr<UMeshComponent>> OverlayMeshes;
	TArray<TWeakObjectPtr<UDirectionalLightComponent>> CachedDirectionalLights;
	TArray<TWeakObjectPtr<USkyLightComponent>> CachedSkyLights;
	TMap<FGameplayTag, FDelegateHandle> TagHandles;
	FDelegateHandle SuperArmorHandle;

	/** 보이는 상태이상의 목록 번호. 없으면 INDEX_NONE. */
	int32 ActiveIndex = INDEX_NONE;
	int32 ActiveStackCount = 1;
	bool bSuperArmor = false;
	bool bWorldLightsCached = false;
	float ActiveTime = 0.f;
	float OverlayRefreshAge = 0.f;
	float ScreenPulseAge = 0.f;
	float TargetAmbientDarkness = 0.f;
	float CurrentAmbientDarkness = 0.f;
	float AppliedAmbientDarkness = -1.f;
	float EffectiveBaseRimIntensity = 0.f;
	float EffectiveExcludedRimIntensity = 0.f;
};
