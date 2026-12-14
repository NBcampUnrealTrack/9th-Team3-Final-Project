#include "KnightStageMapWidget.h"

#include "CommonTextBlock.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
	// 스타일 가이드 색 (sRGB → 선형).
	const FLinearColor MapFrost(FColor(0xA8, 0xC8, 0xF0));
	const FLinearColor FrostDim(FColor(0x5F, 0x7F, 0xA8));
	const FLinearColor MapWhite(FColor(0xF4, 0xF8, 0xFC));
	const FLinearColor MapBlue(FColor(0x77, 0xC5, 0xFF));
	const FLinearColor LockedGrey(FColor(0x7A, 0x84, 0x90));

	/** Clicks that move less than this are clicks, not drags. Slate units. */
	constexpr float ClickSlop = 4.f;
	/** Clicks this close to a region's mark or name also count. */
	constexpr float MarkerHitRadius = 22.f;
	constexpr int32 MaxRegions = 8;

	FLinearColor WithAlpha(const FLinearColor& Color, float Alpha)
	{
		return FLinearColor(Color.R, Color.G, Color.B, Color.A * Alpha);
	}

	/** Texture coordinates of a location: u from longitude, v from latitude (north up). */
	FVector2D ToUV(const FVector2D& LocationDegrees)
	{
		return FVector2D((LocationDegrees.X + 180.0) / 360.0, (90.0 - LocationDegrees.Y) / 180.0);
	}

	/** Region edge scale at an angle around the centre; same formula as the material so clicks match the drawing. */
	float RegionWobble(float Angle, const FVector2D& CenterUV)
	{
		return 1.f + 0.12f * FMath::Sin(3.f * Angle + static_cast<float>(CenterUV.X) * 40.f)
			+ 0.07f * FMath::Cos(5.f * Angle + static_cast<float>(CenterUV.Y) * 40.f);
	}

	FSlateFontInfo QuestFont(TSubclassOf<UCommonTextStyle> TextStyle)
	{
		if (const UCommonTextStyle* const Style = TextStyle ? TextStyle->GetDefaultObject<UCommonTextStyle>() : nullptr)
		{
			FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14);
			Style->GetFont(Font);
			Font.Size = FMath::Min(Font.Size, 16);
			return Font;
		}
		if (UFont* const ProjectFont = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR")))
		{
			return FSlateFontInfo(ProjectFont, 14, TEXT("Regular"));
		}
		return FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14);
	}

	FVector2D QuestPinSize(const FText& Label, const FSlateFontInfo& Font)
	{
		const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Label, Font);
		return FVector2D(FMath::Max(76.0, TextSize.X + 24.0), FMath::Max(30.0, TextSize.Y + 10.0));
	}
}

UKnightStageMapWidget::UKnightStageMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// No child widgets, so the widget itself has to take the mouse.
	SetVisibilityInternal(ESlateVisibility::Visible);
	SetIsFocusable(true);
}

void UKnightStageMapWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	InitialVisibleLatitude = VisibleLatitude;
	if (MapMaterial)
	{
		MapMID = UMaterialInstanceDynamic::Create(MapMaterial, this);
		MapBrush.SetResourceObject(MapMID);
		MapBrush.DrawAs = ESlateBrushDrawType::Image;
	}
}

void UKnightStageMapWidget::SetMarkers(const TArray<FKnightMapMarker>& InMarkers)
{
	Markers = InMarkers;
    // Arc-length lookup is geometry-only. Refreshes rebuild it without restarting the clock.
    ContourLengths.Reset();
    for (const auto& Marker : Markers)
    {
        auto& Lengths = ContourLengths.Add(Marker.StageId); Lengths.Add(0.f);
        const auto UV = ToUV(Marker.Location);
        FVector2D Previous(-RegionWobble(-PI,UV),0);
        for (int32 I=1; I<=256; ++I)
        {
            const float A = -PI + 2.f * PI * I / 256.f;
            const FVector2D Point = FVector2D(FMath::Cos(A),FMath::Sin(A)) * RegionWobble(A,UV);
            Lengths.Add(Lengths.Last() + FVector2D::Distance(Previous,Point)); Previous = Point;
        }
        const float Total = Lengths.Last(); for (float& Length : Lengths) Length /= Total;
    }
	for (auto It = SelectionWeights.CreateIterator(); It; ++It)
		if (!Markers.ContainsByPredicate([&](const FKnightMapMarker& M) { return M.StageId == It.Key(); })) It.RemoveCurrent();
	HoveredIndex = INDEX_NONE;
	if (!Markers.ContainsByPredicate([this](const FKnightMapMarker& Marker) { return Marker.StageId == SelectedStageId; }))
	{
		SelectedStageId = NAME_None;
	}
	// Open on the middle of the stages until the player moves the map.
	if (!bUserTouched && !Markers.IsEmpty())
	{
		FVector2D Sum = FVector2D::ZeroVector;
		for (const FKnightMapMarker& Marker : Markers)
		{
			Sum += Marker.Location;
		}
		Center = Sum / Markers.Num();
	}
}

void UKnightStageMapWidget::SetQuestMarkers(const TArray<FKnightMapQuestMarker>& InMarkers)
{
	QuestMarkers = InMarkers;
	HoveredQuestIndex = INDEX_NONE;
	if (!QuestMarkers.ContainsByPredicate([this](const FKnightMapQuestMarker& Marker) { return Marker.QuestId == SelectedQuestId; }))
	{
		SelectedQuestId = NAME_None;
	}
}

void UKnightStageMapWidget::SetSelectedQuest(FName QuestId)
{
	SelectedQuestId = QuestId;
}

