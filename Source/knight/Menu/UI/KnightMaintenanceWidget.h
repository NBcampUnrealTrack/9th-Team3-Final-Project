#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "UObject/PrimaryAssetId.h"
#include "Types/SlateEnums.h"
#include "Menu/UI/KnightMaintenanceTransition.h"
#include "KnightMaintenanceWidget.generated.h"

class UAudioComponent;
class UCommonButtonBase;
class UCommonButtonStyle;
class USoundBase;
class UTexture2D;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UCommonTextBlock;
class UImage;
class UKnightHoloGlass;
class UKnightMaintenanceProjection;
class UScaleBox;
class UBorder;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;
class UknightCraftRecipeDefinition;
class UknightPartItemDefinition;
class UknightWeaponItemDefinition;
class UknightSocketItemDefinition;
class UKnightMaintenanceEntryWidget;
class UKnightEquipmentPreviewWidget;
class USizeBox;
class UknightProgressionSubsystem;
class UCanvasPanel;
class UHorizontalBox;
class UEditableTextBox;
class UKnightInventoryEntryWidget;
class UknightItemDefinition;
class UknightMaterialItemDefinition;
enum class EKnightWeaponUpgradeOutcome : uint8;

enum class EKnightMaintenanceDestination : uint8
{
	Crafting,
	Enhancement,
	Sockets
};

DECLARE_DELEGATE_OneParam(FKnightMaintenanceSlotFocused, FGameplayTag);

/**
 * 로비 정비 목적지에서 재사용하는 화면. 제작 목적지는 제작/장비/소재 탭을 제공하고,
 * 강화와 소켓은 각각 기존 기능 패널만 연다.
 */
UCLASS()
class KNIGHT_API UKnightMaintenanceWidget : public UUserWidget
{
	GENERATED_BODY()
	friend class UKnightMaintenanceTransition;
	friend struct FKnightTutorialMaintenanceCheck;
	friend struct FKnightTutorialSocketCheck;
	friend struct FKnightTutorialIntegrationCheck;
	friend struct FKnightMaintenanceCorrectionsCapture;
	friend struct FKnightCraftUnlockCapture;
	friend struct FKnightCraftPreviewCapture;
	friend class UknightMaintenanceEntranceCheckCommandlet;
public:
	static TSubclassOf<UKnightMaintenanceWidget> GetSharedWidgetClass();
	bool Open(EKnightMaintenanceDestination InDestination, bool bStartInMaterials = false);
	bool CanUseMaintenance() const;
	bool OpenEnhancementWeapon(FPrimaryAssetId WeaponId);
	void RestoreWeaponEquipmentSelection();
	bool IsEnhancementNavigationBlocked() const;
	bool IsMaterialsViewOpen() const { return Destination == EKnightMaintenanceDestination::Crafting && Category == 4; }
	bool IsMaterialQuantityInputFocused() const;
	void Close();
	void BeginEntrance(UWidget* Footer, FSimpleDelegate Finished);
	void BeginExit(UWidget* Footer, UCanvasPanel* Home, FSimpleDelegate Finished);
	void TickExit(float DeltaTime);
	void CancelTransition();
	bool IsTransitionActive() const { return EntranceTransition && EntranceTransition->IsActive(); }
	bool IsTransitionExiting() const { return EntranceTransition && EntranceTransition->IsExiting(); }
	EKnightMaintenanceDestination GetDestination() const { return Destination; }
	/** Q/E, LB/RB. 제작이 아니면 재료 탭 건너뜀. */
	void CycleInfoTab(int32 Direction);
	/** Tab, RT: Crafting's three modes in turn. */
	void CycleMode();
	/** Materials with a pick: Left/Right step the sale quantity, X sells all. Equipment: Y enhances. False leaves the key. */
	bool HandleCraftingShortcutKey(const FKey& Key);
	/** 목록 줄에서 Enter = 실행. false면 키를 그대로 넘긴다. */
	bool HandleConfirmKey();
	/** Esc: 제작 확인 창 먼저 닫기. 닫을 게 없으면 false. */
	bool HandleBack();
	bool IsCraftResultOpen() const { return CraftedPart != nullptr; }
	bool HasOpenDialog() const { return IsCraftResultOpen() || (Panel_Confirm && Panel_Confirm->IsVisible()); }
	/** The main-menu footer is a sibling above this screen's modal layer. */
	FSimpleDelegate OnDialogVisibilityChanged;
	FReply HandleCraftResultKey(const FKeyEvent& KeyEvent);
	UWidget* GetFocusButton() const;
	bool UsesNavigationFeedback() const { return bNavigationFeedback; }
	void NotifyNavigationInput() { bNavigationFeedback = true; }

