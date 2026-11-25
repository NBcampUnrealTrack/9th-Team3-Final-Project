#include "HUD/knightHUDFrameStatus.h"

#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightUISubsystem.h"
#include "GameFramework/Pawn.h"
#include "ViewModels/knightVM_PlayerStatus.h"

namespace
{
	constexpr float PartHitDuration = .36f;
	const FLinearColor PartHitColor(FColor(255, 234, 184));
}

void UknightHUDFrameStatus::NativeConstruct()
{
	Super::NativeConstruct();

	const ULocalPlayer* const LocalPlayer = GetOwningLocalPlayer();
	const UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightVM_PlayerStatus* const VM = UI ? UI->GetPlayerStatusViewModel() : nullptr;
	if (!VM)
	{
		return;
	}
	ViewModel = VM;
	HitHandle = VM->OnPlayerPartHit.AddUObject(this, &ThisClass::StartPartFlash);

	using FFields = UknightVM_PlayerStatus::FFieldNotificationClassDescriptor;
	const UE::FieldNotification::FFieldId Fields[] = {
		FFields::HeadHealthPercent, FFields::TorsoHealthPercent, FFields::ArmsHealthPercent, FFields::LegsHealthPercent,
		FFields::BrokenParts, FFields::Stagger, FFields::bGroggy };
	for (const UE::FieldNotification::FFieldId& Field : Fields)
	{
		VM->AddFieldValueChangedDelegate(Field, INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged));
	}
	Refresh();
}

void UknightHUDFrameStatus::NativeDestruct()
{
	if (UknightVM_PlayerStatus* const VM = ViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
		VM->OnPlayerPartHit.Remove(HitHandle);
	}
	ViewModel.Reset();
	HitHandle.Reset();
	FTSTicker::RemoveTicker(HitTicker);
	HitTicker.Reset();
	HitPawn.Reset();
	for (float& Time : PartFlashLeft) Time = 0.f;
	Super::NativeDestruct();
}

void UknightHUDFrameStatus::HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	Refresh();
}

void UknightHUDFrameStatus::Refresh()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM) return;
	RefreshPartColors();
	if (Bar_Groggy)
	{
		// Poise sits at 0 for the whole stun, so the silhouette stays full until the Knight recovers.
		Bar_Groggy->SetPercent(VM->IsGroggy() ? 1.f : VM->GetStagger());
		Bar_Groggy->SetFillColorAndOpacity(GroggyColor);
	}
}

void UknightHUDFrameStatus::RefreshPartColors()
{
	const UknightVM_PlayerStatus* const VM = ViewModel.Get();
	if (!VM) return;
	const bool bSamePawn = HitPawn.IsValid() && HitPawn.Get() == GetOwningPlayerPawn();
	const TPair<UImage*, EknightBodyPart> Parts[] = {
		{ Img_PartHead, EknightBodyPart::Head }, { Img_PartTorso, EknightBodyPart::Torso },
		{ Img_PartArms, EknightBodyPart::Arms }, { Img_PartLegs, EknightBodyPart::Legs } };
	for (const TPair<UImage*, EknightBodyPart>& Part : Parts)
	{
		if (Part.Key)
		{
			const FLinearColor Base = VM->IsPartBroken(Part.Value) ? BrokenColor
				: VM->GetPartHealthPercent(Part.Value) <= DamagedThreshold ? DamagedColor : NormalColor;
			const float Strength = bSamePawn ? PartFlashLeft[static_cast<int32>(Part.Value)] / PartHitDuration : 0.f;
			Part.Key->SetColorAndOpacity(FMath::Lerp(Base, PartHitColor, FMath::Min(1.f, Strength * 1.5f)));
		}
	}
}

void UknightHUDFrameStatus::StartPartFlash(EknightBodyPart Part)
{
	APawn* Pawn = GetOwningPlayerPawn();
	if (!Pawn) return;
	if (HitPawn.Get() != Pawn)
	{
		for (float& Time : PartFlashLeft) Time = 0.f;
		HitPawn = Pawn;
	}
	PartFlashLeft[static_cast<int32>(Part)] = PartHitDuration;
	RefreshPartColors();
	if (!HitTicker.IsValid())
		HitTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickPartFlash));
}

bool UknightHUDFrameStatus::TickPartFlash(float DeltaTime)
{
	const bool bSamePawn = HitPawn.IsValid() && HitPawn.Get() == GetOwningPlayerPawn();
	bool bActive = false;
	for (float& Time : PartFlashLeft)
	{
		Time = bSamePawn ? FMath::Max(0.f, Time - FMath::Min(DeltaTime, .05f)) : 0.f;
		bActive |= Time > 0.f;
	}
	RefreshPartColors();
	if (!bActive) HitTicker.Reset();
	return bActive;
}