bool UKnightStageMapWidget::CycleQuestMarker(int32 Direction)
{
    TArray<FName> Ids;
    for (const auto& Pin : QuestMarkers) if (Pin.RegionId == SelectedStageId) Ids.Add(Pin.QuestId);
    if (Ids.IsEmpty()) return false;
    const int32 Current = Ids.IndexOfByKey(SelectedQuestId);
    const int32 Next = Current == INDEX_NONE ? (Direction >= 0 ? 0 : Ids.Num()-1)
        : (Current + (Direction >= 0 ? 1 : -1) + Ids.Num()) % Ids.Num();
    OnQuestClicked.Broadcast(Ids[Next]);
    return true;
}

float UKnightStageMapWidget::GetContourAngle(FName RegionId, float Phase) const
{
    const TArray<float>* Lengths = ContourLengths.Find(RegionId);
    if (!Lengths || Lengths->Num()<2) return Phase;
    int32 Index=1; while (Index<Lengths->Num()-1 && (*Lengths)[Index]<Phase) ++Index;
    const float T = (Phase-(*Lengths)[Index-1]) / FMath::Max(SMALL_NUMBER,(*Lengths)[Index]-(*Lengths)[Index-1]);
    return (Index-1+T) / (Lengths->Num()-1);
}

bool UKnightStageMapWidget::IsStageLocked(FName StageId) const
{
	const FKnightMapMarker* const Marker = Markers.FindByPredicate([StageId](const FKnightMapMarker& Entry) { return Entry.StageId == StageId; });
	return Marker && Marker->bLocked;
}

void UKnightStageMapWidget::SetPadFocus(FName StageId)
{
	PadFocusStageId = StageId;
	if (!StageId.IsNone() && FSlateApplication::IsInitialized()) FSlateApplication::Get().PlaySound(HoverSound);
}

void UKnightStageMapWidget::PlayDenied()
{
	DeniedAt = UiClock;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().PlaySound(DeniedSound);
}

bool UKnightStageMapWidget::GetMarkerScreenRect(FName StageId, FSlateRect& OutAbsolute) const
{
	const FKnightMapMarker* const Marker = Markers.FindByPredicate([StageId](const FKnightMapMarker& Entry) { return Entry.StageId == StageId; });
	const FGeometry& Geometry = GetCachedGeometry();
	const FVector2D LocalSize = Geometry.GetLocalSize();
	if (!Marker || LocalSize.IsNearlyZero()) return false;
	const FMapView View = MakeView(LocalSize);
	const FVector2D Position = ToLocal(Marker->Location, View);
	if (!FSlateRect(FVector2D::ZeroVector, LocalSize).ContainsPoint(Position)) return false;
	// The painted edge reaches about 1.2x the radius; the name and status sit below it.
	const double Reach = Marker->RegionRadius * View.PixelsPerDegree * 1.2;
	FSlateRect Local(Position.X - Reach, Position.Y - Reach, Position.X + Reach, Position.Y + Reach + 44.0);
	if (FSlateApplication::IsInitialized())
	{
		const FSlateFontInfo Font = QuestFont(LabelTextStyle);
		for (const FKnightMapQuestMarker& Pin : QuestMarkers)
		{
			if (Pin.RegionId != StageId) continue;
			const FVector2D PinCenter = ToLocal(Pin.Location, View), Half = QuestPinSize(Pin.Label, Font) * .5;
			Local = Local.Expand(FSlateRect(PinCenter - Half, PinCenter + Half));
		}
	}
	Local = FSlateRect(FMath::Max(Local.Left, 0.0), FMath::Max(Local.Top, 0.0), FMath::Min(Local.Right, LocalSize.X), FMath::Min(Local.Bottom, LocalSize.Y));
	const FVector2D TopLeft = Geometry.LocalToAbsolute(FVector2D(Local.Left, Local.Top));
	const FVector2D BottomRight = Geometry.LocalToAbsolute(FVector2D(Local.Right, Local.Bottom));
	OutAbsolute = FSlateRect(TopLeft.X, TopLeft.Y, BottomRight.X, BottomRight.Y);
	return true;
}

float UKnightStageMapWidget::GetAvailablePulse(int32 Index) const
{
	// Launchable regions breathe so they read as "press here"; locked and selected ones stay still.
	if (!Markers.IsValidIndex(Index) || Markers[Index].bLocked || Markers[Index].StageId == SelectedStageId) return 0.f;
	const float Phase = 2.f * PI * UiClock / FMath::Max(.5f, AvailablePulsePeriod) + Index * .7f;
	return .3f + .45f * (.5f - .5f * FMath::Cos(Phase));
}

void UKnightStageMapWidget::SetSelectedStage(FName StageId)
{
	if (StageId != SelectedStageId)
	{
		SelectTime = Time;
	}
	SelectedStageId = StageId;
}

void UKnightStageMapWidget::RestoreSelection(FName StageId)
{
	SelectedStageId = StageId;
	SelectTime = Time;
	SelectionWeights.Reset();
	if (!StageId.IsNone()) SelectionWeights.Add(StageId, 1.f);
}

void UKnightStageMapWidget::ResetView()
{
	RestoreSelection(NAME_None); SelectedQuestId = NAME_None; PadFocusStageId = NAME_None;
	VisibleLatitude = InitialVisibleLatitude; bUserTouched = false;
	bDragging = bDragMoved = bFocusing = false; Velocity = FVector2D::ZeroVector;
	SetHovered(INDEX_NONE); SetHoveredQuest(INDEX_NONE);
	Center = FVector2D::ZeroVector;
	for (const auto& M : Markers) Center += M.Location;
	if (!Markers.IsEmpty()) Center /= Markers.Num();
}

