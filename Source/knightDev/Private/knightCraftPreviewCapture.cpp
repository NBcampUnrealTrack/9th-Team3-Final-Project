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
#include "Engine/StreamableManager.h"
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
#include "StaticMeshResources.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"

struct FKnightCraftPreviewCapture : TSharedFromThis<FKnightCraftPreviewCapture>
{
	TWeakObjectPtr<UGameInstance> Instance;
	FString Out, Report;
	int32 Step = 0, Failures = 0, PartIndex = 0;
	double Next = 0, Deadline = 0;
	TArray<const UknightPartItemDefinition*> Parts;
	FPreviewScene* OriginalScene = nullptr;
	uint64 CapturesAtRest = 0;
	FVector2D Pointer;
	float StoppedYaw = 0.f;
	TMap<FGameplayTag, FPrimaryAssetId> OriginalEquipment;
	TMap<FPrimaryAssetId, int32> OriginalItems;
	bool bDirectionsOnly = false;
	bool bPairsOnly = false;
	int32 DirectionCase = 0, DirectionPhase = 0;
	FVector SurfaceLocal;
	FVector OtherArmSurfaceLocal;
	FVector2D SurfaceBefore, CursorDelta;
	FVector2D OtherArmSurfaceBefore;
	FTransform CameraBefore;
	FTransform HangarCameraBefore;
	FVector2D ProjectSurface(UKnightEquipmentPreviewWidget* Preview, const FVector& MeshPoint) const
	{
		const FVector P = Preview->Capture->GetComponentTransform().InverseTransformPosition(
			Preview->Model->GetComponentTransform().TransformPosition(MeshPoint));
		const FGeometry& Geometry = Preview->Image->GetCachedGeometry();
		const FVector2D Size = Geometry.GetLocalSize();
		const double TanH = FMath::Tan(FMath::DegreesToRadians(Preview->Capture->FOVAngle * .5));
		const double CaptureAspect = double(Preview->Target->SizeX) / Preview->Target->SizeY;
		return Geometry.LocalToAbsolute(FVector2D(
			.5 + P.Y / (P.X * TanH) * .5, .5 - P.Z / (P.X * TanH / CaptureAspect) * .5) * Size);
	}
	bool PickSurface(UKnightEquipmentPreviewWidget* Preview, const FVector2D UV = FVector2D(.5, .5))
	{
		// Ray-test actual rendered triangles, without enabling collision in the preview world.
		const auto& LOD = Preview->Model->GetStaticMesh()->GetRenderData()->LODResources[0];
		const auto Indices = LOD.IndexBuffer.GetArrayView();
		const FTransform Transform = Preview->Model->GetComponentTransform();
		const FVector Start = Preview->Capture->GetComponentLocation();
		const double TanH = FMath::Tan(FMath::DegreesToRadians(Preview->Capture->FOVAngle * .5));
		const double TanV = TanH * Preview->Target->SizeY / Preview->Target->SizeX;
		const FVector Direction = Preview->Capture->GetComponentTransform().TransformVectorNoScale(
			FVector(1., (UV.X - .5) * 2. * TanH, (.5 - UV.Y) * 2. * TanV));
		const FVector End = Start + Direction * Start.Size() * 2.;
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			FVector Hit, Normal;
			if (FMath::SegmentTriangleIntersection(Start, End,
				Transform.TransformPosition(FVector(LOD.VertexBuffers.PositionVertexBuffer.VertexPosition(Indices[I]))),
				Transform.TransformPosition(FVector(LOD.VertexBuffers.PositionVertexBuffer.VertexPosition(Indices[I + 1]))),
				Transform.TransformPosition(FVector(LOD.VertexBuffers.PositionVertexBuffer.VertexPosition(Indices[I + 2]))), Hit, Normal))
			{
				const double Distance = FVector::DistSquared(Start, Hit);
				if (Distance < Best) { Best = Distance; SurfaceLocal = Transform.InverseTransformPosition(Hit); }
			}
		}
		return Best < TNumericLimits<double>::Max();
	}
	bool TickDirections(UKnightMaintenanceWidget* UI)
	{
		auto* Preview = UI->CraftingPreview.Get();
		if (!Preview || !Preview->Model) { Check(false, TEXT("direction check has real model")); return Finish(); }
		const FVector2D Deltas[] = { { 30, 0 }, { -30, 0 }, { 0, -30 }, { 0, 30 } };
		const TCHAR* Names[] = { TEXT("Right"), TEXT("Left"), TEXT("Up"), TEXT("Down") };
		const float Yaws[] = { 0.f, 90.f, 180.f, 270.f };
		const int32 Direction = DirectionCase % 4, Pose = DirectionCase / 4;
		const FString Name = FString::Printf(TEXT("Pose%d_%s"), Pose, Names[Direction]);
		if (DirectionPhase == 0)
		{
			Preview->Yaw = Yaws[Pose]; Preview->Pitch = 0.f; Preview->PendingFrames = 1;
		}
		else if (DirectionPhase == 1)
		{
			if (!Check(PickSurface(Preview), TEXT("picked visible center surface on actual mesh triangles"))) return Finish();
			SurfaceBefore = ProjectSurface(Preview, SurfaceLocal); CameraBefore = Preview->Capture->GetComponentTransform();
			const APlayerCameraManager* Camera = UI->GetOwningPlayer()->PlayerCameraManager;
			HangarCameraBefore = FTransform(Camera->GetCameraRotation(), Camera->GetCameraLocation());
			Move(SurfaceBefore, false); Press();
			Check(Preview->bDragging && Preview->HasMouseCapture(), TEXT("real Slate press captures preview"));
			Capture(Name + TEXT("_Before.png"));
		}
		else if (DirectionPhase == 2)
		{
			CursorDelta = Deltas[Direction];
			const auto& Geometry = Preview->GetCachedGeometry();
			Move(Geometry.LocalToAbsolute(Geometry.AbsoluteToLocal(Pointer) + CursorDelta), true);
			Release();
		}
		else
		{
			const FVector2D Motion = ProjectSurface(Preview, SurfaceLocal) - SurfaceBefore;
			Report += FString::Printf(TEXT("%s cursor=(%.2f,%.2f) surface=(%.2f,%.2f) yaw=%.2f pitch=%.2f\n"),
				*Name, CursorDelta.X, CursorDelta.Y, Motion.X, Motion.Y, Preview->Yaw, Preview->Pitch);
			Check(FVector2D::DotProduct(Motion, CursorDelta) > 1., *FString::Printf(TEXT("%s grabbed surface follows cursor"), *Name));
			Check(Preview->Capture->GetComponentTransform().Equals(CameraBefore) && Preview->Model->Bounds.Origin.Size() < .01,
				TEXT("camera and model center stay fixed"));
			const APlayerCameraManager* Camera = UI->GetOwningPlayer()->PlayerCameraManager;
			Check(FTransform(Camera->GetCameraRotation(), Camera->GetCameraLocation()).Equals(HangarCameraBefore), TEXT("hangar camera unaffected"));
			Check(!Preview->bDragging && !Preview->HasMouseCapture(), TEXT("release ends drag"));
			Check(FMath::IsNearlyEqual(FMath::Abs(Preview->Pitch), Direction >= 2 ? 10.5f : 0.f, .01f), TEXT("vertical sensitivity unchanged"));
			Check(FMath::IsNearlyEqual(FMath::Abs(FMath::UnwindDegrees(Preview->Yaw - Yaws[Pose])), Direction < 2 ? 13.5f : 0.f, .01f), TEXT("horizontal sensitivity unchanged"));
			Capture(Name + TEXT("_After.png"));
			if (++DirectionCase >= 16)
			{
				// Allow the final requested rendered frame to complete before exiting.
				Step = 17; Next = FPlatformTime::Seconds() + 2.; return true;
			}
			DirectionPhase = -1;
		}
		++DirectionPhase; Next = FPlatformTime::Seconds() + .6; return true;
	}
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
		if (bPairsOnly) return false;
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
		if (bDirectionsOnly && Step == 4) return TickDirections(UI);
		switch (Step)
		{
		case 0:
			if (Saves->DoesSlotExist(TEXT("Preview"))) { Check(false, TEXT("fresh isolated profile required")); return Finish(); }
			Saves->SelectSlot(TEXT("Preview")); Saves->GetSaveGame()->Money = 999999;
			Saves->GetSaveGame()->bHasTutorialProgressData = true;
			Saves->GetSaveGame()->TutorialProgress = EKnightTutorialProgress::Completed;
			OriginalItems = Saves->GetSaveGame()->ItemCounts; OriginalEquipment = Saves->GetSaveGame()->EquippedItems;
			Saves->RequestSave();
			break;
		case 1: if (!Flow->RequestOpenMainMenu()) return true; break;
		case 2: Menu->ShowPage(EKnightMainMenuPage::Maintenance); Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting); break;
		case 3:
			if (Parts.IsEmpty())
			{
				const FGameplayTag Slots[] = {knightGameplayTags::Equipment_Slot_Head, knightGameplayTags::Equipment_Slot_Torso,
					knightGameplayTags::Equipment_Slot_Arms, knightGameplayTags::Equipment_Slot_Legs, knightGameplayTags::Equipment_Slot_Weapon};
				for (const FGameplayTag Slot : Slots)
				{
					UI->SetSlot(Slot, false);
					for (const UKnightMaintenanceEntryWidget* Entry : UI->Entries)
						if (const auto* Part = Entry->GetPart()) Parts.AddUnique(Part);
				}
				if (bPairsOnly)
				{
					Parts.RemoveAll([](const UknightPartItemDefinition* Part)
					{
						const FString Name = Part->GetName();
						return !((Name.Contains(TEXT("Janyeol")) || Name.Contains(TEXT("Janhyang")))
							&& (Name.EndsWith(TEXT("ArmsB")) || Name.EndsWith(TEXT("LegsB"))));
					});
					if (!Check(Parts.Num() == 4, TEXT("all four paired B recipes are present"))) return Finish();
				}
				Report += FString::Printf(TEXT("Actual crafting rows: %d\n"), Parts.Num());
			}
			if (!Check(Preview && !Parts.IsEmpty(), TEXT("real crafting screen creates runtime preview"))) return Finish();
			if (bDirectionsOnly)
			{
				for (const auto* Part : Parts) if (Part->GetName() == TEXT("DA_Equipment_Janyeol_HeadA")) { Select(UI, Part); break; }
				break;
			}
			Select(UI, Parts[PartIndex]); ++Step; Next = Now + .8; return true;
		case 4:
		{
			const auto* Part = Parts[PartIndex];
			const auto& ExpectedRef = Part->GetCraftPreviewMesh();
			// Observe the UI's own async load and Slate layout without loading the asset in the test.
			if (!ExpectedRef.IsNull() && Preview->SelectedPart == Part && (Preview->PendingFrames > 0
				|| (!Preview->Image->IsVisible() && !Preview->EmptyText->IsVisible()))) return true;
			const auto* Expected = ExpectedRef.Get();
			Report += Part->GetPrimaryAssetId().ToString() + TEXT(" => ") + GetPathNameSafe(Expected) + TEXT("\n");
			Check(Preview->SelectedPart == Part, TEXT("selected recipe identity reaches preview"));
			if (bPairsOnly && !Check(!ExpectedRef.IsNull() && ExpectedRef.ToString().Contains(TEXT("SM_CraftPreview_")),
				TEXT("B recipe uses an authored pair snapshot"))) return Finish();
			if (UI->SelectedRecipe && !UI->SelectedRecipe->RequiredCompletedQuestId.IsNone())
				Check(UI->Btn_Execute->GetLocked(), TEXT("uncleared quest remains craft-locked with details visible"));
			if (!ExpectedRef.IsNull())
			{
				if (!Check(Expected && Preview->Model && Preview->Model->GetStaticMesh() == Expected,
					TEXT("exact data-linked static mesh displayed"))) return Finish();
				if (!OriginalScene) OriginalScene = Preview->Scene.Get();
				Check(Preview->Scene.Get() == OriginalScene && Preview->Model->GetWorld() != World, TEXT("same isolated scene reused; no model in hangar world"));
				Check(Preview->Model->Bounds.Origin.Size() < .01f, TEXT("authored pivot recentered on bounds"));
				Check(Preview->Model->GetCollisionEnabled() == ECollisionEnabled::NoCollision, TEXT("preview has no gameplay collision"));
				const auto ImageSize = Preview->Image->GetCachedGeometry().GetAbsoluteSize();
				Check(ImageSize.Y > 0.f && FMath::IsNearlyEqual(float(Preview->Target->SizeX) / Preview->Target->SizeY,
					float(ImageSize.X / ImageSize.Y), .005f) && Preview->Model->GetComponentScale().Equals(FVector::OneVector),
					TEXT("render target matches the drawn image; preview component has uniform unit scale"));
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
			Capture(Part->GetName() + TEXT(".png"));
			if (++PartIndex < Parts.Num()) { Step = 3; Next = Now + .12; return true; }
			if (bPairsOnly) { Step = 17; Next = Now + .4; return true; }
			break;
		}
		case 5:
			for (const auto* Part : Parts) if (Part->GetName() == TEXT("DA_Equipment_Janyeol_Arms")) { Select(UI, Part); break; }
			break;
		case 6:
			if (!Preview->Model || !Preview->Model->GetStaticMesh() || !Preview->Image->IsVisible()
				|| Preview->PendingFrames > 0 || Now < Preview->WarmupUntil) return true;
			CapturesAtRest = Preview->CaptureCount;
			Capture(TEXT("01_ArmsIdle.png")); break;
		case 7:
			Check(Preview->CaptureCount == CapturesAtRest, TEXT("idle preview stops rendering"));
			if (!Check(PickSurface(Preview, FVector2D(.62, .5)), TEXT("picked actual right-side armor triangles"))) return Finish();
			OtherArmSurfaceLocal = SurfaceLocal;
			OtherArmSurfaceBefore = ProjectSurface(Preview, OtherArmSurfaceLocal);
			if (!Check(PickSurface(Preview, FVector2D(.38, .5)), TEXT("picked actual left-side armor triangles"))) return Finish();
			SurfaceBefore = ProjectSurface(Preview, SurfaceLocal);
			CameraBefore = Preview->Capture->GetComponentTransform();
			Move(SurfaceBefore, false);
			Press(); Check(Preview->bDragging && Preview->HasMouseCapture(), TEXT("Slate press inside preview captures pointer"));
			CursorDelta = FVector2D(28, -26);
			Move(Pointer + CursorDelta, true); break;
		case 8:
			Check(Preview->Yaw != 0.f && Preview->Pitch != 0.f && Preview->CaptureCount > CapturesAtRest, TEXT("drag changes yaw/pitch and renders immediately"));
			Check(FVector2D::DotProduct(ProjectSurface(Preview, SurfaceLocal) - SurfaceBefore, CursorDelta) > 1.f,
				TEXT("visible surface follows the dragged pointer"));
			Check(!ProjectSurface(Preview, OtherArmSurfaceLocal).Equals(OtherArmSurfaceBefore, 1.), TEXT("opposite arm moves with the dragged arm"));
			Check(Preview->Model->Bounds.Origin.Size() < .01f && Preview->Capture->GetComponentTransform().Equals(CameraBefore),
				TEXT("pair stays on one centered pivot with a steady camera"));
			Capture(TEXT("02_ArmsDragged.png"));
			break;
		case 9:
			Move(Pointer + FVector2D(-900, -900), true); Release();
			Check(!Preview->bDragging && !Preview->HasMouseCapture(), TEXT("release outside preview ends capture"));
			Check(FMath::Abs(Preview->Pitch) <= 65.f, TEXT("pitch is clamped against flipping"));
			StoppedYaw = Preview->Yaw;
			Move(Pointer + FVector2D(50, 50), false);
			Check(Preview->Yaw == StoppedYaw, TEXT("released pointer no longer rotates model"));
			for (const auto* Part : Parts) Select(UI, Part);
			Check(Preview->Yaw == 0.f && Preview->Pitch == 0.f && Preview->Scene.Get() == OriginalScene, TEXT("rapid selections reset pose and reuse scene"));
			for (const auto* Part : Parts) if (Part->GetName() == TEXT("DA_Equipment_Janyeol_HeadB")) { Select(UI, Part); break; }
			break;
		case 10:
			Check(Preview->SelectedPart && Preview->SelectedPart->GetName() == TEXT("DA_Equipment_Janyeol_HeadB")
				&& Preview->Model && Preview->Model->GetStaticMesh()
				&& Preview->Model->GetStaticMesh() == Preview->SelectedPart->GetCraftPreviewMesh().Get() && Preview->Image->IsVisible(),
				TEXT("latest selected mesh renders after rapid selection"));
			UI->SetCategory(2, false);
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
		if (!World || Args.IsEmpty() || Args.Num() > 2 || !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir)
			|| !UserDir.Contains(TEXT("CraftPreviewTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("CraftPreviewTest"))) return;
		auto Run = MakeShared<FKnightCraftPreviewCapture>(); Run->Instance = World->GetGameInstance(); Run->Out = Args[0];
		Run->bDirectionsOnly = Args.Num() == 2 && Args[1] == TEXT("Directions");
		Run->bPairsOnly = Args.Num() == 2 && Args[1] == TEXT("Pairs");
		Run->Deadline = FPlatformTime::Seconds() + 300; Run->Next = FPlatformTime::Seconds() + 5;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }));
	}));
#endif
