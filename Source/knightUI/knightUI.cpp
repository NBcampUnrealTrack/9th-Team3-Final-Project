#include "knightUI.h"
#include "Modules/ModuleManager.h"
#include "Menu/UI/KnightMenuConfirmation.h"
#include "Screens/knightConfirmModal.h"

#if !UE_BUILD_SHIPPING
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#endif

class FKnightUIModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FKnightMenuConfirmation::Show.BindLambda([](APlayerController* PC, const FText& Title, const FText& Message,
			const FText& Action, FKnightMenuConfirmationResult Result) -> UUserWidget*
		{
			FknightConfirmRequest Request;
			Request.Title = Title; Request.Message = Message; Request.ConfirmText = Action;
			Request.CancelText = NSLOCTEXT("KnightMenu", "Cancel", "취소");
			return UknightConfirmModal::ShowAboveMenu(PC, Request, FknightConfirmResultDelegate::CreateLambda(
				[Result](EknightConfirmResult Answer) { Result.ExecuteIfBound(Answer == EknightConfirmResult::Confirmed); }));
		});
		FKnightMenuConfirmation::Cancel.BindLambda([](UUserWidget* Widget)
		{
			if (auto* Modal = Cast<UknightConfirmModal>(Widget)) Modal->Cancel();
		});
	}
	virtual void ShutdownModule() override
	{
		FKnightMenuConfirmation::Show.Unbind();
		FKnightMenuConfirmation::Cancel.Unbind();
	}
};
IMPLEMENT_MODULE(FKnightUIModule, knightUI);

DEFINE_LOG_CATEGORY(LogknightUI)

#if !UE_BUILD_SHIPPING
namespace
{
	FString DescribeFocus()
	{
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetUserFocusedWidget(0);
		return Focused.IsValid() ? Focused->ToString() : TEXT("none");
	}
}

/** Lets automated UI tests press keys: the key goes through Slate exactly like a real key press. */
static FAutoConsoleCommand GknightUISimKeyCommand(
	TEXT("knight.UI.SimKey"),
	TEXT("Presses and releases a key through Slate (knight.UI.SimKey Right). Logs the focused widget before and after."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() == 0 || !FSlateApplication::IsInitialized())
		{
			return;
		}
		const FKey Key(*Args[0]);
		const FString Before = DescribeFocus();
		const FKeyEvent Event(Key, FSlateApplication::Get().GetModifierKeys(), 0, false, 0, 0);
		const bool bHandled = FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
		UE_LOG(LogknightUI, Display, TEXT("SimKey %s handled=%d focus %s -> %s"), *Key.ToString(), bHandled, *Before, *DescribeFocus());
	}));

/** Lets automated UI tests click: knight.UI.SimClick 0.12 0.14 clicks at that fraction of the game viewport, through Slate. */
static FAutoConsoleCommand GknightUISimClickCommand(
	TEXT("knight.UI.SimClick"),
	TEXT("Moves to, presses and releases the left mouse button at a fraction of the game viewport (knight.UI.SimClick 0.5 0.5)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 2 || !FSlateApplication::IsInitialized() || !GEngine || !GEngine->GameViewport) return;
		const TSharedPtr<SViewport> Viewport = GEngine->GameViewport->GetGameViewportWidget();
		if (!Viewport) return;
		const FGeometry& Geometry = Viewport->GetTickSpaceGeometry();
		const FVector2D At = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(FCString::Atof(*Args[0]), FCString::Atof(*Args[1])));
		FSlateApplication& App = FSlateApplication::Get();
		const uint32 Pointer = FSlateApplicationBase::CursorPointerIndex;
		const uint32 User = FSlateApplicationBase::CursorUserIndex;
		App.SetCursorPos(At);
		App.ProcessMouseMoveEvent(FPointerEvent(User, Pointer, At, At, TSet<FKey>(), EKeys::Invalid, 0.f, App.GetModifierKeys()));
		const bool bDown = App.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(User, Pointer, At, At,
			TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.f, App.GetModifierKeys()));
		const bool bUp = App.ProcessMouseButtonUpEvent(FPointerEvent(User, Pointer, At, At,
			TSet<FKey>(), EKeys::LeftMouseButton, 0.f, App.GetModifierKeys()));
		UE_LOG(LogknightUI, Display, TEXT("SimClick %s down=%d up=%d focus %s"), *At.ToString(), bDown, bUp, *DescribeFocus());
	}));
#endif