void UKnightStageMapWidget::RestoreView(FVector2D InCenter, float Latitude)
{
	Center = InCenter; VisibleLatitude = FMath::Clamp(Latitude, 35.f, 150.f);
	bUserTouched = true; bDragging = bDragMoved = bFocusing = false; Velocity = FVector2D::ZeroVector;
	SetHovered(INDEX_NONE); SetHoveredQuest(INDEX_NONE);
}

void UKnightStageMapWidget::FocusStage(FName StageId)
{
	const FKnightMapMarker* const Marker = Markers.FindByPredicate([StageId](const FKnightMapMarker& Entry) { return Entry.StageId == StageId; });
	if (!Marker)
	{
		return;
	}
	FocusCenter = Marker->Location;
	bFocusing = true;
	bUserTouched = true;
	Velocity = FVector2D::ZeroVector;
}

UKnightStageMapWidget::FMapView UKnightStageMapWidget::MakeView(const FVector2D& LocalSize) const
{
	FMapView View;
	View.LocalSize = LocalSize;
	// Zoom from the height, but never so far out that the map is narrower than the widget.
	View.PixelsPerDegree = FMath::Max(static_cast<float>(LocalSize.Y) / FMath::Min(VisibleLatitude, 2.f * LatitudeLimit),
		static_cast<float>(LocalSize.X) / 360.f);
	View.PixelsPerDegree = FMath::Max(View.PixelsPerDegree, UE_KINDA_SMALL_NUMBER);
	View.Center = ClampCenter(Center, View);
	return View;
}

FVector2D UKnightStageMapWidget::ClampCenter(const FVector2D& InCenter, const FMapView& View) const
{
	// The view never leaves the map: half the visible span from each edge.
	const double HalfLon = FMath::Min(View.LocalSize.X * 0.5 / View.PixelsPerDegree, 180.0);
	const double HalfLat = FMath::Min(View.LocalSize.Y * 0.5 / View.PixelsPerDegree, static_cast<double>(LatitudeLimit));
	return FVector2D(FMath::Clamp(InCenter.X, -180.0 + HalfLon, 180.0 - HalfLon), FMath::Clamp(InCenter.Y, -LatitudeLimit + HalfLat, LatitudeLimit - HalfLat));
}

FVector2D UKnightStageMapWidget::ToLocal(const FVector2D& LocationDegrees, const FMapView& View) const
{
	return View.LocalSize * 0.5 + FVector2D(LocationDegrees.X - View.Center.X, View.Center.Y - LocationDegrees.Y) * View.PixelsPerDegree;
}

void UKnightStageMapWidget::ApplyToMaterial(const FVector2D& LocalSize)
{
	if (!MapMID)
	{
		return;
	}
	const FMapView View = MakeView(LocalSize);
	const FVector2D TopLeftUV = ToUV(FVector2D(View.Center.X - LocalSize.X * 0.5 / View.PixelsPerDegree, View.Center.Y + LocalSize.Y * 0.5 / View.PixelsPerDegree));
	const FVector2D SizeUV(LocalSize.X / View.PixelsPerDegree / 360.0, LocalSize.Y / View.PixelsPerDegree / 180.0);
	MapMID->SetVectorParameterValue(TEXT("ViewRect"), FLinearColor(TopLeftUV.X, TopLeftUV.Y, SizeUV.X, SizeUV.Y));
	MapMID->SetVectorParameterValue(TEXT("MapPixels"), FLinearColor(360.f * View.PixelsPerDegree, 180.f * View.PixelsPerDegree, 0.f, 0.f));

	const float Phase = FMath::Fmod(FMath::Max(0.f, Time - SelectTime) / FMath::Max(.1f, LoopDuration), 1.f);
    const float Sweep = GetContourAngle(SelectedStageId, Phase);
	MapMID->SetScalarParameterValue(TEXT("Blink"), 0.f);
	MapMID->SetVectorParameterValue(TEXT("SelectionTuning"), FLinearColor(OutlineBrightness, SelectionGlowWidth, InteriorOpacity, 0.f));

	for (int32 Index = 0; Index < MaxRegions; ++Index)
	{
		FLinearColor Region(0.f, 0.f, 0.f, 0.f);
		if (Markers.IsValidIndex(Index))
		{
			const FKnightMapMarker& Marker = Markers[Index];
			// A locked region never takes the hover state: it is not selectable, only explained by the tooltip.
			const float State = Marker.StageId == SelectedStageId ? 3.f : (Index == HoveredIndex && !Marker.bLocked ? 2.f : 1.f);
			const FVector2D UV = ToUV(Marker.Location);
			Region = FLinearColor(UV.X, UV.Y, Marker.RegionRadius * View.PixelsPerDegree, State + (Marker.bLocked ? 3.f : 0.f));
		}
		static const FName RegionNames[MaxRegions] = { TEXT("Region0"), TEXT("Region1"), TEXT("Region2"), TEXT("Region3"),
			TEXT("Region4"), TEXT("Region5"), TEXT("Region6"), TEXT("Region7") };
		MapMID->SetVectorParameterValue(RegionNames[Index], Region);
		const FName Id = Markers.IsValidIndex(Index) ? Markers[Index].StageId : NAME_None;
		const bool bLocked = Markers.IsValidIndex(Index) && Markers[Index].bLocked;
		// W is the edge glow: full on hover, the idle pulse otherwise.
		const float Glow = bLocked ? 0.f : FMath::Max(Index == HoveredIndex ? 1.f : 0.f, GetAvailablePulse(Index));
		MapMID->SetVectorParameterValue(FName(*FString::Printf(TEXT("RegionEffect%d"), Index)),
			FLinearColor(SelectionWeights.FindRef(Id), Sweep, !SelectedStageId.IsNone() && Id == SelectedStageId ? SelectionWeights.FindRef(Id) : 0.f, Glow));
	}
}

void UKnightStageMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!SelectedStageId.IsNone()) Time += FMath::Max(0.f, InDeltaTime);
	UiClock += FMath::Max(0.f, InDeltaTime);
	for (const auto& Marker : Markers)
	{
		float& Weight = SelectionWeights.FindOrAdd(Marker.StageId);
		Weight = FMath::FInterpConstantTo(Weight, Marker.StageId == SelectedStageId ? 1.f : 0.f,
			InDeltaTime, 1.f / FMath::Max(.01f, SelectionFadeDuration));
	}
	const FVector2D LocalSize = MyGeometry.GetLocalSize();
	const FMapView View = MakeView(LocalSize);

	if (bFocusing)
	{
		// Aim at the nearest centre the edges allow, or the glide never settles on a region near the edge.
		const FVector2D Target = ClampCenter(FocusCenter, View);
		const float Alpha = 1.f - FMath::Exp(-8.f * InDeltaTime);
		Center = FMath::Lerp(View.Center, Target, Alpha);
		if (FVector2D::Distance(Center, Target) < 0.01)
		{
			Center = Target;
			bFocusing = false;
		}
	}
	else if (!bDragging)
	{
		// Let a flick keep sliding for a moment.
		Center += Velocity * InDeltaTime;
		Velocity *= FMath::Exp(-4.f * InDeltaTime);
	}
	const FVector2D Clamped = ClampCenter(Center, View);
	// Hitting an edge stops the slide on that axis instead of pushing against it.
	if (Clamped.X != Center.X) Velocity.X = 0.0;
	if (Clamped.Y != Center.Y) Velocity.Y = 0.0;
	Center = Clamped;
	ApplyToMaterial(LocalSize);
}

int32 UKnightStageMapWidget::FindMarkerAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	const FMapView View = MakeView(LocalSize);
	int32 Best = INDEX_NONE;
	float BestRatio = 1.f;
	// Inside a painted region first; the nearest centre (relative to size) wins where two overlap.
	for (int32 Index = 0; Index < FMath::Min(Markers.Num(), MaxRegions); ++Index)
	{
		const FKnightMapMarker& Marker = Markers[Index];
		const FVector2D Offset = LocalPosition - ToLocal(Marker.Location, View);
		const float Angle = FMath::Atan2(static_cast<float>(Offset.Y), static_cast<float>(Offset.X));
		const float Radius = Marker.RegionRadius * View.PixelsPerDegree * RegionWobble(Angle, ToUV(Marker.Location));
		const float Ratio = static_cast<float>(Offset.Size()) / FMath::Max(Radius, UE_KINDA_SMALL_NUMBER);
		if (Ratio < BestRatio)
		{
			BestRatio = Ratio;
			Best = Index;
		}
	}
	if (Best != INDEX_NONE)
	{
		return Best;
	}

	float BestDistance = MarkerHitRadius;
	for (int32 Index = 0; Index < Markers.Num(); ++Index)
	{
		const float Distance = static_cast<float>(FVector2D::Distance(ToLocal(Markers[Index].Location, View), LocalPosition));
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Index;
		}
	}
	return Best;
}

int32 UKnightStageMapWidget::FindQuestMarkerAt(const FVector2D& LocalPosition, const FVector2D& LocalSize) const
{
	if (!FSlateApplication::IsInitialized()) return INDEX_NONE;
	const FMapView View = MakeView(LocalSize);
	const FSlateFontInfo Font = QuestFont(LabelTextStyle);
	for (int32 Index = QuestMarkers.Num() - 1; Index >= 0; --Index)
	{
		const FKnightMapQuestMarker& Marker = QuestMarkers[Index];
		const FVector2D Position = ToLocal(Marker.Location, View);
		const FVector2D HalfSize = QuestPinSize(Marker.Label, Font) * 0.5;
		if (FSlateRect(Position - HalfSize, Position + HalfSize).ContainsPoint(LocalPosition)) return Index;
	}
	return INDEX_NONE;
}

void UKnightStageMapWidget::SetHovered(int32 Index)
{
	if (Index == HoveredIndex)
	{
		return;
	}
	HoveredIndex = Index;
	UpdateCursor();
	if (Markers.IsValidIndex(Index) && !Markers[Index].bLocked && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().PlaySound(HoverSound);
	}
}

void UKnightStageMapWidget::UpdateCursor()
{
	// The pointing hand only over something that can actually be picked.
	const bool bClickable = (Markers.IsValidIndex(HoveredIndex) && !Markers[HoveredIndex].bLocked)
		|| (QuestMarkers.IsValidIndex(HoveredQuestIndex) && !QuestMarkers[HoveredQuestIndex].bLocked);
	SetCursor(bClickable ? EMouseCursor::Hand : EMouseCursor::Default);
}

void UKnightStageMapWidget::SetHoveredQuest(int32 Index)
{
	if (Index == HoveredQuestIndex) return;
	HoveredQuestIndex = Index;
	UpdateCursor();
	if (QuestMarkers.IsValidIndex(Index) && !QuestMarkers[Index].bLocked && FSlateApplication::IsInitialized()) FSlateApplication::Get().PlaySound(HoverSound);
}

