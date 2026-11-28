#include "HUD/knightHUDSlowMotion.h"

#include "Combat/knightGroggyFeedbackComponent.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "Foundation/knightUISubsystem.h"
#include "ViewModels/knightVM_PlayerStatus.h"

void UknightHUDSlowMotion::NativeConstruct()
{
	Super::NativeConstruct();
	// The groggy cue's cyan edge is now a scene-only radial pull. Keep the separate
	// player-knockdown white edge, impact flash and HUD dimming. Combat never crops the view.
	if (Img_Edge) Img_Edge->SetVisibility(ESlateVisibility::Collapsed);
	// Old/custom copies of this WBP may still contain the retired bars. The current
	// asset and builder omit them; never animate legacy copies back into the viewport.
	if (Img_LetterboxTop) Img_LetterboxTop->SetVisibility(ESlateVisibility::Collapsed);
	if (Img_LetterboxBottom) Img_LetterboxBottom->SetVisibility(ESlateVisibility::Collapsed);
	SetVisibility(ESlateVisibility::Collapsed);

	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr;
	if (!VM || IsDesignTime())
	{
		return;
	}
	ViewModel = VM;
	GroggyHandle = VM->OnGroggyPresentation.AddUObject(this, &ThisClass::HandleGroggyPresentation);
	KnockdownHandle = VM->OnPlayerKnockdown.AddUObject(this, &ThisClass::HandleKnockdown);
}

void UknightHUDSlowMotion::NativeDestruct()
{
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->OnGroggyPresentation.Remove(GroggyHandle);
		VM->OnPlayerKnockdown.Remove(KnockdownHandle);
	}
	ViewModel.Reset();
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
	SetHUDOpacity(1.f);
	Super::NativeDestruct();
}

void UknightHUDSlowMotion::HandleGroggyPresentation(bool bImpact)
{
	if (bImpact)
	{
		const APawn* Pawn = GetOwningPlayerPawn();
		const UknightGroggyFeedbackComponent* Feedback = Pawn ? Pawn->FindComponentByClass<UknightGroggyFeedbackComponent>() : nullptr;
		bUseRaidImpactFlash = Feedback && Feedback->UsesRaidPeripheralTone();
		RaidFlashStartOpacity = bUseRaidImpactFlash && Flash > 0.f && Img_Flash ? Img_Flash->GetRenderOpacity() : 0.f;
		Flash = 1.f;
	}
	StartTicker();
}

void UknightHUDSlowMotion::HandleKnockdown()
{
	KnockdownTime = 0.f;
	StartTicker();
}

void UknightHUDSlowMotion::StartTicker()
{
	if (!Ticker.IsValid())
	{
		SetVisibility(ESlateVisibility::HitTestInvisible);
		// Real time: the knockdown slow scales the whole world, but the effect keeps its own pace.
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return Tick(DeltaTime); }));
	}
	Tick(0.f);
}

bool UknightHUDSlowMotion::Tick(float DeltaTime)
{
	DeltaTime = FMath::Min(DeltaTime, 0.05f);
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();

	// The component knows when every path ends (missed prediction, freeze without a slow, cancel), so follow it instead of timing it here.
	const bool bGroggy = VM && VM->IsGroggyPresentationActive();
	const float Step = bGroggy ? (GroggyEnterTime > 0.f ? DeltaTime / GroggyEnterTime : 1.f) : -(GroggyExitTime > 0.f ? DeltaTime / GroggyExitTime : 1.f);
	GroggyWeight = FMath::Clamp(GroggyWeight + Step, 0.f, 1.f);
	Flash = HitFlashTime > 0.f ? FMath::Max(0.f, Flash - DeltaTime / HitFlashTime) : 0.f;

	float Knockdown = 0.f;
	if (KnockdownTime >= 0.f)
	{
		KnockdownTime += DeltaTime;
		// Strong through the slow, then fades: 1 to 0.6 while held, 0.6 to 0 after.
		if (KnockdownTime < KnockdownHoldTime)
		{
			Knockdown = 1.f - 0.4f * KnockdownTime / KnockdownHoldTime;
		}
		else if (KnockdownTime < KnockdownHoldTime + KnockdownFadeTime)
		{
			Knockdown = 0.6f * (1.f - (KnockdownTime - KnockdownHoldTime) / KnockdownFadeTime);
		}
		else
		{
			KnockdownTime = -1.f;
		}
	}

	// Retain the existing HUD fade timing, independently of the removed letterbox.
	const float HUDDimWeight = 1.f - FMath::Square(1.f - GroggyWeight);
	if (Img_Edge)
	{
		Img_Edge->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Img_Flash)
	{
		float Opacity = HitFlashOpacity * Flash;
		if (bUseRaidImpactFlash)
		{
			// Keep the white contact accent inside the stage grade's highlight range.
			// A retrigger rises from the currently visible flash instead of summing it.
			const float Age = 1.f - Flash;
			const float Attack = FMath::SmoothStep(0.f, .3f, Age);
			const float Release = 1.f - FMath::SmoothStep(.3f, 1.f, Age);
			Opacity = FMath::Lerp(RaidFlashStartOpacity, FMath::Min(HitFlashOpacity, .12f), Attack) * Release;
		}
		Img_Flash->SetRenderOpacity(Opacity);
	}
	if (Img_KnockdownEdge)
	{
		Img_KnockdownEdge->SetRenderOpacity(KnockdownEdgeOpacity * Knockdown);
	}
	SetHUDOpacity(1.f - GroggyHUDDim * HUDDimWeight);

	if (!bGroggy && GroggyWeight <= 0.f && Flash <= 0.f && KnockdownTime < 0.f)
	{
		SetHUDOpacity(1.f);
		SetVisibility(ESlateVisibility::Collapsed);
		Ticker.Reset();
		return false;
	}
	return true;
}

void UknightHUDSlowMotion::SetHUDOpacity(float Opacity)
{
	const bool bDim = Opacity < 1.f;
	if (!bDim && !bHUDDimmed)
	{
		return;
	}
	bHUDDimmed = bDim;
	// Widgets drawn after this one in the layout are the HUD. ColorAndOpacity, not RenderOpacity, so widgets that set
	// their own render opacity (repair kit, groggy noise) keep it.
	UPanelWidget* const Parent = GetParent();
	if (!Parent)
	{
		return;
	}
	for (int32 Index = Parent->GetChildIndex(this) + 1; Index < Parent->GetChildrenCount(); ++Index)
	{
		if (UUserWidget* const Sibling = Cast<UUserWidget>(Parent->GetChildAt(Index)))
		{
			Sibling->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, Opacity));
		}
	}
}