	/** 탭·부위 선택 시 카메라 이동용. Open에서는 안 보냄(전신 시작). */
	FKnightMaintenanceSlotFocused OnSlotFocused;
	DECLARE_DELEGATE_OneParam(FEnhancementShortcutRequested, FPrimaryAssetId);
	FEnhancementShortcutRequested OnEnhancementShortcutRequested;

protected:
	bool bMaintenanceOpen = false;
	FString MaintenanceProfileId;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Entrance") FKnightMaintenanceEntranceSettings EntranceSettings;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Entrance") TObjectPtr<UMaterialInterface> EntranceRevealMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Entrance") TObjectPtr<UMaterialInterface> EntranceScanMaterial;
	UPROPERTY(Transient) TObjectPtr<UKnightMaintenanceTransition> EntranceTransition;
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	bool bNavigationFeedback = true;

	UPROPERTY(Transient) TObjectPtr<UKnightHoloGlass> LeftGlass;
	UPROPERTY(Transient) TObjectPtr<UKnightHoloGlass> RightGlass;

	/** Cooked artwork references, used only by the Enhancement destination. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement Presentation")
	TObjectPtr<UTexture2D> EnhancementBackgroundTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement Presentation")
	TObjectPtr<UTexture2D> EnhancementPanelTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement Presentation")
	TObjectPtr<UTexture2D> EnhancementButtonTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement Presentation")
	TSubclassOf<UCommonButtonStyle> EnhancementActionStyle;

	/** 정비 피드백 소리(2D). 비우면 나지 않는다. 기본값은 /Game/Knight/UI/Sounds/Workshop(항상 쿠킹되는 폴더). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> EquipSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/Workshop/SC_UI_Equip_HeavyLatch.SC_UI_Equip_HeavyLatch")));
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> SocketEquipSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/Workshop/SC_UI_Socket_Module_Core.SC_UI_Socket_Module_Core")));
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> ConfirmSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/S_UI_Confirm.S_UI_Confirm")));
	/** 제작 성공과 강화 성공에 함께 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> SuccessSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/Workshop/UI_Upgrade_Success_v2.UI_Upgrade_Success_v2")));
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> UpgradeFailSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/Workshop/SC_UI_Upgrade_Fail.SC_UI_Upgrade_Fail")));
	/** 강화 게이지가 모이고 떨리는 동안 반복(반복 웨이브여야 한다). 결과가 나오면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Sound")
	TSoftObjectPtr<USoundBase> UpgradeProgressLoopSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Knight/UI/Sounds/Workshop/UI_Craft_Upgrade_Progress_Loop.UI_Craft_Upgrade_Progress_Loop")));
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> UpgradeProgressAudio;
	void PlayMaintenanceSound(const TSoftObjectPtr<USoundBase>& Sound);
	void StopUpgradeProgressSound();
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement Presentation")
	TSubclassOf<UCommonButtonStyle> EnhancementRowStyle;
	/** Dedicated UI light masks. Hard references in the maintenance WBP keep them available when cooked. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX")
	TObjectPtr<UMaterialInterface> EnhancementFragmentMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX")
	TObjectPtr<UMaterialInterface> EnhancementEchoMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX")
	TObjectPtr<UMaterialInterface> EnhancementFieldGlowMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX", meta=(ClampMin="0.05"))
	float EnhancementGatherDuration = .46f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX", meta=(ClampMin="0.05"))
	float EnhancementHoldDuration = .28f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Enhancement VFX", meta=(ClampMin="0.05"))
	float EnhancementReleaseDuration = .86f;

	/** Full-height raster surfaces shared by Enhancement and Sockets only. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Industrial Presentation")
	TObjectPtr<UTexture2D> IndustrialSidePanelTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Socket Presentation")
	TObjectPtr<UTexture2D> SocketBackgroundTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Socket Presentation")
	TSubclassOf<UCommonButtonStyle> SocketSlotStyle;

	/** High-resolution Crafting side artwork, displayed at its original aspect ratio. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Crafting Presentation")
	TObjectPtr<UTexture2D> CraftingPanelTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Crafting Presentation")
	TObjectPtr<UTexture2D> CraftingButtonTexture;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Crafting Presentation")
	TSubclassOf<UCommonButtonStyle> CraftingControlStyle;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Crafting Presentation")
	TSubclassOf<UCommonButtonStyle> CraftingMainTabStyle;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Maintenance|Crafting Presentation")
	TSubclassOf<UCommonButtonStyle> CraftingRowStyle;

	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Craft;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Weapon;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Armor;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Head;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Torso;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Legs;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Arms;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_SlotWeapon;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UScrollBox> List_Items;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_Status;

	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UImage> Img_Selected;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_PartName;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_PartState;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_PartDesc;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_Bonus;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_InfoSpec;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_InfoSet;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_InfoMaterial;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidgetSwitcher> Switcher_Info;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UVerticalBox> Stats_Rows;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_SetInfo;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_ActiveSets;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UVerticalBox> Box_Materials;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_StageReq;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Execute;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_Unequip;
	/** 제작 확인 창. 공용 모달은 knightUI 모듈이라 여기서 못 씀. */
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Panel_Confirm;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_ConfirmTitle;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Txt_ConfirmBody;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_ConfirmOk;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonButtonBase> Btn_ConfirmCancel;