FReply UKnightStageMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bDragging = true;
	bDragMoved = false;
	bFocusing = false;
	Velocity = FVector2D::ZeroVector;
	DragStart = DragLast = InMouseEvent.GetScreenSpacePosition();
	DragLastTime = FPlatformTime::Seconds();
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UKnightStageMapWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FVector2D LocalSize = InGeometry.GetLocalSize();
	if (!bDragging)
	{
		PadFocusStageId = NAME_None; // The mouse takes over from the gamepad focus.
		const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		SetHoveredQuest(FindQuestMarkerAt(Local, LocalSize));
		SetHovered(HoveredQuestIndex == INDEX_NONE ? FindMarkerAt(Local, LocalSize) : INDEX_NONE);
		return FReply::Unhandled();
	}

	const FVector2D Screen = InMouseEvent.GetScreenSpacePosition();
	// Work in local units so the feel does not change with the window size.
	const FVector2D Delta = InGeometry.AbsoluteToLocal(Screen) - InGeometry.AbsoluteToLocal(DragLast);
	DragLast = Screen;
	if (!bDragMoved && !bGuideLock && FVector2D::Distance(InGeometry.AbsoluteToLocal(Screen), InGeometry.AbsoluteToLocal(DragStart)) > ClickSlop)
	{
		bDragMoved = true;
		bUserTouched = true;
		SetHovered(INDEX_NONE);
		SetHoveredQuest(INDEX_NONE);
	}
	if (bDragMoved)
	{
		// The map follows the cursor: dragging right shows land further west, dragging down shows land further north.
		const FMapView View = MakeView(LocalSize);
		const FVector2D Step = FVector2D(-Delta.X, Delta.Y) / View.PixelsPerDegree;
		Center = ClampCenter(View.Center + Step, View);
		const double Now = FPlatformTime::Seconds();
		const double Dt = FMath::Max(Now - DragLastTime, 1.0 / 240.0);
		DragLastTime = Now;
		Velocity = FMath::Lerp(Velocity, Step / Dt, 0.5);
	}
	return FReply::Handled();
}

FReply UKnightStageMapWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bDragging || InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bDragging = false;
	// A held mouse that stopped moving should not fling the map on release.
	if (FPlatformTime::Seconds() - DragLastTime > 0.08)
	{
		Velocity = FVector2D::ZeroVector;
	}
	if (!bDragMoved)
	{
		const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		const int32 QuestIndex = FindQuestMarkerAt(Local, InGeometry.GetLocalSize());
		if (QuestIndex != INDEX_NONE)
		{
			const FKnightMapQuestMarker& Quest = QuestMarkers[QuestIndex];
			if (Quest.bLocked)
			{
				PlayDenied();
				return FReply::Handled().ReleaseMouseCapture();
			}
			const bool bNewRegion = SelectedStageId != Quest.RegionId;
			SetSelectedStage(Quest.RegionId);
			SetSelectedQuest(Quest.QuestId);
			if (bNewRegion) FocusStage(Quest.RegionId);
			if (FSlateApplication::IsInitialized()) FSlateApplication::Get().PlaySound(SelectSound);
			OnQuestClicked.Broadcast(Quest.QuestId);
			return FReply::Handled().ReleaseMouseCapture();
		}
		const int32 Index = FindMarkerAt(Local, InGeometry.GetLocalSize());
		if (Index != INDEX_NONE && Markers[Index].bLocked)
		{
			PlayDenied();
		}
		else if (Index != INDEX_NONE)
		{
			const bool bNewRegion = SelectedStageId != Markers[Index].StageId;
			SetSelectedStage(Markers[Index].StageId);
			if (bNewRegion) FocusStage(SelectedStageId);
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().PlaySound(SelectSound);
			}
			OnStageClicked.Broadcast(SelectedStageId);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply UKnightStageMapWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const float Wheel = InMouseEvent.GetWheelDelta();
	if (FMath::IsNearlyZero(Wheel) || bGuideLock) return FReply::Unhandled();
	VisibleLatitude = FMath::Clamp(VisibleLatitude * FMath::Pow(0.9f, Wheel), 35.f, 150.f);
	bUserTouched = true;
	Velocity = FVector2D::ZeroVector;
	return FReply::Handled();
}

void UKnightStageMapWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	if (!bDragging)
	{
		SetHovered(INDEX_NONE);
		SetHoveredQuest(INDEX_NONE);
	}
}

void UKnightStageMapWidget::SetTransitionReveal(float Progress, float Intensity, float Width, float GlowWidth, bool bActive, bool bRetreating)
{
	TransitionReveal = FMath::Clamp(Progress, 0.f, 1.f); TransitionScan = Intensity;
	TransitionWidth = Width; TransitionGlow = GlowWidth; bTransitionReveal = bActive; bTransitionRetreating = bRetreating;
	InvalidateLayoutAndVolatility();
}

