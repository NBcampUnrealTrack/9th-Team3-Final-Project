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
#include "CommonButtonBase.h"
#include "UObject/UObjectIterator.h"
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
namespace
{
	/** Buttons on screen in the game world: visible, laid out, painted somewhere inside the viewport. */
	TArray<UCommonButtonBase*> ShownButtons()
	{
		TArray<UCommonButtonBase*> Out;
		for (TObjectIterator<UCommonButtonBase> It; It; ++It)
		{
			UCommonButtonBase* const Button = *It;
			if (!IsValid(Button) || Button->HasAnyFlags(RF_ClassDefaultObject) || !Button->GetWorld() || !Button->GetWorld()->IsGameWorld()) continue;
			const TSharedPtr<SWidget> Slate = Button->GetCachedWidget();
			if (!Slate || !Button->IsVisible() || Slate->GetTickSpaceGeometry().GetLocalSize().X <= 1.f) continue;
			// Hidden by an ancestor: Slate skips painting it, so its last paint is older than this frame.
			if (!Slate->GetVisibility().IsVisible() || !Slate->IsParentValid()) continue;
			bool bShown = true;
			for (TSharedPtr<SWidget> Up = Slate; Up; Up = Up->GetParentWidget())
				if (!Up->GetVisibility().IsVisible() || Up->GetRenderOpacity() <= .01f) { bShown = false; break; }
			if (bShown) Out.Add(Button);
		}
		return Out;
	}

	/** Where a mouse would click it: the middle of the button as painted, render transforms included.
	 *  Paint space is relative to the window, the cursor is on the desktop. */
	FVector2D PaintedCentre(const UWidget* Widget)
	{
		const FGeometry& Geometry = Widget->GetPaintSpaceGeometry();
		FVector2D At(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f));
		if (const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget->GetCachedWidget().ToSharedRef()))
			At += FVector2D(Window->GetPositionInScreen());
		return At;
	}

	void ClickAt(const FVector2D& At)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const uint32 Pointer = FSlateApplicationBase::CursorPointerIndex;
		const uint32 User = FSlateApplicationBase::CursorUserIndex;
		App.SetCursorPos(At);
		App.ProcessMouseMoveEvent(FPointerEvent(User, Pointer, At, At, TSet<FKey>(), EKeys::Invalid, 0.f, App.GetModifierKeys()));
		App.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(User, Pointer, At, At,
			TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.f, App.GetModifierKeys()));
		App.ProcessMouseButtonUpEvent(FPointerEvent(User, Pointer, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, App.GetModifierKeys()));
	}
}

/** Mouse reach check: every button on screen, is it the one a click on its painted middle lands on? */
static FAutoConsoleCommand GknightUIProbeButtonsCommand(
	TEXT("knight.UI.ProbeButtons"),
	TEXT("Logs every visible button and whether a click on its painted middle reaches it (ProbeButton name hit=1/0)."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (!FSlateApplication::IsInitialized()) return;
		FSlateApplication& App = FSlateApplication::Get();
		int32 Missed = 0, Count = 0;
		for (UCommonButtonBase* const Button : ShownButtons())
		{
			const FVector2D At = PaintedCentre(Button);
			const FWidgetPath Path = App.LocateWindowUnderMouse(At, App.GetInteractiveTopLevelWindows(), false, FSlateApplicationBase::CursorUserIndex);
			const bool bHit = Path.IsValid() && Path.ContainsWidget(Button->GetCachedWidget().Get());
			const FString Top = Path.IsValid() ? Path.Widgets.Last().Widget->GetTypeAsString() + TEXT(" ") + Path.Widgets.Last().Widget->GetReadableLocation() : TEXT("none");
			UE_LOG(LogknightUI, Display, TEXT("ProbeButton %s/%s hit=%d at=%s enabled=%d top=%s"), *GetNameSafe(Button->GetTypedOuter<UUserWidget>()),
				*Button->GetName(), bHit, *At.ToString(), Button->GetIsEnabled(), *Top);
			Missed += !bHit; ++Count;
		}
		UE_LOG(LogknightUI, Display, TEXT("ProbeButtons count=%d missed=%d"), Count, Missed);
	}));

/** Clicks a button where it is painted: knight.UI.SimClickWidget Button_Name [n] (n-th visible one of that name). */
static FAutoConsoleCommand GknightUISimClickWidgetCommand(
	TEXT("knight.UI.SimClickWidget"),
	TEXT("Clicks the painted middle of a visible button by name (knight.UI.SimClickWidget Btn_Execute)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() == 0 || !FSlateApplication::IsInitialized()) return;
		int32 Index = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0;
		for (UCommonButtonBase* const Button : ShownButtons())
		{
			if (Button->GetName() != Args[0] || Index-- > 0) continue;
			const FVector2D At = PaintedCentre(Button);
			ClickAt(At);
			UE_LOG(LogknightUI, Display, TEXT("SimClickWidget %s at=%s focus %s"), *Args[0], *At.ToString(), *DescribeFocus());
			return;
		}
		UE_LOG(LogknightUI, Display, TEXT("SimClickWidget %s not shown"), *Args[0]);
	}));
#endif