private:
	friend class UknightEnhancementPreviewCheckCommandlet;
	friend class UknightCraftResultCheckCommandlet;
	friend class UknightEquipmentActionCheckCommandlet;
	void BuildCraftResultDialog();
	struct FCraftQuantityChange
	{
		FText Label;
		int32 Before;
		int32 After;
	};
	void OpenCraftResult(const UknightPartItemDefinition* Part, TConstArrayView<FCraftQuantityChange> Changes = {});
	void CloseCraftResult(bool bRestoreFocus);
	void EquipCraftResult();
	void RefreshCraftingAfterTransaction();
	bool TryEquipOwnedPart(const UknightPartItemDefinition* Part, FText& FailureReason);
	UPROPERTY(Transient) TObjectPtr<UWidget> CraftResultPanel;
	UPROPERTY(Transient) TObjectPtr<UImage> CraftResultIcon;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CraftResultName;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> CraftResultChanges;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CraftResultError;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> CraftResultEquip;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> CraftResultBack;
	UPROPERTY(Transient) TObjectPtr<const UknightPartItemDefinition> CraftedPart;
	FString CraftedProfileId;
	TMap<TWeakObjectPtr<UWidget>, bool> CraftResultBlockedWidgets;

	struct FResultValuePulse
	{
		TWeakObjectPtr<UTextBlock> Text;
		FText Value;
		FSlateColor BaseColor;
		float TimeLeft;
	};
	TArray<FResultValuePulse> ResultValuePulses;
	void PulseResultValue(UTextBlock* Text);
	void TickResultValues(float DeltaTime);
	void ClearResultValues();
	void ApplyCraftingPresentation();
	void SyncCraftingPreview(const UknightPartItemDefinition* Equipped = nullptr);
	UPROPERTY(Transient) TObjectPtr<UKnightEquipmentPreviewWidget> CraftingPreview;
	UPROPERTY(Transient) TObjectPtr<USizeBox> CraftingPreviewFrame;
	void StyleCraftingEntry(UKnightMaintenanceEntryWidget* Entry);
	void ApplyDestinationLayout();
	UPROPERTY(Transient) TObjectPtr<UBorder> MaintenanceBackdrop;
	enum class EFocusList : uint8 { None, Crafting, Enhancement, Equipment, Picker, SocketSlots, SocketItems };
	struct FFocusRow
	{
		UCommonButtonBase* Button;
		FName Id;
	};
	struct FFocusReturn
	{
		EFocusList List = EFocusList::None;
		FName Id;
		int32 Index = INDEX_NONE;
		float Scroll = 0.f;
		TWeakObjectPtr<UWidget> Control;
	};
	UScrollBox* GetFocusRows(EFocusList List, TArray<FFocusRow>& Rows) const;
	FFocusReturn RememberFocus(EFocusList List, int32 SelectedIndex = INDEX_NONE) const;
	FFocusReturn RememberDialogFocus() const;
	void RestoreFocus(const FFocusReturn& Return);
	FFocusReturn DialogFocus;
	TMap<TWeakObjectPtr<UWidget>, ESlateVisibility> ConfirmBlockedWidgets;
	FFocusReturn CraftResultFocus;
	FFocusReturn EquipmentShortcutFocus;

	void StartDetailTransition();
	void TickDetailTransition(float DeltaTime);
	void ResetDetailTransition();
	TArray<TPair<TWeakObjectPtr<UWidget>, float>> DetailTransitionWidgets;
	float DetailTransitionElapsed = 0.f;

	enum class EConfirmAction : uint8 { Craft, EquipSocket, UnequipSocket };
	struct FPendingConfirm
	{
		EConfirmAction Action = EConfirmAction::Craft;
		FPrimaryAssetId Item;
		FPrimaryAssetId Assignment;
		int32 Index = INDEX_NONE;
	};
	FPendingConfirm PendingConfirm;
	void ShowConfirm(bool bShow, bool bRestoreFocus = true);
	void ShowActionConfirmation(FPendingConfirm Action, const FText& Title, const FText& Body, const FText& Label);
	void AcceptActionConfirmation();
	UFUNCTION() void HandleProgressionChanged();
	UFUNCTION() void HandleActiveSlotChanged(const FString& SlotId);
	UFUNCTION() void HandleSaveFinished(bool bSuccess);
	UFUNCTION() void HandleMaterialQuantityCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	void SetCategory(int32 NewCategory, bool bFromPlayer);
	void SetSlot(FGameplayTag NewSlot, bool bFromPlayer);
	void SetInfoTab(int32 NewTab);
	void RebuildList(bool bRestoreFocus = true);
	void EnsureStatRows();
	void RefreshDetails();
	void RefreshMaterials(const UknightCraftRecipeDefinition* Recipe, UknightProgressionSubsystem* Progression);
	void RefreshWeaponUpgradePanel();
	void RebuildEnhancementTarget(bool bRestoreFocus = true);
	void BuildEnhancementPresentation();
	UWidget* BuildEnhancementPreview();
	void SyncEnhancementVisualLayout();
	void CaptureEnhancementIdleTransform();
	void RestoreEnhancementIdleTransform();
	void ResetEnhancementBars();
	void StartEnhancementBars(EKnightWeaponUpgradeOutcome Outcome);
	void TickEnhancementBars(float DeltaTime);
	void ApplyEnhancementBars();
	void SelectEnhancementWeapon(FPrimaryAssetId WeaponId);
	void RefreshEnhancementDetails();
	const UknightWeaponItemDefinition* GetEnhancementTarget(bool& bComplete) const;
	void RebuildSocketList();
	void BuildSocketPresentation();
	void RefreshSocketDetails();
	void SelectSocketSlot(int32 SlotIndex);
	void SelectSocketCandidate(const UknightSocketItemDefinition* Item);
	bool CanEditSocketProfile() const;
	bool CanEquipSocketCandidate(int32 SlotIndex, const UknightSocketItemDefinition* Item) const;
	void RequestSocketEquip(bool bShowConfirmation = false);
	void RequestSocketUnequip(bool bShowConfirmation = false);
	void RequestWeaponUpgrade();
	void RefreshTabButtons();
	void RebuildEquipmentSlots(bool bRestoreFocus);
	void RefreshNearbyEquipmentAction(bool bOccupied);
	void ResetNearbyEquipmentAction();
	void UpdateNearbyEquipmentActionLayout();
	void RequestNearbyEquipmentReplacement();
	void RequestNearbyWeaponEnhancement();
	void SelectEquipmentSlot(FGameplayTag SlotTag);
	void RefreshEquipmentDetails();
	void OpenEquipmentPicker();
	void RebuildEquipmentPicker();
	void RefreshEquipmentPickerPreview();
	void CloseEquipmentPicker(bool bRestoreFocus);
	void ConfirmEquipmentReplacement();
	bool GetCompatibleOwnedEquipment(FGameplayTag SlotTag, TArray<const UknightPartItemDefinition*>& OutParts) const;
	const UknightPartItemDefinition* GetEquippedInSelectedSlot(bool& bComplete) const;
	void RefreshCurrency();
	void RefreshMaterialContainer();
	void RefreshMaterialDetails();
	void SelectMaterial(const UknightItemDefinition* Item);
	void SetMaterialSaleQuantity(int32 Quantity);
	void ChangeMaterialSaleQuantity(int32 Delta);
	void SetMaterialSaleQuantityToMax();
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> MaterialMaxButton;
	/** Crafting: what the row state colors mean, under the list. */
	UPROPERTY(Transient) TObjectPtr<UWidget> CraftingLegend;
	/** Bottom key row and the caption style its labels copy. Rebuilt when what ←→ and Enter do changes. */
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> CraftingHints;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CraftingHintStyle;
	int32 CraftingHintsShown = -1;
	void OpenMaterialSaleConfirmation();
	void CloseMaterialSaleConfirmation(bool bRestoreFocus);
	void ConfirmMaterialSale();
	void RestoreMaterialFocus();
	const UknightMaterialItemDefinition* GetSelectedMaterial() const;
	void SelectEntry(UKnightMaintenanceEntryWidget* Entry);
	void HandleEntryClicked(UKnightMaintenanceEntryWidget* Entry);
	void HandleEntryFocused(UKnightMaintenanceEntryWidget* Entry);
	void RequestExecute();
	void ExecuteSelection();
	void UnequipSelection();
	UknightProgressionSubsystem* GetProgression() const;

	int32 Category = 0; // 0 제작, 1 강화, 2 장비, 3 소켓, 4 소재(후속 단계용 컨테이너)
	EKnightMaintenanceDestination Destination = EKnightMaintenanceDestination::Crafting;
	int32 InfoTab = 0;  // 0 스펙, 1 세트, 2 재료
	FGameplayTag Slot;
	bool bBusy = false;
	FText ExecuteLockReason;
	FText UnequipLockReason;
	FText UpgradeResultMessage;
	FText UpgradeSaveStatusMessage;
	FPrimaryAssetId EnhancementTargetId;
	FString EnhancementTargetProfileId;
	int32 EnhancementQuotedLevel = INDEX_NONE;
	FPrimaryAssetId PendingUpgradeWeaponId;
	FString PendingUpgradeProfileId;
	bool bAwaitingUpgradeSave = false;
	bool bUpgradeSaveFailed = false;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> EnhancementTargetButton;
	UPROPERTY(Transient) TArray<TObjectPtr<UKnightMaintenanceEntryWidget>> EnhancementWeaponRows;
	UPROPERTY(Transient) TObjectPtr<UWidget> EnhancementColumns;
	UPROPERTY(Transient) TObjectPtr<UKnightMaintenanceProjection> EnhancementProjection;
	void MountWorkstation();
	void TickInspection(const FGeometry& Geometry, float DeltaSeconds);
	/** Crafting: draws both glass leaves at CraftingTilt and lays every control of their columns onto that projection. */
	/** Crafting and Sockets: the side glass stands at its tilt and the rows on it follow the same perspective. */
	void ProjectSidePanels(const FGeometry& Geometry, float DeltaSeconds);
	/** The detail glass shows only once something is picked; it fades in and out with the selection. */
	void TickCraftingDetail(float DeltaSeconds);
	void RefreshCraftingHints();
	/** Sizes and places the crafting mode switch on the left glass's top edge (flat layout units). */
	void AlignModeSwitch(const FGeometry& Glass, float Scale);
	/** Puts a slot action chip into the right panel's action row, before Unequip. */
	void AddEquipmentAction(UCommonButtonBase* Action);
	float CraftingDetailAlpha = 0.f;
	/** Bottom offset of the right content and glass, fitted to the content. Negative until first shown. */
	float CraftingDetailBottom = -1.f;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CraftingActionReason;
	UPROPERTY(Transient) TObjectPtr<UKnightMaintenanceProjection> Inspection;
	UPROPERTY(Transient) TObjectPtr<UKnightMaintenanceProjection> ArmoryLight;
	TWeakObjectPtr<class AKnightMaintenanceCameraRig> InspectionRig;
	float InspectionAge = 2.f;
	void PoseWorkstation(float Open);
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanel>> LeftMounts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanel>> RightMounts;
	UPROPERTY(Transient) TObjectPtr<UWidget> EnhancementArtwork;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> EnhancementOwnedList;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> EnhancementListStatus;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> EnhancementLevels;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> EnhancementIncrease;
	UPROPERTY(Transient) TObjectPtr<UImage> EnhancementWeaponImage;
	UPROPERTY(Transient) TObjectPtr<UScaleBox> EnhancementIconScale;
	FWidgetTransform EnhancementIdleIconTransform;
	FWidgetTransform EnhancementIdleScaleTransform;
	FVector2D EnhancementIdleIconPivot;
	FVector2D EnhancementIdleScalePivot;
	bool bEnhancementIdleCaptured = false;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> EnhancementBarCanvas;
	UPROPERTY(Transient) TObjectPtr<UWidget> EnhancementPreviewHost;
	UPROPERTY(Transient) TObjectPtr<UWidget> EnhancementPreviewAnchor;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> EnhancementBars;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> EnhancementFragmentPalettes;
	TArray<float> EnhancementTrailLengths;
	TArray<float> EnhancementTrailOpacities;
	UPROPERTY(Transient) TObjectPtr<UImage> EnhancementFieldGlow;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> EnhancementGlowMID;
	enum class EEnhancementBarPhase : uint8 { Idle, Rising, Trembling, Success, Failure, Transparent };
	EEnhancementBarPhase EnhancementBarPhase = EEnhancementBarPhase::Idle;
	float EnhancementBarElapsed = 0.f;
	TArray<FVector2D> EnhancementBarPositions;
	TArray<float> EnhancementBarOpacities;
	TArray<FVector2D> EnhancementBarResultPositions;
	TArray<float> EnhancementBarResultOpacities;
	bool bEnhancementBarsSucceeded = false;
	UPROPERTY(Transient) TObjectPtr<UImage> EnhancementMaterialImage;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> UpgradePanel;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> EnhancementDetailPage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeHeading;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeAttack;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> EnhancementStatsText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeMoney;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> EnhancementOwnedMoney;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeGate;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeGateCount;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeChance;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> UpgradeResult;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> UpgradeButton;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CurrencyText;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> MaterialSalePage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> MaterialOwnedText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> MaterialUnitPriceText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> MaterialTotalText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> MaterialFeedbackText;
	UPROPERTY(Transient) TObjectPtr<UEditableTextBox> MaterialQuantityInput;
	UPROPERTY(Transient) TArray<TObjectPtr<UKnightInventoryEntryWidget>> MaterialEntries;
	FPrimaryAssetId SelectedMaterialId;
	FPrimaryAssetId PendingMaterialId;
	FString PendingMaterialProfileId;
	int32 MaterialSaleQuantity = 0;
	int32 PendingMaterialQuantity = 0;
	bool bMaterialSaleConfirmOpen = false;
	bool bMaterialSaleSaveFailureShown = false;
	bool bAwaitingMaterialSaleSave = false;
	FText MaterialSaleFeedback;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> InfoPreviousButton;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> InfoNextButton;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> PreviewStatusText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedSetFooterText;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonButtonBase>> EquipmentSlotButtons;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> EquipmentReplaceButton;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> EquipmentEnhanceButton;
	FGameplayTag EquipmentReplaceTarget;
	FString EquipmentReplaceProfile;
	FPrimaryAssetId EquipmentEnhanceWeaponId;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonButtonBase>> EquipmentPickerButtons;
	UPROPERTY(Transient) TArray<TObjectPtr<const UknightPartItemDefinition>> EquipmentPickerParts;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> EquipmentPickerList;
	UPROPERTY(Transient) TObjectPtr<USizeBox> EquipmentPickerPreviewFrame;
	UPROPERTY(Transient) TObjectPtr<const UknightPartItemDefinition> EquipmentPickerCandidate;
	FGameplayTag SelectedEquipmentSlot;
	bool bEquipmentPickerOpen = false;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonButtonBase>> SocketListButtons;
	UPROPERTY(Transient) TObjectPtr<UWidget> SocketColumns;
	UPROPERTY(Transient) TObjectPtr<UWidget> SocketArtwork;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> SocketOwnedList;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> SocketSlotHost;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketListStatus;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketAssignmentSummary;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketCandidateText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketPlateTitle;
	UPROPERTY(Transient) TObjectPtr<UImage> SocketPlateIcon;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketFeedbackText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketDetailTitle;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketDetailDescription;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketEffectsText;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> SocketEquipButton;
	UPROPERTY(Transient) TObjectPtr<UCommonButtonBase> SocketUnequipButton;
	FString SocketSelectionProfileId;
	FPrimaryAssetId SelectedSocketAssignmentId;
	FText SocketFeedback;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonButtonBase>> SocketSlotButtons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonButtonBase>> SocketCandidateButtons;
	TArray<FPrimaryAssetId> SocketCandidateIds;
	UPROPERTY(Transient) TObjectPtr<const UknightSocketItemDefinition> SelectedSocketItem;
	FPrimaryAssetId SelectedSocketCandidateId;
	int32 SelectedSocketSlot = INDEX_NONE;
	bool bAwaitingSocketSave = false;
	bool bSocketSaveFailed = false;
	FString PendingSocketProfileId;
	UPROPERTY(Transient) TObjectPtr<const UknightPartItemDefinition> SelectedPart;
	UPROPERTY(Transient) TObjectPtr<const UknightCraftRecipeDefinition> SelectedRecipe;
	UPROPERTY(Transient) TArray<TObjectPtr<UKnightMaintenanceEntryWidget>> Entries;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> StatLabelTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> StatCurrentTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> StatArrowTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> StatAfterTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> StatDeltaTexts;
};