int32 UKnightStageMapWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FMapView View = MakeView(LocalSize);
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	const FSlateRect Bounds(FVector2D::ZeroVector, LocalSize);
	if (bTransitionReveal && TransitionReveal <= 0.f) return LayerId;

	// Everything but the leader line stays inside the map.
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));
	if (bTransitionReveal)
		OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.MakeChild(FVector2D(LocalSize.X * TransitionReveal, LocalSize.Y), FSlateLayoutTransform())));
	if (MapMID)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(), &MapBrush, ESlateDrawEffect::None, FLinearColor(1.f, 1.f, 1.f, Opacity));
	}

	FSlateFontInfo Font;
	FLinearColor LabelColor = MapFrost;
	if (const UCommonTextStyle* const Style = LabelTextStyle ? LabelTextStyle->GetDefaultObject<UCommonTextStyle>() : nullptr)
	{
		Style->GetFont(Font);
		LabelColor = Style->Color;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

	++LayerId;
	TArray<FVector2f> Points;
	FVector2D SelectedPosition = FVector2D::ZeroVector;
	bool bSelectedVisible = false;
	for (int32 Index = 0; Index < Markers.Num(); ++Index)
	{
		const FKnightMapMarker& Marker = Markers[Index];
		const FVector2D Position = ToLocal(Marker.Location, View);
		const bool bSelected = Marker.StageId == SelectedStageId;
		const bool bHovered = Index == HoveredIndex;
		const float RegionPixels = Marker.RegionRadius * View.PixelsPerDegree;


		// Diamond mark on the centre.
		const FLinearColor MarkColor = bSelected ? MapBlue : (Marker.bLocked ? LockedGrey : (bHovered ? MapWhite : MapFrost));
		constexpr float Mark = 6.f;
		Points = { FVector2f(Position) + FVector2f(0.f, -Mark), FVector2f(Position) + FVector2f(Mark, 0.f), FVector2f(Position) + FVector2f(0.f, Mark),
			FVector2f(Position) + FVector2f(-Mark, 0.f), FVector2f(Position) + FVector2f(0.f, -Mark) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MarkColor, Opacity), true, 1.5f);

		if (bSelected)
		{
			SelectedPosition = Position;
			bSelectedVisible = Bounds.ContainsPoint(Position);
		}
		if (!Marker.Label.IsEmpty() && Font.FontObject)
		{
			// The name sits under the region, past the widest wobble (about 1.2x the radius).
			const FVector2D TextSize = Measure->Measure(Marker.Label, Font);
			FSlateFontInfo StatusFont = Font; StatusFont.Size = FMath::Min(Font.Size, 16);
			double BlockHeight = TextSize.Y + 3.f;
			for (const FText& State : { Marker.Availability, Marker.ClearHistory })
				if (!State.IsEmpty()) BlockHeight += Measure->Measure(State, StatusFont).Y + 2.f;
			// Keep authored region/pin locations unchanged. When the block cannot fit below
			// a visible southern region, put it above the silhouette instead of clipping it.
			double LabelY = Position.Y + RegionPixels * 1.2 + 4.0;
			if (Bounds.ContainsPoint(Position) && LabelY + BlockHeight > LocalSize.Y - 10.f)
				LabelY = FMath::Max(10.0, Position.Y - RegionPixels * 1.2 - BlockHeight - 4.0);
			const FVector2f TextPosition(Position.X - TextSize.X * 0.5, LabelY);
			const FLinearColor TextColor = bSelected ? MapWhite : (Marker.bLocked ? FrostDim : (bHovered ? MapWhite : LabelColor));
			FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(TextPosition + FVector2f(1.f, 1.f))),
				Marker.Label, Font, ESlateDrawEffect::None, FLinearColor(0.f, 0.01f, 0.03f, 0.85f * Opacity));
			FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(TextPosition)),
				Marker.Label, Font, ESlateDrawEffect::None, WithAlpha(TextColor, Opacity));
			double StatusY = TextPosition.Y + TextSize.Y + 3.f;
			// "출격 가능" (with a drawn play mark) breathes with the region; "잠김" stays dim.
			const float Pulse = GetAvailablePulse(Index);
			const FLinearColor StateColor = bSelected ? MapBlue : Marker.bLocked ? FrostDim
				: FMath::Lerp(MapFrost, MapBlue, FMath::Clamp((Pulse - .3f) / .45f, 0.f, 1.f));
			for (const FText& State : { Marker.Availability, Marker.ClearHistory })
			{
				if (State.IsEmpty()) continue;
				const FVector2D StateSize = Measure->Measure(State, StatusFont);
				const bool bReadyBadge = !Marker.bLocked && State.EqualTo(Marker.Availability);
				const float MarkWidth = bReadyBadge ? 10.f : 0.f;
				const float StateX = static_cast<float>(Position.X - (StateSize.X + MarkWidth) * .5) + MarkWidth;
				if (bReadyBadge)
				{
					// Drawn, not a glyph: the label font and the translations stay free of symbol characters.
					const float Mid = static_cast<float>(StatusY + StateSize.Y * .5);
					Points = { FVector2f(StateX - 9.f, Mid - 4.f), FVector2f(StateX - 3.f, Mid), FVector2f(StateX - 9.f, Mid + 4.f), FVector2f(StateX - 9.f, Mid - 4.f) };
					FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None,
						WithAlpha(StateColor, .86f * Opacity), true, 1.5f);
				}
				FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(StateSize),
					FSlateLayoutTransform(FVector2f(StateX, StatusY))), State, StatusFont,
					ESlateDrawEffect::None, WithAlpha(StateColor, .86f * Opacity));
				StatusY += StateSize.Y + 2.f;
			}
		}
	}

	// Quest pins share the region's map coordinates, so dragging and zooming cannot separate them from the land.
	const FSlateFontInfo PinFont = QuestFont(LabelTextStyle);
	const FSlateBrush* const PinBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	for (int32 Index = 0; Index < QuestMarkers.Num(); ++Index)
	{
		const FKnightMapQuestMarker& Marker = QuestMarkers[Index];
		const FVector2D Position = ToLocal(Marker.Location, View);
		const FVector2D PinSize = QuestPinSize(Marker.Label, PinFont);
		const FVector2D TopLeft = Position - PinSize * 0.5;
		if (!Bounds.ContainsPoint(Position)) continue;
		const bool bSelected = Marker.QuestId == SelectedQuestId;
		const bool bHovered = Index == HoveredQuestIndex;
		const FLinearColor Edge = bSelected ? MapBlue : (Marker.bLocked ? LockedGrey : (bHovered ? MapWhite : MapFrost));
		FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(PinSize), FSlateLayoutTransform(FVector2f(TopLeft))),
			PinBrush, ESlateDrawEffect::None, WithAlpha(Edge, Opacity));
		FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(PinSize - FVector2D(2.0)), FSlateLayoutTransform(FVector2f(TopLeft + FVector2D(1.0)))),
			PinBrush, ESlateDrawEffect::None, WithAlpha(FLinearColor(FColor(15, 25, 35)), 0.94f * Opacity));
		const FVector2D TextSize = Measure->Measure(Marker.Label, PinFont);
		const FVector2D TextPosition = Position - TextSize * 0.5;
		FSlateDrawElement::MakeText(OutDrawElements, ++LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextPosition))),
			Marker.Label, PinFont, ESlateDrawEffect::None, WithAlpha(Marker.bLocked ? FrostDim : (bSelected ? MapBlue : MapWhite), Opacity));
	}

	PaintLockTooltip(AllottedGeometry, OutDrawElements, LayerId, Bounds, Opacity);

	// Thin frame with brighter corner ticks.
	const FVector2f Size(LocalSize);
	Points = { FVector2f(0.5f, 0.5f), FVector2f(Size.X - 0.5f, 0.5f), FVector2f(Size.X - 0.5f, Size.Y - 0.5f), FVector2f(0.5f, Size.Y - 0.5f), FVector2f(0.5f, 0.5f) };
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MapFrost, 0.3f * Opacity), true, 1.f);
	constexpr float Tick = 18.f;
	for (const FVector2f& Corner : { FVector2f(1.f, 1.f), FVector2f(Size.X - 1.f, 1.f), FVector2f(Size.X - 1.f, Size.Y - 1.f), FVector2f(1.f, Size.Y - 1.f) })
	{
		const FVector2f Inward(Corner.X < Size.X * 0.5f ? 1.f : -1.f, Corner.Y < Size.Y * 0.5f ? 1.f : -1.f);
		Points = { Corner + FVector2f(Inward.X * Tick, 0.f), Corner, Corner + FVector2f(0.f, Inward.Y * Tick) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MapFrost, 0.9f * Opacity), true, 2.f);
	}
	if (bTransitionReveal)
	{
		OutDrawElements.PopClip();
		// Lightweight, non-interactive Slate scan. Both halo and short tail remain
		// clipped to the real map bounds; no render target or off-map overlay.
		const float X = LocalSize.X * TransitionReveal;
		const float Glow = FMath::Max(2.f, TransitionGlow);
		const float Direction = bTransitionRetreating ? 1.f : -1.f;
		const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		const FLinearColor Blue(FColor(102, 169, 211));
		auto Strip = [&](float Offset, float Width, float Alpha)
		{
			FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(Width, LocalSize.Y), FSlateLayoutTransform(FVector2f(X + Offset - Width * .5f, 0))),
				Brush, ESlateDrawEffect::None, WithAlpha(Blue, Alpha * TransitionScan * Opacity));
		};
		for (int32 I = -24; I <= 24; ++I)
		{
			const float Offset = I * Glow / 8.f;
			const float Halo = .10f * FMath::Exp(-FMath::Square(Offset / Glow) * 2.f);
			const float Tail = Offset * Direction > 0.f ? .12f * FMath::Exp(-FMath::Abs(Offset) / Glow) : 0.f;
			Strip(Offset, Glow / 8.f, Halo + Tail);
		}
		Strip(0.f, TransitionWidth, .8f);
	}
	OutDrawElements.PopClip();

	// Leader line: mark → diagonal → short shelf → panel edge (same shape as the lock-on marker).
	// The panel rectangle must come from its paint-space geometry like AllottedGeometry; its tick-space (cached) geometry is in
	// desktop coordinates and only lines up when the window sits at the desktop origin.
	const UWidget* const Target = LeaderTarget.Get();
	if (bSelectedVisible && Target && Target->IsVisible() && (!bTransitionReveal || TransitionReveal > .85f))
	{
		const FGeometry& TargetGeometry = Target->GetPaintSpaceGeometry();
		const double InsetScale = TargetGeometry.GetAccumulatedLayoutTransform().GetScale();
		const FVector2D TopLeft = AllottedGeometry.AbsoluteToLocal(TargetGeometry.GetAbsolutePosition()
			+ FVector2D(LeaderInset.Left, LeaderInset.Top) * InsetScale);
		const FVector2D BottomRight = AllottedGeometry.AbsoluteToLocal(TargetGeometry.GetAbsolutePosition() + TargetGeometry.GetAbsoluteSize()
			- FVector2D(LeaderInset.Right, LeaderInset.Bottom) * InsetScale);
		if (BottomRight.X > TopLeft.X && BottomRight.Y > TopLeft.Y)
		{
			const bool bTargetOnRight = TopLeft.X > SelectedPosition.X;
			const float Side = bTargetOnRight ? 1.f : -1.f;
			const float EdgeX = static_cast<float>(bTargetOnRight ? TopLeft.X : BottomRight.X);
			const float AnchorY = FMath::Clamp(static_cast<float>(SelectedPosition.Y), static_cast<float>(TopLeft.Y) + 24.f, static_cast<float>(BottomRight.Y) - 24.f);
			Points = { FVector2f(SelectedPosition) + FVector2f(Side * 10.f, 0.f), FVector2f(EdgeX - Side * 36.f, AnchorY), FVector2f(EdgeX, AnchorY) };
			const float LeaderAlpha = bTransitionReveal ? FMath::Clamp((TransitionReveal - .85f) / .15f, 0.f, 1.f) : 1.f;
			FSlateDrawElement::MakeLines(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MapBlue, .9f * Opacity * LeaderAlpha), true, 1.5f);
		}
	}
	return LayerId;
}

