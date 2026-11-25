// Isolated standalone raid regression. Uses the real combat and ability paths, with controlled contacts.
#if WITH_EDITOR
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AIController.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "HUD/knightHUDMessageLog.h"
#include "Item/knightPartsComponent.h"
#include "Item/knightItemDefinitions.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "BrainComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextBlock.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HUD/knightHUDFrameStatus.h"
#include "HUD/knightHUDPlayerStatus.h"
#include "HUD/knightHUDRepairKit.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Screens/knightRaidResultScreen.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "ViewModels/knightVM_PlayerStatus.h"
#include "knightCharacter.h"

struct FKnightRaidHUDFeedbackCheck
{
	TWeakObjectPtr<UGameInstance> Instance;
	TWeakObjectPtr<APawn> FirstPawn;
	FString Out, Report;
	int32 Step = 0, Assertions = 0, Failures = 0, BurstHits = 0, RepairHits = 0, RepairInputAttempts = 0;
	double Next = 0., Deadline = 0., NextWorldTime = 0., RepairInputTime = 0.;
	float FullHealth = 0.f, BeforeBurstDisplay = 0.f, LastRepairHealth = 0.f;
	int32 BeforeKits = 0;
	bool bActionSlots = false, bDark = false;
	bool bWeaponIcons = false, bReloadIcons = false;
	int32 WeaponIndex = 0;
	bool bInputPrompts = false, bReloadPrompts = false;
	bool bFrameBackdrop = false;
	int32 PromptPass = 0;
	FKey PromptHeldKey;
	bool bMovedDuringBurst = false, bLastRepairHitHadTrail = false;

