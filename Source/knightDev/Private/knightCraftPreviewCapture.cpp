// Opt-in real-renderer checks; requires a fresh, explicitly isolated save directory.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Components/Image.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SizeBox.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightEquipmentData.h"
#include "Menu/UI/KnightEquipmentPreviewWidget.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PreviewScene.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

struct FKnightCraftPreviewCapture : TSharedFromThis<FKnightCraftPreviewCapture>
{
	TWeakObjectPtr<UGameInstance> Instance;
	FString Out, Report;
	int32 Step = 0, Failures = 0, PartIndex = 0;
	double Next = 0, Deadline = 0;
	TArray<const UknightPartItemDefinition*> Parts;
	TStrongObjectPtr<const UknightMaintenanceCatalog> Catalog;
	FPreviewScene* OriginalScene = nullptr;
	uint64 CapturesAtRest = 0;
	FVector2D Pointer;
	float StoppedYaw = 0.f;
	TMap<FGameplayTag, FPrimaryAssetId> OriginalEquipment;
	TMap<FPrimaryAssetId, int32> OriginalItems;
	bool Check(bool Pass, const TCHAR* What)
	{
		Report += FString::Printf(TEXT("%s %s\n"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		UE_LOG(LogTemp, Display, TEXT("CraftPreviewCapture %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		if (!Pass) ++Failures; return Pass;
	}
	void Capture(const FString& Name) { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }
	bool Finish()
	{
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false); return false;
	}
	void Move(FVector2D Position, bool Held)
	{
		TSet<FKey> Buttons; if (Held) Buttons.Add(EKeys::LeftMouseButton);
		FPointerEvent Event(0, Position, Pointer, Buttons, FKey(), 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Event); Pointer = Position;
	}
	void Press()
	{
		TSet<FKey> Buttons; Buttons.Add(EKeys::LeftMouseButton);
		FPointerEvent Event(0, Pointer, Pointer, Buttons, EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, Event);
	}
	void Release()
	{
		FPointerEvent Event(0, Pointer, Pointer, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseButtonUpEvent(Event);
	}
	void Select(UKnightMaintenanceWidget* UI, const UknightPartItemDefinition* Part)
	{
		UI->SetSlot(Part->SlotTag, false);
		for (UKnightMaintenanceEntryWidget* Row : UI->Entries) if (Row->GetPart() == Part) { UI->SelectEntry(Row); return; }
		Check(false, TEXT("catalog item has selectable recipe row"));
	}
	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Instance.IsValid() || Now > Deadline) { Check(false, TEXT("bounded runtime timeout")); return Finish(); }
		if (Now < Next || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* World = Instance->GetWorld(); if (!World) return true;
		auto* Saves = Instance->GetSubsystem<UknightSaveSubsystem>();
		auto* Flow = Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		if (!Saves || !Flow || Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		TArray<UUserWidget*> Menus; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Menus, UKnightMainMenuWidget::StaticClass(), false);
		auto* Menu = Menus.IsEmpty() ? nullptr : Cast<UKnightMainMenuWidget>(Menus[0]);
		auto* UI = Menu ? Menu->MaintenanceWidget.Get() : nullptr;
		if (Step > 1 && !Menu) return true;
		if (Step > 2 && (!UI || UI->IsTransitionActive())) return true;
		auto* Preview = UI ? UI->CraftingPreview.Get() : nullptr;
		switch (Step)
		{
		case 0:
			if (Saves->DoesSlotExist(TEXT("Preview"))) { Check(false, TEXT("fresh isolated profile required")); return Finish(); }
			Saves->SelectSlot(TEXT("Preview")); Saves->GetSaveGame()->Money = 999999;
			OriginalItems = Saves->GetSaveGame()->ItemCounts; OriginalEquipment = Saves->GetSaveGame()->EquippedItems;
			Saves->RequestSave();
			Catalog.Reset(UknightEquipmentSettings::LoadCatalog());
			for (const UknightCraftRecipeDefinition* Recipe : Catalog->Recipes)
				if (Recipe && Recipe->Result && !Recipe->RequiredCompletedQuestId.IsNone()) Parts.Add(Recipe->Result);
			break;
		case 1: if (!Flow->RequestOpenMainMenu()) return true; break;
		case 2: Menu->ShowPage(EKnightMainMenuPage::Maintenance); Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting); break;
		case 3:
			if (!Check(Preview && !Parts.IsEmpty(), TEXT("real crafting screen creates runtime preview"))) return Finish();
			Select(UI, Parts[PartIndex]); break;
		case 4:
		{
			const auto* Part = Parts[PartIndex]; auto* Expected = Part->StaticMesh.LoadSynchronous();
			Report += Part->GetPathName() + TEXT("\n");
			Check(Preview->SelectedPart == Part, TEXT("selected recipe identity reaches preview"));
			Check(UI->Btn_Execute->GetLocked(), TEXT("uncleared quest remains craft-locked with details visible"));
			if (Expected)
			{
				Check(Preview->Model && Preview->Model->GetStaticMesh() == Expected, TEXT("exact data-linked static mesh displayed"));
				if (!OriginalScene) OriginalScene = Preview->Scene.Get();
				Check(Preview->Scene.Get() == OriginalScene && Preview->Model->GetWorld() != World, TEXT("same isolated scene reused; no model in hangar world"));
				Check(Preview->Model->Bounds.Origin.Size() < .01f, TEXT("authored pivot recentered on bounds"));
				Check(Preview->Model->GetCollisionEnabled() == ECollisionEnabled::NoCollision, TEXT("preview has no gameplay collision"));
				const auto PreviewSize = Preview->GetCachedGeometry().GetLocalSize();
				Check(FMath::IsNearlyEqual(float(Preview->Target->SizeX) / Preview->Target->SizeY, float(PreviewSize.X / PreviewSize.Y), .005f), TEXT("capture and widget aspect agree without mesh stretching"));
				Check(Preview->GetCachedGeometry().GetAbsolutePosition().Y >= UI->Txt_PartState->GetCachedGeometry().GetAbsolutePosition().Y + UI->Txt_PartState->GetCachedGeometry().GetAbsoluteSize().Y,
					TEXT("preview starts below item name and ownership text"));
				for (int32 I = 0; I < Expected->GetStaticMaterials().Num(); ++I)
					Check(Preview->Model->GetMaterial(I) == Expected->GetMaterial(I), TEXT("original material slot retained"));
				TArray<FLinearColor> Pixels;
				Preview->Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Pixels);
				int32 Foreground = 0, MinX = Preview->Target->SizeX, MinY = Preview->Target->SizeY, MaxX = 0, MaxY = 0;
				for (int32 I = 0; I < Pixels.Num(); ++I) if (Pixels[I].A < .5f && Pixels[I].GetMax() > .01f)
				{
					++Foreground; const int32 X = I % Preview->Target->SizeX, Y = I / Preview->Target->SizeX;
					MinX = FMath::Min(MinX, X); MaxX = FMath::Max(MaxX, X); MinY = FMath::Min(MinY, Y); MaxY = FMath::Max(MaxY, Y);
				}
				Check(Foreground > 100, TEXT("actual GPU capture contains rendered foreground"));
				Check(MinX > 2 && MinY > 2 && MaxX < Preview->Target->SizeX - 3 && MaxY < Preview->Target->SizeY - 3, TEXT("complete rendered model stays inside capture bounds"));
			}
			else Check((!Preview->Model || !Preview->Model->GetStaticMesh()) && Preview->EmptyText->IsVisible() && !Preview->Image->IsVisible(), TEXT("missing static mesh clears model and displays no-preview label"));
			Capture(FString::Printf(TEXT("Item_%02d.png"), PartIndex));
			if (++PartIndex < Parts.Num()) { Step = 3; Next = Now + 1.5; return true; }
			break;
		}
		case 5:
			for (const auto* Part : Parts) if (Part->SlotTag == knightGameplayTags::Equipment_Slot_Head && !Part->StaticMesh.IsNull()) { Select(UI, Part); break; }
			break;
		case 6:
			CapturesAtRest = Preview->CaptureCount;
			Capture(TEXT("01_HeadIdle.png")); break;
		case 7:
			Check(Preview->CaptureCount == CapturesAtRest, TEXT("idle preview stops rendering"));
			Move(Preview->GetCachedGeometry().GetAbsolutePosition() + Preview->GetCachedGeometry().GetAbsoluteSize() * .5, false);
			Press(); Check(Preview->bDragging && Preview->HasMouseCapture(), TEXT("Slate press inside preview captures pointer"));
			Move(Pointer + FVector2D(180, -80), true); break;
		case 8:
			Check(Preview->Yaw != 0.f && Preview->Pitch != 0.f && Preview->CaptureCount > CapturesAtRest, TEXT("drag changes yaw/pitch and renders immediately"));
			Check(Preview->Model->Bounds.Origin.Size() < .01f, TEXT("rotating model stays centered"));
			Capture(TEXT("02_HeadDragged.png"));
			Move(Pointer + FVector2D(-900, -900), true); Release();
			Check(!Preview->bDragging && !Preview->HasMouseCapture(), TEXT("release outside preview ends capture"));
			Check(FMath::Abs(Preview->Pitch) <= 65.f, TEXT("pitch is clamped against flipping"));
			StoppedYaw = Preview->Yaw; break;
		case 9:
			Move(Pointer + FVector2D(50, 50), false);
			Check(Preview->Yaw == StoppedYaw, TEXT("released pointer no longer rotates model"));
			for (const auto* Part : Parts) Select(UI, Part);
			Check(Preview->Yaw == 0.f && Preview->Pitch == 0.f && Preview->Scene.Get() == OriginalScene, TEXT("rapid selections reset pose and reuse scene"));
			UI->SetCategory(2, false); break;
		case 10:
			Check(!Preview->bActive && !UI->CraftingPreviewFrame->IsVisible(), TEXT("equipment overview keeps existing layout and stops crafting preview"));
			UI->Close(); UI->Open(EKnightMaintenanceDestination::Crafting);
			for (const auto* Part : Parts) if (Part->SlotTag == knightGameplayTags::Equipment_Slot_Weapon) { Select(UI, Part); break; }
			break;
		case 11:
			Check(Preview->bActive && !Preview->bDragging && Preview->Yaw == 0.f, TEXT("screen reentry starts with clean pose/input"));
			Capture(TEXT("03_WeaponReopened.png"));
			Check(Saves->GetSaveGame()->Money == 999999 && OriginalItems.OrderIndependentCompareEqual(Saves->GetSaveGame()->ItemCounts)
				&& OriginalEquipment.OrderIndependentCompareEqual(Saves->GetSaveGame()->EquippedItems), TEXT("preview and input do not change ownership, money or equipment"));
			UI->Close(); CapturesAtRest = Preview->CaptureCount; break;
		case 12:
			Check(!Preview->bActive && !Preview->bDragging && Preview->CaptureCount == CapturesAtRest, TEXT("closing stops captures and drag processing"));
			UI->Open(EKnightMaintenanceDestination::Crafting);
			for (const auto* Part : Parts) if (Part->GetName() == TEXT("DA_Equipment_Janyeol_HeadA")) { Select(UI, Part); break; }
			break;
		case 13: Capture(TEXT("Head_Angle0.png")); break;
		case 14: Preview->Yaw = 90.f; Preview->PendingFrames = 3; Capture(TEXT("Head_Angle90.png")); break;
		case 15: Preview->Yaw = 180.f; Preview->PendingFrames = 3; Capture(TEXT("Head_Angle180.png")); break;
		case 16: Preview->Yaw = 270.f; Preview->PendingFrames = 3; Capture(TEXT("Head_Angle270.png")); break;
		case 17:
			return Finish();
		}
		++Step; Next = Now + 2.; return true;
	}
};

static FAutoConsoleCommandWithWorldAndArgs CraftPreviewCaptureCommand(
	TEXT("knight.UI.CaptureCraftPreview"), TEXT("Requires fresh CraftPreviewTest UserDir; argument is capture directory."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString UserDir;
		if (!World || Args.Num() != 1 || !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir)
			|| !UserDir.Contains(TEXT("CraftPreviewTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("CraftPreviewTest"))) return;
		auto Run = MakeShared<FKnightCraftPreviewCapture>(); Run->Instance = World->GetGameInstance(); Run->Out = Args[0];
		Run->Deadline = FPlatformTime::Seconds() + 300; Run->Next = FPlatformTime::Seconds() + 5;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }));
	}));
#endif
