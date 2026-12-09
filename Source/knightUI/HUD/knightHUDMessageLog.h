#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "Engine/DataAsset.h"
#include "Character/knightPartHealthComponent.h"
#include "Monster/knightMonsterReadout.h"
#include "knightHUDMessageLog.generated.h"

class UCommonTextBlock;
class UCommonTextStyle;
class USoundBase;
class UVerticalBox;
class UknightVM_PlayerStatus;
class UknightMonsterDefinition;
class UKnightTutorialLessonPopup;

USTRUCT(BlueprintType)
struct KNIGHTUI_API FknightVoiceSubtitle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	TSoftObjectPtr<USoundBase> Voice;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", meta=(MultiLine=true))
	FText Line;
};

/** [AI] 대사 하나와, 같은 대사를 다시 하기까지 기다리는 시간. */
USTRUCT(BlueprintType)
struct KNIGHTUI_API FknightMonsterReadoutLine
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", meta=(MultiLine=true))
	FText Line;

	/** 패링 경직처럼 자주 오는 판독은 길게 둬 같은 말을 되풀이하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", meta=(ClampMin=0, Units="s"))
	float Cooldown = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	TSoftObjectPtr<USoundBase> Voice;
};

/** What the HUD message log says: the subtitle of each pilot voice line and the notices for the Knight's parts. */
UCLASS(BlueprintType)
class KNIGHTUI_API UknightHUDMessageData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	TArray<FknightVoiceSubtitle> VoiceSubtitles;

	/** Notice when a part breaks, in EknightBodyPart order (head, torso, arms, legs). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", EditFixedSize)
	TArray<FText> PartBrokenLines = { FText(), FText(), FText(), FText() };

	/** Voice for each PartBrokenLines entry, in the same body part order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", EditFixedSize)
	TArray<TSoftObjectPtr<USoundBase>> PartBrokenVoices = { nullptr, nullptr, nullptr, nullptr };

	/**
	 * 보스 부위가 부서질 때 [SYSTEM] 줄 (#1075). {0}은 부위 데이터의 DisplayName(꼬리·왼날개 등).
	 * 비우면 알리지 않는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	FText BossPartBrokenFormat = NSLOCTEXT("knightHUDMessageLog", "BossPartBroken", "{0} 파괴");

	/**
	 * 몬스터 상태 판독(UknightHUDMonsterReadout)이 뜰 때 [AI]가 하는 말. 몬스터 정의의 ReadoutTexts에 AssistantLine이 있으면
	 * 그 문장을 대신 쓴다(쿨타임은 여기 값).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", meta=(ForceInlineRow))
	TMap<EknightMonsterReadout, FknightMonsterReadoutLine> MonsterReadoutLines;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	FText VoiceSpeaker = NSLOCTEXT("knightHUDMessageLog", "VoiceSpeaker", "[AI]");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	FText SystemSpeaker = NSLOCTEXT("knightHUDMessageLog", "SystemSpeaker", "[SYSTEM]");

	/** 방어력 감소(방깎) 최초 진입(0 -> 1+중첩) 시 [SYSTEM] 로그 문구 (#915). 음성 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	FText DefenseDownAppliedLine = NSLOCTEXT("knightHUDMessageLog", "DefenseDownApplied", "외부 장갑 부식, 방어 효율이 떨어집니다.");

	/** 방어력 감소(방깎) 최대(3중첩) 도달 시 [SYSTEM] 로그 문구 (#915). 음성 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD")
	FText DefenseDownCriticalLine = NSLOCTEXT("knightHUDMessageLog", "DefenseDownCritical", "장갑 부식 심화, 방어 효율이 크게 떨어집니다.");

	/** 방깎 [SYSTEM] 알림 단계별 재출력 쿨타임(초). 연속 피격 도배 방지 (#915). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|HUD", meta=(ClampMin=0, Units="s"))
	float DefenseDownNoticeCooldown = 10.f;
};

/**
 * Message log at the bottom centre of the HUD, like the comms feed of a mech cockpit: a new line comes in at the bottom and
 * pushes the older ones up; each line fades after LineTime and at most MaxLines are shown.
 *
 * Shows the subtitle of every pilot voice line when it starts playing (only while subtitles are on in the settings), and
 * a system notice when one of the Knight's parts breaks. Other code can add lines with AddLine.
 * Lines go into Box_Lines (a vertical box aligned to the bottom).
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDMessageLog : public UUserWidget
{
	GENERATED_BODY()

	friend struct FKnightDefenseDownHUDTestAccess;

public:
	/** Adds a line. bSystem picks the system speaker and color instead of the pilot's. */
	UFUNCTION(BlueprintCallable, Category="Knight|HUD")
	void AddLine(const FText& Text, bool bSystem);

	/** 몬스터 상태 판독에 맞는 [AI] 대사를 한 줄 넣는다. 그 판독의 쿨타임 안이면 넣지 않는다. */
	void AddMonsterReadoutLine(EknightMonsterReadout Type, const UknightMonsterDefinition* Definition);

	/**
	 * 전투 중 대사를 지우고 이후에는 AddFinishLine으로 전달된 결과 대사만 받는다.
	 */
	void BeginFinish();
	/** 종료 연출 대사. BeginFinish 뒤에도 들어간다. */
	void AddFinishLine(const FText& Text, bool bSystem);
	void ClearLines();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UVerticalBox> Box_Lines;

	/** Hard reference so the lines are packaged with the HUD. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD")
	TObjectPtr<UknightHUDMessageData> Messages;

	UPROPERTY(EditAnywhere, Category="Knight|HUD")
	TSubclassOf<UCommonTextStyle> LineStyle;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor VoiceColor = FLinearColor(FColor(0xBF, 0xE6, 0xFF));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor SystemColor = FLinearColor(FColor(0xFF, 0xB0, 0x8A));

	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=1))
	int32 MaxLines = 2;

	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0.5, Units="s"))
	float LineTime = 4.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0.01, Units="s"))
	float SlideTime = 0.25f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0.01, Units="s"))
	float FadeTime = 0.35f;

private:
	struct FLine
	{
		TWeakObjectPtr<UCommonTextBlock> Text;
		FSlateFontInfo BaseFont;
		float Age = 0.f;
		/** Seconds left of the fade once the line is pushed out or expires; below 0 while it stays. */
		float FadeLeft = -1.f;
		bool bDefenseDownNotice = false;
	};

	void RefreshGuideSize();
	void SizeLine(FLine& Line);
	void AddLineInternal(const FText& Text, bool bSystem, bool bDefenseDownNotice = false);
	void BindPlayerStatusViewModel(UknightVM_PlayerStatus* VM);
	void UpsertDefenseDownLine(const FText& Text);
	void HandleDefenseDownChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId);
	void HandleVoiceStarted(USoundBase* Voice);
	void HandleWeaponSkillGuide(UKnightTutorialLessonPopup* Popup, bool bAnnounce);
	TWeakObjectPtr<UKnightTutorialLessonPopup> WeaponSkillPopup;
	void HandlePartBroken(EknightBodyPart Part);
	void HandleBossPartBroken(const FText& PartName);
	/** 결정 기믹 안내(UknightMonsterCrystalSubsystem::OnHint)를 [AI] 줄로. */
	void HandleCrystalHint(const FText& Line, const TSoftObjectPtr<USoundBase>& Voice);
	void PlayVoicedLine(const FText& Line, const TSoftObjectPtr<USoundBase>& Voice, bool bCanExpire);
	bool Tick(float DeltaTime);
	void StartFade(FLine& Line);

	TArray<FLine> Lines;
	/** BeginFinish 뒤. 종료 대사 말고는 받지 않는다. */
	bool bFinishOnly = false;
	/** 판독마다 마지막으로 대사를 한 시각(실제 시간). */
	TMap<EknightMonsterReadout, double> ReadoutLineTimes;
	TMap<FSoftObjectPath, FText> PendingVoiceLines;
	/** Pixels the lines still sit below their layout slot after a new line pushed them up. */
	float SlideOffset = 0.f;
	float SlideSpeed = 0.f;
	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle VoiceHandle;
	FDelegateHandle PartHandle;
	FDelegateHandle BossPartHandle;
	TWeakObjectPtr<class UknightVM_BossStatus> BossViewModel;
	FDelegateHandle CrystalHintHandle;
	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	TWeakObjectPtr<class APawn> LastDefenseDownPawn;
	int32 LastDefenseDownStacks = 0;
	double LastDefenseDownAppliedTime = -1000.0;
	double LastDefenseDownCriticalTime = -1000.0;
};
