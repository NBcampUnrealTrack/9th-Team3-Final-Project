#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "knightUISettings.generated.h"

class USoundBase;
class UknightConfirmModal;
class UknightPauseMenu;
class UknightPrimaryGameLayout;
class UknightRaidResultScreen;
class UknightTutorialDefeatScreen;

/** Project Settings > Game > Knight UI. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Knight UI"))
class KNIGHTUI_API UknightUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Root layout Blueprint created for the local player on gameplay maps. */
	UPROPERTY(EditAnywhere, Config, Category="Layout")
	TSoftClassPtr<UknightPrimaryGameLayout> PrimaryGameLayoutClass;

	/** Shared confirmation dialog shown by UknightConfirmModal::Show. */
	UPROPERTY(EditAnywhere, Config, Category="Layout")
	TSoftClassPtr<UknightConfirmModal> ConfirmModalClass;

	/** Pause menu that AknightHUD opens on Esc. */
	UPROPERTY(EditAnywhere, Config, Category="Layout")
	TSoftClassPtr<UknightPauseMenu> PauseMenuClass;

	/** Raid result that AknightHUD opens when the raid succeeds or fails. */
	UPROPERTY(EditAnywhere, Config, Category="Layout")
	TSoftClassPtr<UknightRaidResultScreen> RaidResultScreenClass;

	/** Tutorial defeat (restart / return to lobby) that AknightHUD opens when the player dies in the tutorial. */
	UPROPERTY(EditAnywhere, Config, Category="Layout")
	TSoftClassPtr<UknightTutorialDefeatScreen> TutorialDefeatScreenClass;

	/** Seconds between refreshes of values that change without events (raid timer, late-bound boss). */
	UPROPERTY(EditAnywhere, Config, Category="ViewModels", meta=(ClampMin=0.05, Units="s"))
	float ViewModelRefreshInterval = 0.25f;

	/** Raid start: the Knight is spawned and the loading screen is gone. See UknightPilotVoice. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> SystemActivatedVoice;

	/** The raid enters combat for the first time. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> EnemyDetectedVoice;

	/** The Knight draws the sword (CombatStateTag). */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> CombatModeVoice;

	/** Health first drops to HealthWarningRatio or below. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> HealthWarningVoice;

	/** 토벌 완료 판독 대사. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> RaidSuccessVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> RaidDestroyedVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> RaidTimeUpVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TMap<FName, TSoftObjectPtr<USoundBase>> UltimateStartVoices;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> CoreExposedVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> ExecutionReadyVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> RepairKitGainVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> EnergyOverheatVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> BurnWarningVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> WeaponSkillReadyVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> UseRepairKitVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> RepairKitEmptyVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> PoiseWarningVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> GroggyVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> TutorialWeaponSkillVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> TimeWarning5MinVoice;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice")
	TSoftObjectPtr<USoundBase> TimeWarning1MinVoice;

	/** Tag the combat stance ability adds while the sword is drawn. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice", meta=(Categories="State"))
	FGameplayTag CombatStateTag;

	/** The sword is drawn often; CombatModeVoice plays at most once in this time. */
	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice", meta=(ClampMin=0, Units="s"))
	float CombatModeVoiceCooldown = 20.f;

	UPROPERTY(EditAnywhere, Config, Category="Pilot Voice", meta=(ClampMin=0, ClampMax=1))
	float HealthWarningRatio = 0.3f;

	/**
	 * 맞는 순간 화면 테두리(WBP_HUDLowHealth)와 체력 바 둘레(WBP_HUDPlayerStatus)를 붉게 비추는 규칙 (#1206).
	 * 화상·브레스·장판처럼 짧은 간격으로 계속 들어오는 피해에 매번 번쩍이지 않게, 피해가 DamageFlashQuietTime(초)보다 짧은 간격으로
	 * 이어지는 동안은 처음 한 번만 비춘다. 다만 한 번에 최대 체력의 DamageFlashStrongFraction 이상 깎이는 큰 타격은 그 사이에도 비춘다.
	 * 바 위의 바뀐 양 글자("-35")는 이와 상관없이 이어지는 피해를 더해서 보여 준다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Config, Category="HUD|Health Change", meta=(ClampMin=0, Units="s"))
	float DamageFlashQuietTime = 0.6f;

	UPROPERTY(EditAnywhere, Config, Category="HUD|Health Change", meta=(ClampMin=0, ClampMax=1))
	float DamageFlashStrongFraction = 0.08f;

	/** 지금 피해(최대 체력 대비 비율)가 비출 피해인지. 지난 피해로부터 지난 시간(초)을 함께 준다. */
	bool ShouldFlashDamage(float DamageFraction, double SinceLastDamage) const
	{
		return SinceLastDamage >= DamageFlashQuietTime || DamageFraction >= DamageFlashStrongFraction;
	}
};