	bool Check(bool bPass, const TCHAR* Label)
	{
		++Assertions;
		if (!bPass) ++Failures;
		const FString Line = FString::Printf(TEXT("%s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Label);
		Report += Line + LINE_TERMINATOR;
		UE_LOG(LogTemp, Display, TEXT("RaidHUDFeedback %s"), *Line);
		return bPass;
	}

	bool Finish()
	{
		Report += FString::Printf(TEXT("Assertions=%d Failures=%d\n"), Assertions, Failures);
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false);
		return false;
	}

	void Capture(const TCHAR* Name) const { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }

	template <typename T> static T* FindWidget(UWorld* World)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, T::StaticClass(), false);
		for (UUserWidget* Widget : Widgets)
			if (Widget->GetWorld() == World) return Cast<T>(Widget);
		return nullptr;
	}

	static EknightHitOutcome Contact(AknightMonsterCharacterBase& Boss, AknightCharacter& Pawn, float Damage, FName Bone, float PoiseDamage = 0.f)
	{
		FHitResult Hit(&Pawn, Pawn.GetMesh(), Pawn.GetActorLocation(), -Boss.GetActorForwardVector());
		Hit.BoneName = Bone;
		FknightMeleeHitParams Params;
		Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
		Params.BaseDamage = Damage;
		Params.MotionValue = Params.HitStopDuration = 0.f;
		Params.PoiseDamage = PoiseDamage;
		Params.bParryBuildsPoise = false;
		return UknightCombatLibrary::ApplyMeleeHit(&Boss, Hit, Params);
	}

	static void Input(UknightAbilitySystemComponent& ASC, FGameplayTag Tag, bool bDown)
	{
		if (bDown) ASC.AbilityInputTagPressed(Tag);
		else ASC.AbilityInputTagReleased(Tag);
		ASC.ProcessAbilityInput(0.f, false);
	}

	bool CheckFrameBackdrop(AknightCharacter& Pawn, AknightMonsterCharacterBase& Boss, UknightAbilitySystemComponent& ASC,
		UknightHUDPlayerStatus& HUD, UknightHUDFrameStatus& Frame)
	{
		const auto AllOtherPartsNormal = [&Frame]()
		{
			return Frame.Img_PartHead->GetColorAndOpacity().Equals(Frame.NormalColor)
				&& Frame.Img_PartTorso->GetColorAndOpacity().Equals(Frame.NormalColor)
				&& Frame.Img_PartLegs->GetColorAndOpacity().Equals(Frame.NormalColor);
		};
		switch (Step)
		{
		case 70:
		{
			const UImage* Backdrop = Cast<UImage>(Frame.GetWidgetFromName(TEXT("Img_FrameBackdrop")));
			if (!Check(Backdrop && HUD.Bar_Health && HUD.Bar_Boost && Frame.Bar_Groggy && Frame.ViewModel.IsValid(),
				TEXT("frame backdrop and combat HUD widgets are loaded"))) return Finish();
			const FSlateRect Panel = Backdrop->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Silhouette = Frame.Img_PartArms->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Health = HUD.Bar_Health->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Boost = HUD.Bar_Boost->GetCachedGeometry().GetLayoutBoundingRect();
			const auto* PoiseMask = Frame.Bar_Groggy->GetWidgetStyle().FillImage.GetResourceObject();
			const auto* BackdropMask = Backdrop->GetBrush().GetResourceObject();
			const float Opacity = Backdrop->GetColorAndOpacity().A;
			Check(PoiseMask && BackdropMask == PoiseMask && FMath::IsNearlyEqual(Opacity, .4f, .001f),
				TEXT("40 percent backdrop uses the same silhouette alpha as the groggy fill"));
			Report += FString::Printf(TEXT("Backdrop mask %s | Groggy mask %s | Opacity %.3f\n"),
				*GetNameSafe(BackdropMask), *GetNameSafe(PoiseMask), Opacity);
			Check(Panel.Left >= 0.f && Panel.Top >= 0.f && Panel.GetCenter().Equals(Silhouette.GetCenter(), .01f)
				&& Panel.GetSize().Equals(Silhouette.GetSize(), .01f) && Panel.Bottom < Health.Top && Panel.Bottom < Boost.Top,
				TEXT("backdrop aligns with the silhouette and stays clear of health and boost bars"));
			Report += FString::Printf(TEXT("Panel %s | Silhouette %s | Health %s | Boost %s\n"),
				*Panel.ToString(), *Silhouette.ToString(), *Health.ToString(), *Boost.ToString());
			Check(AllOtherPartsNormal() && Frame.Img_PartArms->GetColorAndOpacity().Equals(Frame.NormalColor)
				&& Frame.Bar_Groggy->GetPercent() == 0.f, TEXT("normal body outlines and unfilled poise silhouette"));
			Capture(TEXT("01_Normal.png"));
			break;
		}
		case 71:
			if (!Check(Contact(Boss, Pawn, FullHealth * .36f, TEXT("lowerarm_l")) == EknightHitOutcome::Hit
				&& Frame.ViewModel->IsPartBroken(EknightBodyPart::Arms), TEXT("combat hit damages and breaks the arms"))) return Finish();
			break;
		case 72:
			if (Frame.HitTicker.IsValid()) return true;
			Check(AllOtherPartsNormal() && Frame.Img_PartArms->GetColorAndOpacity().Equals(Frame.BrokenColor),
				TEXT("broken arms are red while unaffected parts use their normal color"));
			Capture(TEXT("02_ArmsBroken.png"));
			break;
		case 73:
			if (!Check(Contact(Boss, Pawn, 2.f, TEXT("lowerarm_l"),
				ASC.GetNumericAttribute(UknightCoreAttributeSet::GetMaxPoiseAttribute()) * 3.f) == EknightHitOutcome::Hit
				&& ASC.HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Groggy),
				TEXT("combat poise damage enters actual player groggy state"))) return Finish();
			break;
		case 74:
			if (Frame.HitTicker.IsValid() && Frame.ViewModel->IsGroggy()) return true;
			Check(Frame.ViewModel->IsGroggy() && Frame.Bar_Groggy->GetPercent() == 1.f
				&& AllOtherPartsNormal() && Frame.Img_PartArms->GetColorAndOpacity().Equals(Frame.BrokenColor),
				TEXT("groggy silhouette fills while the broken arms remain distinguishable"));
			Capture(TEXT("03_Groggy.png"));
			break;
		case 75:
			return Finish();
		}
		++Step;
		Next = FPlatformTime::Seconds() + .18;
		return true;
	}

	static bool SkillFillMatches(const UProgressBar& Fill, const UknightGameplayAbility_WeaponSkill* Skill)
	{
		float Remaining = 0.f;
		float Duration = 0.f;
		if (Skill)
			Skill->GetCooldownTimeRemainingAndDuration(Skill->GetCurrentAbilitySpecHandle(), Skill->GetCurrentActorInfo(), Remaining, Duration);
		if (Remaining <= 0.f || Duration <= 0.f)
			return !Fill.IsVisible() && Fill.GetPercent() == 0.f;
		return Fill.IsVisible() && FMath::IsNearlyEqual(Fill.GetPercent(), 1.f - Remaining / Duration, .035f);
	}

	// Run in the same isolated raid harness, using the normal equip, draw, repair and skill paths.
	bool CheckActionSlots(AknightCharacter& Pawn, AknightMonsterCharacterBase* Boss, UknightAbilitySystemComponent& ASC, UknightHUDRepairKit& HUD)
	{
		auto* Parts = Pawn.FindComponentByClass<UknightPartsComponent>();
		auto* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(&ASC);
		const FGameplayTag WeaponSlot = knightGameplayTags::Equipment_Slot_Weapon;
		const auto Stock = UknightAttributeSet::GetRepairKitCountAttribute();
		const auto Tap = [&](FGameplayTag Tag) { Input(ASC, Tag, true); Input(ASC, Tag, false); };
		auto* Fill = HUD.Bar_SkillCooldown.Get();
		auto* Charge = HUD.Bar_RepairGauge.Get();
		if (!Parts || !HUD.Img_RepairCase || !HUD.Img_SkillBlade || !Fill || !Charge || !Boss)
		{
			Check(false, TEXT("action slots bound to cooked designer tree"));
			return Finish();
		}

		const float Remaining = Skill ? Skill->GetCooldownRemainingSeconds() : 0.f;
		const bool Ready = Skill && !Skill->IsActive() && Skill->CanActivateAbility(Skill->GetCurrentAbilitySpecHandle(), ASC.AbilityActorInfo.Get());
		const auto Gauge = UknightAttributeSet::GetRepairKitGaugeAttribute();
		const auto PerfectGuard = [&]()
		{
			Input(ASC, knightGameplayTags::InputTag_Guard, true);
			const auto Outcome = Contact(*Boss, Pawn, 3.f, TEXT("spine_03"));
			Input(ASC, knightGameplayTags::InputTag_Guard, false);
			return Outcome == EknightHitOutcome::Parried;
		};
		switch (Step)
		{
		case 20:
		{
			auto* Log = FindWidget<UknightHUDMessageLog>(Pawn.GetWorld());
			auto* Layout = HUD.GetParent();
			const FGeometry& Left = HUD.Img_RepairCase->GetCachedGeometry();
			const FGeometry& Right = HUD.Img_SkillBlade->GetCachedGeometry();
			const FSlateRect Group = HUD.GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Screen = Layout->GetCachedGeometry().GetLayoutBoundingRect();
			const auto Subtitles = Log ? Log->GetCachedGeometry().GetLayoutBoundingRect() : FSlateRect();
			Check(Left.GetLocalSize() == Right.GetLocalSize() && Left.GetLocalSize().X > 0.f
				&& Left.GetAbsolutePosition().Y == Right.GetAbsolutePosition().Y
				&& Left.GetLayoutBoundingRect().Right < Right.GetLayoutBoundingRect().Left
				&& Group.Right < Screen.Right && Group.Bottom < Screen.Bottom && Group.Top > Screen.GetCenter().Y
				&& Log && Group.Left > Subtitles.Right, TEXT("two aligned slots inside lower right, clear of subtitle bounds"));
			Report += FString::Printf(TEXT("Action group %s screen %s subtitle %s\n"), *Group.ToString(), *Screen.ToString(), *Subtitles.ToString());
			if (!Check(Skill && Parts->GetEquippedPart(WeaponSlot), TEXT("equipped starter grants a stance skill"))) return Finish();
			if (!Ready) Tap(knightGameplayTags::InputTag_Attack_Primary);
			break;
		}
		case 21:
			if (!Ready || HUD.Img_SkillBlade->GetRenderOpacity() < 1.f) return true;
			Check(SkillFillMatches(*Fill, Skill) && !HUD.GetWidgetFromName(TEXT("Txt_SkillCooldown")),
				TEXT("drawn skill ready with no gray fill or seconds text"));
			Capture(TEXT("01_Ready.png"));
			// Arrange a damaged knight with an empty kit slot, then earn a kit through real guard outcomes.
			ASC.SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FullHealth * .55f);
			ASC.SetNumericAttributeBase(Stock, 0.f);
			ASC.SetNumericAttributeBase(Gauge, 0.f);
			break;
		case 22:
			Check(Charge->GetPercent() == 0.f && HUD.Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(0)),
				TEXT("zero kits and zero charge show an empty fill with a zero count"));
			Capture(TEXT("02_EmptyKit.png"));
			if (!Check(PerfectGuard() && ASC.GetNumericAttribute(Gauge) > 0.f && Charge->GetPercent() == 0.f,
				TEXT("perfect guard earns actual charge and starts fill animation"))) return Finish();
			break;
		case 23:
		{
			const float Target = ASC.GetNumericAttribute(Gauge) / UknightAttributeSet::RepairKitGaugeFull;
			if (!FMath::IsNearlyEqual(Charge->GetPercent(), Target, .005f)) return true;
			Check(Target > 0.f && HUD.Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(0)),
				TEXT("zero-kit slot still shows the acquired charge"));
			Capture(TEXT("03_ChargingKit.png"));
			break;
		}
		case 24:
			if (!Check(PerfectGuard(), TEXT("guard success advances repair charge"))) return Finish();
			if (ASC.GetNumericAttribute(Stock) == 0.f)
			{
				Next = FPlatformTime::Seconds() + .36;
				return true;
			}
			break;
		case 25:
			if (!FMath::IsNearlyEqual(Charge->GetPercent(), ASC.GetNumericAttribute(Gauge) / UknightAttributeSet::RepairKitGaugeFull, .005f))
				return true;
			Check(ASC.GetNumericAttribute(Stock) == 1.f && HUD.Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(1)),
				TEXT("earned kit increments count and fill resets to remaining charge"));
			Capture(TEXT("04_KitEarned.png"));
			break;
		case 26:
			Tap(knightGameplayTags::InputTag_Item_Use);
			if (!Check(ASC.GetNumericAttribute(Stock) == 0.f && HUD.Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(0))
				&& HUD.Img_RepairCase->GetRenderOpacity() < .6f && HUD.Img_RepairFrame && HUD.Img_RepairFrame->GetColorAndOpacity().R < .6f, TEXT("last kit consumed and dimmed on the same input"))) return Finish();
			Capture(TEXT("05_KitUsed.png"));
			break;
		case 27:
			if (!Ready) return true;
			Tap(knightWeaponSkill::InputTag_Skill);
			if (!Check(Skill && Skill->GetCooldownRemainingSeconds() > 0.f, TEXT("skill input committed a real cooldown"))) return Finish();
			break;
		case 28:
			Check(Remaining > 0.f && SkillFillMatches(*Fill, Skill) && Fill->GetPercent() < .13f,
				TEXT("cooldown begins with an almost empty fill matching committed gameplay time"));
			Capture(TEXT("06_SkillJustUsed.png"));
			break;
		case 29:
			if (Fill->GetPercent() < .5f) return true;
			Check(Remaining > 0.f && SkillFillMatches(*Fill, Skill) && HUD.Img_SkillBlade->GetRenderOpacity() == 1.f,
				TEXT("cooldown fills smoothly to halfway with fully visible weapon art"));
			Report += FString::Printf(TEXT("Starter cooldown %.2f seconds remaining, fill %.3f\n"), Remaining, Fill->GetPercent());
			Capture(TEXT("07_SkillHalfway.png"));
			break;
		case 30:
			Parts->UnequipSlot(WeaponSlot);
			break;
		case 31:
			Check(!Skill && SkillFillMatches(*Fill, nullptr) && HUD.Img_SkillBlade->GetRenderOpacity() < .6f,
				TEXT("unequip clears the old cooldown and disables the skill"));
			if (!Check(Parts->EquipPart(LoadObject<UknightPartItemDefinition>(nullptr,
				TEXT("/Game/Knight/Data/Equipment/Janyeol/DA_Equipment_Janyeol_Weapon.DA_Equipment_Janyeol_Weapon")), 0),
				TEXT("equip Janyeol weapon via parts component"))) return Finish();
			break;
		case 32:
			if (!Check(Skill && Skill->GetName().Contains(TEXT("Janyeol")) && Remaining == 0.f && SkillFillMatches(*Fill, Skill),
				TEXT("replacement weapon shows its own skill and cooldown"))) return Finish();
			if (!Ready) Tap(knightGameplayTags::InputTag_Attack_Primary);
			break;
		case 33:
			if (!Ready || HUD.Img_SkillBlade->GetRenderOpacity() < 1.f) return true;
			Tap(knightWeaponSkill::InputTag_Skill);
			if (!Check(Skill->GetCooldownRemainingSeconds() > 0.f, TEXT("replacement weapon skill actually executes"))) return Finish();
			break;
		case 34:
			if (Fill->GetPercent() < .90f) return true;
			Check(Remaining > 0.f && SkillFillMatches(*Fill, Skill), TEXT("replacement skill draws its own nearly full cooldown"));
			Capture(TEXT("08_ReplacementNearReady.png"));
			break;
		case 35:
			if (Remaining > 0.f || !Ready) return true;
			Check(HUD.Img_SkillBlade->GetRenderOpacity() == 1.f && SkillFillMatches(*Fill, Skill),
				TEXT("cooldown expired and current skill returned to ready"));
			Capture(TEXT("09_ReplacementReady.png"));
			break;
		case 36:
			return Finish();
		}
		++Step;
		Next = FPlatformTime::Seconds() + .3;
		return true;
	}

	// Use real equipment definitions, attached mesh components and committed GAS cooldowns.
	bool CheckWeaponIcons(AknightCharacter& Pawn, UknightAbilitySystemComponent& ASC, UknightHUDRepairKit& HUD)
	{
		static const TCHAR* Names[] = { TEXT("Danjeol"), TEXT("Janyeol"), TEXT("Janhyang"), TEXT("Heukgwan") };
		const FString Name = Names[WeaponIndex];
		const FString Id = WeaponIndex == 0 ? TEXT("DA_Weapon_Danjeol") : TEXT("DA_Equipment_") + Name + TEXT("_Weapon");
		const FString Folder = WeaponIndex == 0 ? TEXT("/Game/Knight/Character/Knights/Weapons/Danjeol/") : TEXT("/Game/Knight/Data/Equipment/") + Name + TEXT("/");
		auto* Weapon = LoadObject<UknightPartItemDefinition>(nullptr, *(Folder + Id + TEXT(".") + Id));
		auto* Parts = Pawn.FindComponentByClass<UknightPartsComponent>();
		auto* Progress = Instance->GetSubsystem<UknightProgressionSubsystem>();
		auto* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(&ASC);
		const FGameplayTag Slot = knightGameplayTags::Equipment_Slot_Weapon;
		const auto Tap = [&](FGameplayTag Tag) { Input(ASC, Tag, true); Input(ASC, Tag, false); };
		if (!Weapon || !Parts || !HUD.Img_SkillBlade || !HUD.Bar_SkillCooldown)
		{
			Check(false, TEXT("weapon icon test prerequisites"));
			return Finish();
		}
		switch (Step)
		{
		case 40:
			if (!bReloadIcons && WeaponIndex > 0)
			{
				Progress->AddItem(Weapon, 1);
				if (!Check(Progress->SetEquippedPart(Weapon), *FString::Printf(TEXT("equip %s in saved loadout"), *Name))) return Finish();
				Parts->SyncLoadoutWithSave();
			}
			break;
		case 41:
		{
			TArray<UMeshComponent*> Meshes;
			Parts->GetPartMeshes(Meshes);
			const bool bCorrectMesh = Meshes.ContainsByPredicate([Weapon](const UMeshComponent* Mesh)
			{
				if (const auto* Skel = Cast<USkeletalMeshComponent>(Mesh))
					return Weapon->Mesh.Get() && Skel->GetSkeletalMeshAsset() == Weapon->Mesh.Get();
				const auto* Static = Cast<UStaticMeshComponent>(Mesh);
				return Static && Weapon->StaticMesh.Get() && Static->GetStaticMesh() == Weapon->StaticMesh.Get();
			});
			if (!Check(bCorrectMesh && Parts->GetEquippedPart(Slot) == Weapon && Skill &&
				GetNameSafe(HUD.Img_SkillBlade->GetBrush().GetResourceObject()) == TEXT("T_UI_HUDSkill_") + Name,
				*FString::Printf(TEXT("%s actual attached mesh, granted skill and rendered icon agree"), *Id))) return Finish();
			if (!Skill->CanActivateAbility(Skill->GetCurrentAbilitySpecHandle(), ASC.AbilityActorInfo.Get()))
				Tap(knightGameplayTags::InputTag_Attack_Primary);
			break;
		}
		case 42:
			if (HUD.Img_SkillBlade->GetRenderOpacity() < 1.f) return true;
			Capture(*(Name + TEXT("_Ready.png")));
			if (bReloadIcons) { Step = 47; return true; }
			break;
		case 43:
			Tap(knightWeaponSkill::InputTag_Skill);
			break;
		case 44:
		{
			const float Seconds = Skill ? Skill->GetCooldownRemainingSeconds() : 0.f;
			if (!Check(Seconds > 0 && SkillFillMatches(*HUD.Bar_SkillCooldown, Skill) &&
				GetNameSafe(HUD.Img_SkillBlade->GetBrush().GetResourceObject()) == TEXT("T_UI_HUDSkill_") + Name,
				*FString::Printf(TEXT("%s cooldown %.2fs, HUD fill %.3f"), *Name, Seconds, HUD.Bar_SkillCooldown->GetPercent()))) return Finish();
			Capture(*(Name + TEXT("_Cooldown.png")));
			break;
		}
		case 45:
			if (Skill && Skill->IsActive()) return true;
			if (WeaponIndex < 3) { ++WeaponIndex; Step = 40; return true; }
			// Temporary runtime-only loadout; leave the saved fourth weapon intact for a fresh process.
			if (!Check(Parts->EquipPart(LoadObject<UknightPartItemDefinition>(nullptr,
				TEXT("/Game/Knight/Items/Dev/DA_Weapon_TestOther.DA_Weapon_TestOther")), 0), TEXT("equip unmapped development weapon"))) return Finish();
			break;
		case 46:
			Check(GetNameSafe(HUD.Img_SkillBlade->GetBrush().GetResourceObject()) == TEXT("T_UI_HUDSkillBlade"), TEXT("unmapped weapon restores generic designer brush"));
			Parts->SyncLoadoutWithSave();
			break;
		case 47:
			return Finish();
		}
		++Step;
		Next = FPlatformTime::Seconds() + .40;
		return true;
	}

	bool CheckInputPrompts(AknightCharacter& Pawn, APlayerController& PC, UknightAbilitySystemComponent& ASC, UknightHUDRepairKit& HUD)
	{
		auto* Player = PC.GetLocalPlayer();
		auto* InputSystem = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		auto* Device = Player->GetSubsystem<UknightInputPromptDevice>();
		const auto* Config = Pawn.GetKnightInputConfig();
		auto* KitGlyph = HUD.Glyph_RepairKit.Get();
		auto* SkillGlyph = HUD.Glyph_WeaponSkill.Get();
		if (!InputSystem || !Device || !Config || !KitGlyph || !SkillGlyph || !HUD.Bar_SkillCooldown)
		{
			Check(false, TEXT("active input mappings and both HUD glyphs available"));
			return Finish();
		}

		const auto* Repair = Config->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Item_Use);
		const auto* Weapon = Config->FindAbilityInputActionForTag(knightWeaponSkill::InputTag_Skill);
		const bool bPad = PromptPass == 2;
		const auto KeyFor = [InputSystem, bPad](const UInputAction* Action)
		{
			for (const FKey& Key : InputSystem->QueryKeysMappedToAction(Action))
				if (Key.IsGamepadKey() == bPad) return Key;
			return FKey();
		};
		const auto SlateTap = [](FKey Key)
		{
			const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
			FSlateApplication::Get().ProcessKeyDownEvent(Event);
			FSlateApplication::Get().ProcessKeyUpEvent(Event);
		};
		const auto Press = [&](FKey Key)
		{
			PromptHeldKey = Key;
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		};
		const auto Release = [&]()
		{
			PC.InputKey(FInputKeyEventArgs::CreateSimulated(PromptHeldKey, IE_Released, 0.f));
			PromptHeldKey = FKey();
		};
		const auto Signature = [](UWidget* Root)
		{
			FString Result;
			const auto AppendWidget = [&Result](UWidget* Widget)
			{
				if (auto* Text = Cast<UTextBlock>(Widget)) Result += Text->GetText().ToString();
				if (Cast<UBorder>(Widget)) Result += TEXT("[border]");
				if (auto* Image = Cast<UImage>(Widget))
				{
					const FSlateBrush& Brush = Image->GetBrush();
					Result += GetNameSafe(Brush.GetResourceObject()) + Brush.TintColor.GetSpecifiedColor().ToString();
				}
			};
			AppendWidget(Root);
			UWidgetTree::ForWidgetAndChildren(Root, AppendWidget);
			return Result;
		};
		auto* Skill = UknightGameplayAbility_WeaponSkill::GetCurrentSkill(&ASC);
		const auto Kits = UknightAttributeSet::GetRepairKitCountAttribute();
		const FKey RepairKey = KeyFor(Repair);
		const FKey SkillKey = KeyFor(Weapon);
		const TCHAR* PassName = bPad ? TEXT("Gamepad") : (PromptPass == 1 ? TEXT("Rebound") : TEXT("Default"));
		switch (Step)
		{
		case 60:
			SlateTap(bPad ? EKeys::Gamepad_DPad_Down : EKeys::F10);
			if (!Check(Device->IsGamepad() == bPad && RepairKey.IsValid() && SkillKey.IsValid(),
				*FString::Printf(TEXT("%s device: repair=%s, skill=%s"), PassName, *RepairKey.ToString(), *SkillKey.ToString()))) return Finish();
			if (PromptPass == 1 && !Check(RepairKey == EKeys::K && SkillKey == EKeys::PageDown, TEXT("active profile applied both remaps")))
				return Finish();
			if (Skill && !Skill->CanActivateAbility(Skill->GetCurrentAbilitySpecHandle(), ASC.AbilityActorInfo.Get()) &&
				Skill->GetCooldownRemainingSeconds() <= 0.f)
			{
				Input(ASC, knightGameplayTags::InputTag_Attack_Primary, true);
				Input(ASC, knightGameplayTags::InputTag_Attack_Primary, false);
			}
			break;
		case 61:
		{
			if (HUD.Img_SkillBlade->GetRenderOpacity() < 1.f || HUD.Bar_SkillCooldown->IsVisible()) return true;
			const auto CorrectGlyph = [&](UknightInputGlyph& Glyph, const FKey& Key)
			{
				const FString Actual = Signature(Glyph.GetRootWidget());
				const FString Expected = Signature(UknightInputGlyph::Draw(*Glyph.WidgetTree, Key, Device->GetGamepadName(), FSlateFontInfo(), true));
				return !Actual.IsEmpty() && Actual == Expected;
			};
			const FSlateRect Kit = KitGlyph->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect WeaponRect = SkillGlyph->GetCachedGeometry().GetLayoutBoundingRect();
			const FVector2D Viewport = UWidgetLayoutLibrary::GetViewportSize(&Pawn);
			const auto OverlapsCorner = [Viewport](const FSlateRect& Rect, const UImage& Frame)
			{
				const auto Bounds = Frame.GetCachedGeometry().GetLayoutBoundingRect();
				return Rect.Left > Bounds.GetCenter().X && Rect.Top > Bounds.GetCenter().Y
					&& Rect.Left < Bounds.Right && Rect.Top < Bounds.Bottom
					&& Rect.Right > Bounds.Right && Rect.Bottom > Bounds.Bottom
					&& Rect.Right < Viewport.X && Rect.Bottom < Viewport.Y;
			};
			const FSlateRect Count = HUD.Txt_RepairKitCount->GetCachedGeometry().GetLayoutBoundingRect();
			const auto KitFrame = HUD.Img_RepairFrame->GetCachedGeometry().GetLayoutBoundingRect();
			Report += FString::Printf(TEXT("%s layout: repair cap=%s, skill cap=%s, count=%s, frame=%s\n"),
				PassName, *Kit.ToString(), *WeaponRect.ToString(), *Count.ToString(), *KitFrame.ToString());
			Check(CorrectGlyph(*KitGlyph, RepairKey) && CorrectGlyph(*SkillGlyph, SkillKey),
				TEXT("both rendered glyphs depict their active mapped keys"));
			Check(Kit.GetSize().Equals(WeaponRect.GetSize(), 1.f) && FMath::IsNearlyEqual(Kit.Bottom, WeaponRect.Bottom, 1.f) &&
				OverlapsCorner(Kit, *HUD.Img_RepairFrame) && OverlapsCorner(WeaponRect, *HUD.Img_SkillFrame) &&
				Count.Top < KitFrame.GetCenter().Y && Count.Bottom <= Kit.Top && Count.Right < KitFrame.Right,
				TEXT("aligned prompts straddle the corners inside the viewport, separate from the kit count"));
			Capture(*FString::Printf(TEXT("%s_Ready.png"), PassName));
			break;
		}
		case 62:
			ASC.SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), FullHealth * .55f);
			ASC.SetNumericAttributeBase(Kits, 1.f);
			Press(RepairKey);
			break;
		case 63:
			Release();
			if (!Check(ASC.GetNumericAttribute(Kits) == 0.f && HUD.Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(0)),
				TEXT("displayed physical key is bound to the repair ability and consumes a kit"))) return Finish();
			break;
		case 64:
			if (HUD.Img_SkillBlade->GetRenderOpacity() < 1.f || HUD.Bar_SkillCooldown->IsVisible()) return true;
			Press(SkillKey);
			break;
		case 65:
			Release();
			if (!Check(Skill && Skill->GetCooldownRemainingSeconds() > 0.f && SkillFillMatches(*HUD.Bar_SkillCooldown, Skill),
				TEXT("displayed physical key is bound to the skill and starts its HUD cooldown"))) return Finish();
			Capture(*FString::Printf(TEXT("%s_Cooldown.png"), PassName));
			break;
		case 66:
			if (PromptPass == 0)
			{
				auto* Settings = InputSystem->GetUserSettings();
				const auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
				if (!Check(Profile != nullptr, TEXT("isolated input profile available"))) return Finish();
				const auto Remap = [&](const UInputAction* Action, FKey Original, FKey Replacement)
				{
					for (const auto& Row : Profile->GetPlayerMappingRows())
						for (const auto& Mapping : Row.Value.Mappings)
							if (Mapping.GetAssociatedInputAction() == Action && Mapping.GetCurrentKey() == Original)
							{
								FMapPlayerKeyArgs Args;
								Args.MappingName = Row.Key;
								Args.Slot = Mapping.GetSlot();
								Args.NewKey = Replacement;
								FGameplayTagContainer Errors;
								Settings->MapPlayerKey(Args, Errors);
								Report += FString::Printf(TEXT("Remap %s/%s -> %s: %s\n"), *Row.Key.ToString(),
									*Original.ToString(), *Replacement.ToString(), *Errors.ToStringSimple());
								return Errors.IsEmpty();
							}
					Report += FString::Printf(TEXT("No profile registration for %s / %s\n"), *GetNameSafe(Action), *Original.ToString());
					return false;
				};
				const bool bRepairRemap = Remap(Repair, RepairKey, EKeys::K);
				const bool bWeaponRemap = Remap(Weapon, SkillKey, EKeys::PageDown);
				if (!Check(bRepairRemap && bWeaponRemap,
					TEXT("both real action mappings can be rebound via the input settings profile"))) return Finish();
				Settings->ApplySettings();
				Settings->SaveSettings();
			}
			if (bPad)
			{
				SlateTap(EKeys::F10);
				Check(!Device->IsGamepad() && Signature(KitGlyph->GetRootWidget()) == TEXT("K") &&
					Signature(SkillGlyph->GetRootWidget()) == EKeys::PageDown.GetDisplayName(false).ToString(),
					TEXT("returning to keyboard restores both remapped caps"));
				Capture(TEXT("Keyboard_Return.png"));
				break;
			}
			++PromptPass;
			Step = 60;
			Next = FPlatformTime::Seconds() + .4;
			return true;
		case 67:
			return Finish();
		}
		++Step;
		Next = FPlatformTime::Seconds() + .32;
		return true;
	}

	bool Tick()
	{
		const double Now = FPlatformTime::Seconds();
		if (!Instance.IsValid() || Now > Deadline)
		{
			Check(false, *FString::Printf(TEXT("runtime timed out at step %d"), Step));
			return Finish();
		}
		auto* GI = Instance.Get();
		auto* World = GI->GetWorld();
		auto* Flow = GI->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Saves = GI->GetSubsystem<UknightSaveSubsystem>();
		if (Now < Next || !World || !World->HasBegunPlay() || Flow->IsTravelPending() || Saves->IsSaveInFlight()
			|| FScreenshotRequest::IsScreenshotRequested()) return true;
		if (Step == 16) return Finish();
		using EFlow = EKnightFlowState;
		if (Step == 0)
		{
			if (Flow->GetCurrentFlowState() != EFlow::MainMenu) return true;
			if (bReloadIcons || bReloadPrompts)
			{
				if (!Check(Saves->DoesSlotExist(TEXT("HUDFeedback")) && Saves->SelectSlot(TEXT("HUDFeedback")), TEXT("reload existing isolated profile from disk"))) return Finish();
				WeaponIndex = 3;
				if (bReloadPrompts) PromptPass = 1;
				++Step;
				return true;
			}
			if (!Check(!Saves->DoesSlotExist(TEXT("HUDFeedback")) && Saves->SelectSlot(TEXT("HUDFeedback")),
				TEXT("fresh isolated profile selected"))) return Finish();
			auto* Save = Saves->GetSaveGame();
			Save->bHasTutorialProgressData = true;
			Save->TutorialProgress = EKnightTutorialProgress::Completed;
			if (bDark) Save->CompletedQuestIds.Add(KnightProgressionIds::JanyeolNormalQuest);
			Saves->RequestSave();
			++Step;
			return true;
		}
		if (Step == 1 || Step == 14)
		{
			if (Flow->GetCurrentFlowState() != EFlow::MainMenu) return true;
			if (Step == 14)
				Check(!FindWidget<UknightHUDPlayerStatus>(World) && !FindWidget<UknightHUDRepairKit>(World)
					&& !FindWidget<UknightHUDFrameStatus>(World), TEXT("lobby has no previous combat HUD"));
			FText Reason;
			if (!Check(Flow->RequestStartQuest(bDark ? FName(TEXT("Quest_0002")) : KnightProgressionIds::JanyeolNormalQuest, Reason),
				TEXT("launch normal raid via actual quest flow"))) return Finish();
			++Step;
			return true;
		}

		auto* Mode = World->GetAuthGameMode<AknightRaidGameMode>();
		auto* State = World->GetGameState<AknightRaidGameState>();
		auto* PC = World->GetFirstPlayerController();
		auto* Pawn = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		auto* Boss = Mode && !Mode->GetTargetMonsters().IsEmpty() ? Mode->GetTargetMonsters()[0].Get() : nullptr;
		auto* HUD = FindWidget<UknightHUDPlayerStatus>(World);
		auto* Kit = FindWidget<UknightHUDRepairKit>(World);
		auto* Frame = FindWidget<UknightHUDFrameStatus>(World);
		auto* ASC = Pawn ? Cast<UknightAbilitySystemComponent>(Pawn->GetAbilitySystemComponent()) : nullptr;
		if (!Mode || !State || !HUD || !Kit || !Frame || !ASC) return true;
		if (Step >= 70) return !Boss || CheckFrameBackdrop(*Pawn, *Boss, *ASC, *HUD, *Frame);
		if (Step >= 60) return CheckInputPrompts(*Pawn, *PC, *ASC, *Kit);
		if (Step >= 40) return CheckWeaponIcons(*Pawn, *ASC, *Kit);
		if (Step >= 20) return CheckActionSlots(*Pawn, Boss, *ASC, *Kit);
		const auto Health = UknightCoreAttributeSet::GetHealthAttribute();
		const auto Kits = UknightAttributeSet::GetRepairKitCountAttribute();
		const float CurrentHealth = ASC->GetNumericAttribute(Health);
		const bool bTextMatches = HUD->Txt_Health
			&& HUD->Txt_Health->GetText().EqualTo(FText::AsNumber(FMath::CeilToInt(CurrentHealth)));
		if (Step == 2 || Step == 15)
		{
			if (!Boss || Mode->IsBossEncounterPending() || Mode->IsBossEntranceBlocking()
				|| State->GetRaidPhase() == EknightRaidPhase::Deploy) return true;
			FullHealth = ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute());
			Check(bTextMatches && FMath::IsNearlyEqual(HUD->DisplayedHealth, CurrentHealth / FullHealth)
				&& HUD->GhostPercent == HUD->DisplayedHealth && HUD->RecoveryTimeLeft == 0.f
				&& !Frame->HitTicker.IsValid() && Kit->FlashTimeLeft == 0.f
				&& Frame->ViewModel.IsValid() && Frame->ViewModel->GetBrokenParts() == 0,
				TEXT("initial player HUD matches current pawn with no old damage, guard or repair effects"));
			if (Step == 15)
			{
				Check(FirstPawn.Get() != Pawn, TEXT("retry spawned a new player pawn"));
				Capture(TEXT("08_Retry.png"));
				++Step;
				return true;
			}
			FirstPawn = Pawn;
			if (auto* AI = Cast<AAIController>(Boss->GetController()))
			{
				if (auto* Brain = AI->GetBrainComponent()) Brain->PauseLogic(TEXT("Isolated HUD test contacts"));
				AI->StopMovement();
			}
			const FRotator Facing = (Boss->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D().Rotation();
			PC->SetControlRotation(FRotator(-4.f, Facing.Yaw, 0.f));
			Pawn->SetActorRotation(Facing);
			Step = bFrameBackdrop ? 70 : (bInputPrompts ? 60 : (bWeaponIcons ? 40 : (bActionSlots ? 20 : Step + 1)));
			Next = Now + .35;
			return true;
		}
		if (Step == 13)
		{
			const auto* Result = FindWidget<UknightRaidResultScreen>(World);
			if (State->GetRaidPhase() != EknightRaidPhase::Failed || !Result || !Result->IsActivated()) return true;
			++Step;
			Mode->RequestReturnToLobby();
			return true;
		}
		if (!Boss || World->GetTimeSeconds() < NextWorldTime) return true;

		constexpr int32 Arms = static_cast<int32>(EknightBodyPart::Arms);
		constexpr int32 Legs = static_cast<int32>(EknightBodyPart::Legs);
		const auto MatchesHealth = [ASC, HUD, Health, this]()
		{
			const float Actual = ASC->GetNumericAttribute(Health);
			return FMath::IsNearlyEqual(HUD->HealthPercent, Actual / FullHealth)
				&& HUD->Txt_Health->GetText().EqualTo(FText::AsNumber(FMath::CeilToInt(Actual)));
		};
		switch (Step)
		{
		case 3:
		case 5:
			Input(*ASC, knightGameplayTags::InputTag_Guard, true);
			if (!Check(ASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding)
				&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying), TEXT("actual guard ability raised"))) return Finish();
			if (Step == 3) break;
			Check(Contact(*Boss, *Pawn, 3.f, TEXT("spine_03")) == EknightHitOutcome::Parried
				&& Kit->bPerfectFlash && Kit->FlashTimeLeft > .4f,
				TEXT("perfect guard starts strong feedback at its outcome"));
			Input(*ASC, knightGameplayTags::InputTag_Guard, false);
			Capture(TEXT("02_PerfectGuard.png"));
			break;
		case 4:
			if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying)) return true;
			Check(Contact(*Boss, *Pawn, 3.f, TEXT("spine_03")) == EknightHitOutcome::Guarded
				&& !Kit->bPerfectFlash && Kit->FlashTimeLeft > 0.f && Kit->FlashTimeLeft < .3f,
				TEXT("normal guard starts only the short, subdued feedback"));
			Input(*ASC, knightGameplayTags::InputTag_Guard, false);
			NextWorldTime = World->GetTimeSeconds() + .60;
			Capture(TEXT("01_Guard.png"));
			break;
		case 6:
		{
			if (Kit->FlashTicker.IsValid() || Frame->HitTicker.IsValid()) return true;
			const float Start = HUD->DisplayedHealth;
			const auto Outcome = Contact(*Boss, *Pawn, FullHealth * .36f, TEXT("lowerarm_l"));
			Check(Outcome == EknightHitOutcome::Hit && MatchesHealth() && HUD->HealthPercent < Start
				&& HUD->DisplayedHealth == Start && HUD->GhostPercent >= Start,
				TEXT("large hit updates actual health text before the main bar moves"));
			Check(Frame->PartFlashLeft[Arms] > 0.f && Frame->PartFlashLeft[Legs] == 0.f
				&& Frame->PartFlashLeft[0] == 0.f && Frame->PartFlashLeft[1] == 0.f
				&& Frame->ViewModel->IsPartBroken(EknightBodyPart::Arms), TEXT("only impacted arms flash and actual break is recorded"));
			Capture(TEXT("03_LargeHit.png"));
			break;
		}
		case 7:
			if (HUD->DisplayedHealth != HUD->HealthPercent || Frame->HitTicker.IsValid()) return true;
			Check(HUD->DamageElapsed >= .20f && HUD->DamageElapsed <= .25f, TEXT("main bar reaches actual health in about 0.20 seconds"));
			Check(Frame->Img_PartArms->GetColorAndOpacity().Equals(Frame->BrokenColor),
				TEXT("broken arms remain red after the hit flash"));
			Capture(TEXT("04_BrokenArms.png"));
			break;
		case 8:
		{
			const float Start = HUD->DisplayedHealth;
			if (BurstHits > 0) bMovedDuringBurst |= Start < BeforeBurstDisplay;
			BeforeBurstDisplay = Start;
			const float Damage = FMath::Min(FullHealth * .105f, FMath::Max(1.f, CurrentHealth - FullHealth * .22f));
			Check(Contact(*Boss, *Pawn, Damage, TEXT("calf_l")) == EknightHitOutcome::Hit
				&& MatchesHealth() && HUD->DisplayedHealth == Start, TEXT("burst retargets from the currently displayed fill"));
			if (++BurstHits < 4 || (HUD->HealthPercent > .30f && BurstHits < 7)) { Next = Now + .045; return true; }
			Report += FString::Printf(TEXT("Burst %d hits actual %.3f displayed %.3f ghost %.3f\n"),
				BurstHits, HUD->HealthPercent, HUD->DisplayedHealth, HUD->GhostPercent);
			Check(bMovedDuringBurst && HUD->GhostPercent >= HUD->DisplayedHealth && HUD->bLowHealth
				&& Frame->PartFlashLeft[Legs] > 0.f, TEXT("bar keeps moving through the burst; low-health frame and hit leg are active"));
			Capture(TEXT("05_BurstLowHealth.png"));
			break;
		}
		case 9:
			if (!ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing))
			{
				const double WorldTime = World->GetTimeSeconds();
				if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact) || WorldTime - RepairInputTime < .30) return true;
				if (RepairInputAttempts == 3)
				{
					FGameplayTagContainer BlockingState;
					ASC->GetOwnedGameplayTags(BlockingState);
					Check(false, *FString::Printf(TEXT("repair input failed, tags=%s HP=%.2f kits=%.0f"),
						*BlockingState.ToStringSimple(), CurrentHealth, ASC->GetNumericAttribute(Kits)));
					return Finish();
				}
				BeforeKits = FMath::RoundToInt(ASC->GetNumericAttribute(Kits));
				LastRepairHealth = CurrentHealth;
				auto* InputSubsystem = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
				const auto* Config = Pawn->GetKnightInputConfig();
				const auto* Action = Config ? Config->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Item_Use, false) : nullptr;
				if (!Check(InputSubsystem && Action, TEXT("repair uses the live input action"))) return Finish();
				InputSubsystem->InjectInputForAction(Action, FInputActionValue(true), {}, {});
				RepairInputTime = WorldTime;
				++RepairInputAttempts;
				return true;
			}
			if (!Check(ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing) && BeforeKits > 0
				&& FMath::RoundToInt(ASC->GetNumericAttribute(Kits)) == BeforeKits - 1
				&& Kit->Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(BeforeKits - 1)),
				TEXT("real repair ability immediately deducts and displays one kit"))) return Finish();
			break;
		case 10:
			if (CurrentHealth > LastRepairHealth)
			{
				Check(RepairHits >= 2 && bLastRepairHitHadTrail && MatchesHealth() && HUD->RecoveryTimeLeft > 0.f
					&& HUD->GhostPercent == HUD->HealthPercent && HUD->DisplayedHealth == HUD->HealthPercent
					&& HUD->GhostHoldLeft == 0.f && HUD->RecoveryStartHealth < HUD->DisplayedHealth,
					TEXT("real repair amid hits clears damage trail and highlights exactly the recovered interval"));
				Report += FString::Printf(TEXT("Repair %.2f -> %.2f HP, kits %d -> %d\n"), LastRepairHealth,
					CurrentHealth, BeforeKits, FMath::RoundToInt(ASC->GetNumericAttribute(Kits)));
				Capture(TEXT("06_Repair.png"));
				break;
			}
			if (!ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing))
			{
				Check(false, TEXT("repair ability ended without restoring health"));
				return Finish();
			}
			Contact(*Boss, *Pawn, CurrentHealth * .025f, TEXT("spine_03"));
			++RepairHits;
			LastRepairHealth = ASC->GetNumericAttribute(Health);
			bLastRepairHitHadTrail = HUD->GhostPercent > HUD->HealthPercent;
			NextWorldTime = World->GetTimeSeconds() + .08;
			return true;
		case 11:
			if (HUD->RecoveryTimeLeft > 0.f) return true;
			Check(Kit->Txt_RepairKitCount->GetText().EqualTo(FText::AsNumber(BeforeKits - 1))
				&& HUD->GhostPercent == HUD->DisplayedHealth, TEXT("repair tint fades and committed kit count remains"));
			Check(Contact(*Boss, *Pawn, FullHealth * 10.f, TEXT("spine_03")) == EknightHitOutcome::Hit
				&& ASC->GetNumericAttribute(Health) == 0.f && MatchesHealth()
				&& HUD->DisplayedHealth == 0.f && HUD->GhostPercent == 0.f && HUD->RecoveryTimeLeft == 0.f,
				TEXT("actual lethal hit resets player health presentation"));
			break;
		case 12:
		{
			const auto* Result = FindWidget<UknightRaidResultScreen>(World);
			if (State->GetRaidPhase() != EknightRaidPhase::Failed || !Result || !Result->IsActivated()) return true;
			Capture(TEXT("07_Defeat.png"));
			break;
		}
		}
		++Step;
		return true;
	}
};