void UKnightStageMapWidget::PaintLockTooltip(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32& LayerId,
	const FSlateRect& Bounds, float Opacity) const
{
	// One tooltip at a time: a hovered locked pin, else a hovered locked region, else the gamepad-focused one.
	FText Name, Reason;
	FVector2D Anchor = FVector2D::ZeroVector;
	float AnchorGap = 0.f;
	const FMapView View = MakeView(AllottedGeometry.GetLocalSize());
	const FSlateFontInfo PinFont = QuestFont(LabelTextStyle);
	if (QuestMarkers.IsValidIndex(HoveredQuestIndex) && QuestMarkers[HoveredQuestIndex].bLocked)
	{
		const FKnightMapQuestMarker& Pin = QuestMarkers[HoveredQuestIndex];
		Name = Pin.Label;
		Reason = Pin.LockReason;
		Anchor = ToLocal(Pin.Location, View);
		AnchorGap = static_cast<float>(QuestPinSize(Pin.Label, PinFont).X * .5) + 8.f;
	}
	else
	{
		int32 Index = Markers.IsValidIndex(HoveredIndex) && Markers[HoveredIndex].bLocked ? HoveredIndex : INDEX_NONE;
		if (Index == INDEX_NONE && !PadFocusStageId.IsNone())
			Index = Markers.IndexOfByPredicate([this](const FKnightMapMarker& M) { return M.StageId == PadFocusStageId && M.bLocked; });
		if (Index == INDEX_NONE) return;
		Name = Markers[Index].Label;
		Reason = Markers[Index].LockReason.IsEmpty() ? Markers[Index].Availability : Markers[Index].LockReason;
		Anchor = ToLocal(Markers[Index].Location, View);
		AnchorGap = Markers[Index].RegionRadius * View.PixelsPerDegree * .6f + 10.f;
	}
	if (Reason.IsEmpty() || !Bounds.ContainsPoint(Anchor) || !FSlateApplication::IsInitialized()) return;

	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateFontInfo TitleFont = PinFont;
	FSlateFontInfo BodyFont = PinFont; BodyFont.Size = FMath::Max(11, PinFont.Size - 2);
	const FVector2D TitleSize = Measure->Measure(Name, TitleFont);
	const FVector2D BodySize = Measure->Measure(Reason, BodyFont);
	constexpr float Pad = 10.f, IconWidth = 14.f;
	const FVector2D BoxSize(FMath::Max(TitleSize.X + IconWidth + 6.f, BodySize.X) + Pad * 2.f, TitleSize.Y + BodySize.Y + Pad * 2.f + 4.f);

	// Right of the anchor; flip left at the edge, and keep it on the map vertically.
	FVector2D TopLeft(Anchor.X + AnchorGap, Anchor.Y - BoxSize.Y * .5);
	if (TopLeft.X + BoxSize.X > Bounds.Right - 6.f) TopLeft.X = Anchor.X - AnchorGap - BoxSize.X;
	TopLeft.X = FMath::Clamp(TopLeft.X, Bounds.Left + 6.0, FMath::Max(Bounds.Left + 6.0, Bounds.Right - 6.0 - BoxSize.X));
	TopLeft.Y = FMath::Clamp(TopLeft.Y, Bounds.Top + 6.0, FMath::Max(Bounds.Top + 6.0, Bounds.Bottom - 6.0 - BoxSize.Y));

	// Denied click: 0.3 s shake that settles, with a brighter frame.
	const float Since = UiClock - DeniedAt;
	const float Denied = Since >= 0.f && Since < .3f ? 1.f - Since / .3f : 0.f;
	TopLeft.X += FMath::Sin(Since * 70.f) * 5.f * Denied;

	const FSlateBrush* const Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FLinearColor Frame = FMath::Lerp(FrostDim, MapWhite, Denied);
	FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(BoxSize), FSlateLayoutTransform(FVector2f(TopLeft))),
		Brush, ESlateDrawEffect::None, WithAlpha(FLinearColor(FColor(8, 16, 26)), .92f * Opacity));
	const FVector2f A(TopLeft), B(TopLeft + BoxSize);
	TArray<FVector2f> Points = { A, FVector2f(B.X, A.Y), B, FVector2f(A.X, B.Y), A };
	FSlateDrawElement::MakeLines(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(Frame, .8f * Opacity), true, 1.f);
	// Holo corner brackets, as on the map frame.
	constexpr float Tick = 8.f;
	for (const FVector2f& Corner : { A, FVector2f(B.X, A.Y), B, FVector2f(A.X, B.Y) })
	{
		const FVector2f In(Corner.X == A.X ? 1.f : -1.f, Corner.Y == A.Y ? 1.f : -1.f);
		Points = { Corner + FVector2f(In.X * Tick, 0.f), Corner, Corner + FVector2f(0.f, In.Y * Tick) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MapFrost, Opacity), true, 2.f);
	}

	// Padlock: shackle arc over a small body.
	const FVector2f Lock(A.X + Pad + 5.f, A.Y + Pad + static_cast<float>(TitleSize.Y) * .5f + 1.f);
	Points.Reset();
	for (int32 Step = 0; Step <= 8; ++Step)
	{
		const float Angle = PI + PI * Step / 8.f;
		Points.Add(Lock + FVector2f(FMath::Cos(Angle) * 3.5f, FMath::Sin(Angle) * 3.5f - 1.f));
	}
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(MapFrost, Opacity), true, 1.5f);
	FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(10.f, 7.f), FSlateLayoutTransform(Lock + FVector2f(-5.f, -1.f))),
		Brush, ESlateDrawEffect::None, WithAlpha(MapFrost, Opacity));

	FSlateDrawElement::MakeText(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(TitleSize), FSlateLayoutTransform(A + FVector2f(Pad + IconWidth + 6.f, Pad))),
		Name, TitleFont, ESlateDrawEffect::None, WithAlpha(MapWhite, Opacity));
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(BodySize), FSlateLayoutTransform(A + FVector2f(Pad, Pad + static_cast<float>(TitleSize.Y) + 4.f))),
		Reason, BodyFont, ESlateDrawEffect::None, WithAlpha(MapBlue, Opacity));
}