static FAutoConsoleCommandWithWorldAndArgs PlayerHUDFeedbackCommand(
	TEXT("knight.RaidHUDFeedbackCheck"), TEXT("Runs player HUD feedback checks in an isolated RaidHUDFeedback profile."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Namespace;
		if (!World || Args.Num() != 1 || !FPaths::ProjectSavedDir().Contains(TEXT("RaidHUDFeedback"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace)
			|| !Namespace.StartsWith(TEXT("RaidHUDFeedback"))) return;
		auto Run = MakeShared<FKnightRaidHUDFeedbackCheck>();
		Run->bActionSlots = FParse::Param(FCommandLine::Get(), TEXT("CombatActionHUD"));
		Run->bWeaponIcons = FParse::Param(FCommandLine::Get(), TEXT("CombatWeaponIcons"));
		Run->bReloadIcons = Run->bWeaponIcons && FParse::Param(FCommandLine::Get(), TEXT("ReloadWeaponIcons"));
		Run->bInputPrompts = FParse::Param(FCommandLine::Get(), TEXT("CombatHUDKeys"));
		Run->bFrameBackdrop = FParse::Param(FCommandLine::Get(), TEXT("CombatFrameBackdrop"));
		Run->bReloadPrompts = Run->bInputPrompts && FParse::Param(FCommandLine::Get(), TEXT("ReloadHUDKeys"));
		Run->bDark = Run->bActionSlots && FParse::Param(FCommandLine::Get(), TEXT("CombatActionHUDDark"));
		Run->Instance = World->GetGameInstance();
		Run->Out = Args[0];
		Run->Deadline = FPlatformTime::Seconds() + 270.;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float) { return Run->Tick(); }));
	}));
#endif
