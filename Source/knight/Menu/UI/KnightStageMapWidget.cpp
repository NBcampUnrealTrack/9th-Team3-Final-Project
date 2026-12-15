#include "KnightStageMapWidget.h"

#include "CommonTextBlock.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Menu/UI/KnightHoloSurface.h"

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
	/** Quest pins on the map; difficulty is picked on the briefing panel, so the table shows regions only. */
	constexpr bool bShowQuestPins = false;

	// Table shape as fractions of the widget: the near edge spans the width just above the ruler, the far edge is
	// inset on both sides (the vanishing point sits a little right of centre, like the hangar camera).
	constexpr double TableTop = .16, TableFarLeft = .12, TableFarRight = .104, TableRuler = 12.0;
	constexpr int32 TableGridX = 32, TableGridY = 20;
	constexpr float PinStem = 46.f;

	FColor ToColor(const FLinearColor& Color) { return Color.ToFColor(true); }

	/** Untextured triangle fan (or strip-like quad list) in local units. */
	void PaintPolygon(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const TArray<FVector2f>& Points, const TArray<FColor>& Colors)
	{
		if (Points.Num() < 3) return;
		TArray<FSlateVertex> Verts;
		TArray<SlateIndex> Indices;
		for (int32 Index = 0; Index < Points.Num(); ++Index)
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(), Points[Index], FVector2f::ZeroVector,
				Colors.IsValidIndex(Index) ? Colors[Index] : Colors.Last()));
		for (int32 Index = 1; Index + 1 < Points.Num(); ++Index) Indices.Append({ 0, (SlateIndex)Index, (SlateIndex)(Index + 1) });
		FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
	}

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

FVector2D UKnightStageMapWidget::FFloor::Project(const FVector2D& Flat) const
{
	const double U = Flat.X / Size.X, V = Flat.Y / Size.Y;
	const double W = G * U + H * V + 1.0;
	return FVector2D((A * U + B * V + C) / W, (D * U + E * V + F) / W);
}

FVector2D UKnightStageMapWidget::FFloor::Unproject(const FVector2D& Drawn) const
{
	// (A - G x) u + (B - H x) v = x - C, (D - G y) u + (E - H y) v = y - F
	const double M00 = A - G * Drawn.X, M01 = B - H * Drawn.X, M10 = D - G * Drawn.Y, M11 = E - H * Drawn.Y;
	const double Det = M00 * M11 - M01 * M10;
	if (FMath::IsNearlyZero(Det)) return Drawn;
	const double R0 = Drawn.X - C, R1 = Drawn.Y - F;
	return FVector2D((R0 * M11 - M01 * R1) / Det * Size.X, (M00 * R1 - R0 * M10) / Det * Size.Y);
}

double UKnightStageMapWidget::FFloor::Scale(const FVector2D& Flat) const
{
	const FVector2D Left = Project(FVector2D(0.0, Flat.Y)), Right = Project(FVector2D(Size.X, Flat.Y));
	const FVector2D NearLeft = Project(FVector2D(0.0, Size.Y)), NearRight = Project(Size);
	return (Right.X - Left.X) / FMath::Max(NearRight.X - NearLeft.X, 1.0);
}

UKnightStageMapWidget::FFloor UKnightStageMapWidget::MakeFloor(const FVector2D& LocalSize) const
{
	// Square-to-quad homography (unit square corners 0,0 1,0 1,1 0,1 -> far left, far right, near right, near left).
	FFloor Floor;
	Floor.Size = FVector2D(FMath::Max(LocalSize.X, 1.0), FMath::Max(LocalSize.Y, 1.0));
	const double W = Floor.Size.X, Bottom = Floor.Size.Y - TableRuler;
	const FVector2D P0(W * TableFarLeft, Floor.Size.Y * TableTop), P1(W * (1.0 - TableFarRight), Floor.Size.Y * TableTop), P2(W, Bottom), P3(0.0, Bottom);
	const double Sx = P0.X - P1.X + P2.X - P3.X, Sy = P0.Y - P1.Y + P2.Y - P3.Y;
	const double Dx1 = P1.X - P2.X, Dx2 = P3.X - P2.X, Dy1 = P1.Y - P2.Y, Dy2 = P3.Y - P2.Y;
	const double Den = Dx1 * Dy2 - Dx2 * Dy1;
	Floor.G = FMath::IsNearlyZero(Den) ? 0.0 : (Sx * Dy2 - Dx2 * Sy) / Den;
	Floor.H = FMath::IsNearlyZero(Den) ? 0.0 : (Dx1 * Sy - Sx * Dy1) / Den;
	Floor.A = P1.X - P0.X + Floor.G * P1.X; Floor.B = P3.X - P0.X + Floor.H * P3.X; Floor.C = P0.X;
	Floor.D = P1.Y - P0.Y + Floor.G * P1.Y; Floor.E = P3.Y - P0.Y + Floor.H * P3.Y; Floor.F = P0.Y;
	return Floor;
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
	const FFloor Floor = MakeFloor(LocalSize);
	const FVector2D Position = ToLocal(Marker->Location, View);
	if (!FSlateRect(FVector2D::ZeroVector, LocalSize).ContainsPoint(Position)) return false;
	// The painted edge reaches about 1.2x the radius on the table; the name pin stands above the centre.
	const double Reach = Marker->RegionRadius * View.PixelsPerDegree * 1.2;
	const FVector2D Drawn = Floor.Project(Position);
	FSlateRect Local(Drawn, Drawn);
	for (const FVector2D& Corner : { FVector2D(-Reach, -Reach), FVector2D(Reach, -Reach), FVector2D(Reach, Reach), FVector2D(-Reach, Reach) })
		Local = Local.Expand(FSlateRect(Floor.Project(Position + Corner), Floor.Project(Position + Corner)));
	Local = Local.Expand(FSlateRect(Drawn.X - 8.0, Local.Top - 50.0, Drawn.X + 200.0, Drawn.Y));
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
		PingAt = UiClock;
		PingStageId = StageId;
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
	// The ping, the rising beam and the table's scan band are painted here, not in the material, and the band never
	// stops, so the table repaints every frame while it is on screen.
	if (const TSharedPtr<SWidget> Slate = GetCachedWidget()) Slate->Invalidate(EInvalidateWidgetReason::Paint);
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
	if (!bShowQuestPins) return INDEX_NONE;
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
		const FVector2D Local = MakeFloor(LocalSize).Unproject(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
		SetHoveredQuest(FindQuestMarkerAt(Local, LocalSize));
		SetHovered(HoveredQuestIndex == INDEX_NONE ? FindMarkerAt(Local, LocalSize) : INDEX_NONE);
		return FReply::Unhandled();
	}

	const FVector2D Screen = InMouseEvent.GetScreenSpacePosition();
	// Work in flat map units so the table moves with the cursor at any depth and window size.
	const FFloor Floor = MakeFloor(LocalSize);
	const FVector2D Delta = Floor.Unproject(InGeometry.AbsoluteToLocal(Screen)) - Floor.Unproject(InGeometry.AbsoluteToLocal(DragLast));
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
		const FVector2D Local = MakeFloor(InGeometry.GetLocalSize()).Unproject(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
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
			PingAt = UiClock; // Clicking the open region again still answers with a ping.
			PingStageId = Markers[Index].StageId;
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
	const FFloor Floor = MakeFloor(LocalSize);
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	const FSlateRect Bounds(FVector2D::ZeroVector, LocalSize);
	if (bTransitionReveal && TransitionReveal <= 0.f) return LayerId;
	// The reveal sweeps across the table in map space, so its edge follows the perspective.
	const double RevealX = bTransitionReveal ? LocalSize.X * TransitionReveal : LocalSize.X;
	auto Drawn = [&](const FVector2D& Flat) { return FVector2f(Floor.Project(Flat)); };
	auto Lines = [&](const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, WithAlpha(Color, Opacity), true, Thickness);
	};
	/** A flat polyline laid on the table, subdivided so long edges bend with the projection. */
	auto FloorLines = [&](const TArray<FVector2D>& Flat, const FLinearColor& Color, float Thickness, int32 Steps = 1)
	{
		TArray<FVector2f> Points;
		for (int32 Index = 0; Index < Flat.Num(); ++Index)
		{
			if (Index == 0) { Points.Add(Drawn(Flat[0])); continue; }
			for (int32 Step = 1; Step <= Steps; ++Step) Points.Add(Drawn(FMath::Lerp(Flat[Index - 1], Flat[Index], double(Step) / Steps)));
		}
		Lines(Points, Color, Thickness);
	};

	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));

	// Navy glass under the dots, so the table reads as one surface over the busy hangar.
	const FVector2f Far0 = Drawn(FVector2D(0.0, 0.0)), Far1 = Drawn(FVector2D(RevealX, 0.0));
	const FVector2f Near1 = Drawn(FVector2D(RevealX, LocalSize.Y)), Near0 = Drawn(FVector2D(0.0, LocalSize.Y));
	{
		using namespace KnightHolo;
		const FColor FarFill = ToColor(Col(Glass, .58f * Opacity)), NearFill = ToColor(Col(Tint, .66f * Opacity));
		PaintPolygon(OutDrawElements, ++LayerId, AllottedGeometry, { Far0, Far1, Near1, Near0 }, { FarFill, FarFill, NearFill, NearFill });
	}

	// Map material on a subdivided grid: Slate interpolates texture coordinates per triangle without perspective, so
	// small cells keep the dots straight across the trapezoid.
	if (MapMID && FSlateApplication::IsInitialized())
	{
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(MapBrush);
		const FSlateRenderTransform& Render = AllottedGeometry.GetAccumulatedRenderTransform();
		const float PixelScale = AllottedGeometry.Scale;
		const FColor Tint = FLinearColor(1.f, 1.f, 1.f, Opacity).ToFColor(false);
		const double MaxU = RevealX / LocalSize.X;
		TArray<FSlateVertex> Verts;
		TArray<SlateIndex> Indices;
		Verts.Reserve((TableGridX + 1) * (TableGridY + 1));
		for (int32 Y = 0; Y <= TableGridY; ++Y)
			for (int32 X = 0; X <= TableGridX; ++X)
			{
				const double U = FMath::Min(double(X) / TableGridX, MaxU), V = double(Y) / TableGridY;
				FSlateVertex Vertex = FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, Drawn(FVector2D(U * LocalSize.X, V * LocalSize.Y)),
					FVector4f(U, V, 1.f, 1.f), FVector2f(U, V), Tint);
				Vertex.PixelSize[0] = (uint16)FMath::RoundToInt(LocalSize.X * PixelScale);
				Vertex.PixelSize[1] = (uint16)FMath::RoundToInt(LocalSize.Y * PixelScale);
				Verts.Add(Vertex);
			}
		for (int32 Y = 0; Y < TableGridY; ++Y)
			for (int32 X = 0; X < TableGridX; ++X)
			{
				const SlateIndex I0 = Y * (TableGridX + 1) + X, I1 = I0 + 1, I2 = I0 + TableGridX + 1, I3 = I2 + 1;
				Indices.Append({ I0, I1, I3, I0, I3, I2 });
			}
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, ++LayerId, Handle, Verts, Indices, nullptr, 0, 0);
	}

	// Screen scanlines over the table (every 3 units, like the panel glass) and a soft band that rolls from the far
	// edge to the near edge every few seconds. Both are cut to the drawn trapezoid; its sides are straight lines.
	{
		using namespace KnightHolo;
		auto EdgeX = [&](float Y, bool bRight)
		{
			const FVector2f A = bRight ? Far1 : Far0, B = bRight ? Near1 : Near0;
			return FMath::Lerp(A.X, B.X, FMath::Clamp((Y - A.Y) / FMath::Max(1.f, B.Y - A.Y), 0.f, 1.f));
		};
		const float Top = Far0.Y, Bottom = Near0.Y;
		TArray<FSlateVertex> Verts;
		TArray<SlateIndex> Indices;
		const FSlateRenderTransform& Render = AllottedGeometry.GetAccumulatedRenderTransform();
		auto Strip = [&](float Y0, float Y1, const FColor& Color0, const FColor& Color1)
		{
			const SlateIndex Base = (SlateIndex)Verts.Num();
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, FVector2f(EdgeX(Y0, false), Y0), FVector2f::ZeroVector, Color0));
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, FVector2f(EdgeX(Y0, true), Y0), FVector2f::ZeroVector, Color0));
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, FVector2f(EdgeX(Y1, true), Y1), FVector2f::ZeroVector, Color1));
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, FVector2f(EdgeX(Y1, false), Y1), FVector2f::ZeroVector, Color1));
			Indices.Append({ Base, (SlateIndex)(Base + 1), (SlateIndex)(Base + 2), Base, (SlateIndex)(Base + 2), (SlateIndex)(Base + 3) });
		};
		const FColor Scan = ToColor(Col(Ink, .035f * Opacity));
		for (float Y = Top + 1.f; Y < Bottom; Y += 3.f) Strip(Y, FMath::Min(Y + 1.f, Bottom), Scan, Scan);
		// Band: 90 units tall, 4.5 s from far to near, then a short pause before the next pass.
		const float Height = 90.f, Pass = FMath::Fmod(UiClock, 5.5f) / 4.5f;
		if (Pass < 1.f)
		{
			const float Mid = FMath::Lerp(Top - Height * .5f, Bottom + Height * .5f, Pass);
			const float Y0 = FMath::Max(Top, Mid - Height * .5f), Y1 = FMath::Min(Bottom, Mid + Height * .5f);
			auto At = [&](float Y) { return ToColor(Col(Accent, .07f * Opacity * (1.f - FMath::Abs(Y - Mid) / (Height * .5f)))); };
			if (Y0 < Mid && Mid < Y1) { Strip(Y0, Mid, At(Y0), At(Mid)); Strip(Mid, Y1, At(Mid), At(Y1)); }
			else if (Y0 < Y1) Strip(Y0, Y1, At(Y0), At(Y1));
		}
		if (Indices.Num()) FSlateDrawElement::MakeCustomVerts(OutDrawElements, ++LayerId, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
	}

	FSlateFontInfo Font;
	FLinearColor LabelColor = MapFrost;
	if (const UCommonTextStyle* const Style = LabelTextStyle ? LabelTextStyle->GetDefaultObject<UCommonTextStyle>() : nullptr)
	{
		Style->GetFont(Font);
		LabelColor = Style->Color;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	// Pin text matches the briefing panel's type rather than the old flat-map label style.
	if (Font.FontObject) Font = FKnightHoloSurface::MakeFont(TEXT("Regular"), 19, 60);
	const FSlateFontInfo SelectedFont = FKnightHoloSurface::MakeFont(TEXT("Bold"), 19, 60);
	const FSlateFontInfo StatusFont = FKnightHoloSurface::MakeFont(TEXT("Regular"), 13, 40);
	const FSlateFontInfo TagFont = FKnightHoloSurface::MakeFont(TEXT("Regular"), 11, 40);
	const FSlateBrush* const White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));

	// Marks, rings and the beam lie on (or rise from) the table; names stand upright on pins.
	++LayerId;
	for (int32 Index = 0; Index < Markers.Num(); ++Index)
	{
		const FKnightMapMarker& Marker = Markers[Index];
		const FVector2D Position = ToLocal(Marker.Location, View);
		if (!Bounds.ContainsPoint(Position) || Position.X > RevealX) continue;
		const bool bSelected = Marker.StageId == SelectedStageId;
		const bool bHovered = Index == HoveredIndex;
		const float RegionPixels = Marker.RegionRadius * View.PixelsPerDegree;
		const FVector2f Base = Drawn(Position);
		const float Depth = static_cast<float>(Floor.Scale(Position));

		// Diamond on the floor.
		const FLinearColor MarkColor = bSelected ? MapBlue : (Marker.bLocked ? LockedGrey : (bHovered ? MapWhite : MapFrost));
		constexpr double Mark = 6.0;
		FloorLines({ Position + FVector2D(0, -Mark), Position + FVector2D(Mark, 0), Position + FVector2D(0, Mark), Position + FVector2D(-Mark, 0), Position + FVector2D(0, -Mark) },
			MarkColor, 1.5f);

		// Radar ping: three rings run out across the floor from the region's edge and fade.
		if (Marker.StageId == PingStageId)
		{
			const float Since = UiClock - PingAt;
			for (int32 Wave = 0; Wave < 3; ++Wave)
			{
				const float T = (Since - Wave * .2f) / .95f;
				if (T <= 0.f || T >= 1.f) continue;
				const double Radius = RegionPixels * (1.0 + 2.0 * (1.0 - FMath::Square(1.0 - T)));
				TArray<FVector2D> Circle;
				for (int32 Step = 0; Step <= 56; ++Step)
				{
					const double Angle = 2.0 * PI * Step / 56;
					Circle.Add(Position + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
				}
				FloorLines(Circle, WithAlpha(MapBlue, .7f * FMath::Pow(1.f - T, 1.5f)), Wave == 0 ? 2.f : 1.5f);
			}
		}

		const float Weight = bSelected ? FMath::Max(SelectionWeights.FindRef(Marker.StageId), .001f) : 0.f;
		if (bSelected)
		{
			// Two rings on the floor around the region, then a light column from its centre.
			for (const double Ring : { 1.45, 1.75 })
			{
				TArray<FVector2D> Circle;
				for (int32 Step = 0; Step <= 48; ++Step)
				{
					const double Angle = 2.0 * PI * Step / 48;
					Circle.Add(Position + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RegionPixels * Ring);
				}
				FloorLines(Circle, MapBlue * FLinearColor(1, 1, 1, (Ring < 1.6 ? .34f : .18f) * Weight), 1.f);
			}
			const float Height = (PinStem + 110.f) * Weight;
			const FColor Core = ToColor(WithAlpha(MapBlue, .95f * Opacity)), Clear = ToColor(WithAlpha(MapBlue, 0.f));
			const FColor Glow = ToColor(WithAlpha(MapBlue, .3f * Opacity));
			for (const float Half : { 16.f * Depth, 2.f })
			{
				const FColor Bottom = Half > 2.f ? Glow : Core;
				PaintPolygon(OutDrawElements, ++LayerId, AllottedGeometry,
					{ Base + FVector2f(-Half, 0.f), Base + FVector2f(Half, 0.f), Base + FVector2f(Half * .6f, -Height), Base + FVector2f(-Half * .6f, -Height) },
					{ Bottom, Bottom, Clear, Clear });
			}
		}

		if (Marker.Label.IsEmpty() || !Font.FontObject) continue;
		// Pin: stem up from the mark, a short tick, then the name with one status line under it.
		const FText Status = Marker.bLocked ? (Marker.LockReason.IsEmpty() ? Marker.Availability : Marker.LockReason)
			: (!Marker.ClearHistory.IsEmpty() ? Marker.ClearHistory : Marker.Availability);
		const FText LockTag = NSLOCTEXT("KnightStageMap", "LockedTag", "잠김");
		const FSlateFontInfo& NameFont = bSelected ? SelectedFont : Font;
		const FVector2D NameSize = Measure->Measure(Marker.Label, NameFont);
		const FVector2D StatusSize = Status.IsEmpty() ? FVector2D::ZeroVector : Measure->Measure(Status, StatusFont);
		const FVector2D TagSize = Marker.bLocked ? Measure->Measure(LockTag, TagFont) + FVector2D(8.0, 2.0) : FVector2D::ZeroVector;
		const float BlockWidth = static_cast<float>(FMath::Max(NameSize.X + (Marker.bLocked ? TagSize.X + 6.0 : 0.0), StatusSize.X));
		// The name clears the drawn top of the region so the outline stays readable.
		const float RegionTop = Drawn(Position - FVector2D(0.0, RegionPixels * 1.2)).Y;
		const float NameMid = FMath::Max(FMath::Min(Base.Y - PinStem * FMath::Lerp(.8f, 1.f, Depth), RegionTop - 6.f - static_cast<float>(StatusSize.Y + NameSize.Y * .5)),
			static_cast<float>(NameSize.Y) * .5f + 2.f);
		// Text goes right of the stem unless that would leave the map.
		const bool bLeft = Base.X + 12.f + BlockWidth > LocalSize.X - 6.f;
		const float Side = bLeft ? -1.f : 1.f;
		const float TextX = bLeft ? Base.X - 12.f - BlockWidth : Base.X + 12.f;
		const FLinearColor StemColor = bSelected ? MapBlue : (Marker.bLocked ? FrostDim : MapFrost);
		Lines({ Base + FVector2f(0.f, -3.f), FVector2f(Base.X, NameMid), FVector2f(Base.X + Side * 7.f, NameMid) }, WithAlpha(StemColor, bSelected ? 1.f : .7f), 1.f);
		const FLinearColor TextColor = bSelected ? MapWhite : (Marker.bLocked ? FrostDim : (bHovered ? MapWhite : LabelColor));
		const FVector2f NamePos(TextX, NameMid - static_cast<float>(NameSize.Y) * .5f);
		FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(NameSize), FSlateLayoutTransform(NamePos + FVector2f(1.f, 1.f))),
			Marker.Label, NameFont, ESlateDrawEffect::None, FLinearColor(0.f, 0.01f, 0.03f, 0.85f * Opacity));
		FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(NameSize), FSlateLayoutTransform(NamePos)),
			Marker.Label, NameFont, ESlateDrawEffect::None, WithAlpha(TextColor, Opacity));
		if (Marker.bLocked)
		{
			const FVector2f TagPos(NamePos.X + static_cast<float>(NameSize.X) + 6.f, NameMid - static_cast<float>(TagSize.Y) * .5f);
			const FVector2f TagEnd = TagPos + FVector2f(TagSize);
			Lines({ TagPos, FVector2f(TagEnd.X, TagPos.Y), TagEnd, FVector2f(TagPos.X, TagEnd.Y), TagPos }, WithAlpha(FrostDim, .9f), 1.f);
			FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(TagSize - FVector2D(8.0, 2.0)),
				FSlateLayoutTransform(TagPos + FVector2f(4.f, 1.f))), LockTag, TagFont, ESlateDrawEffect::None, WithAlpha(FrostDim, Opacity));
		}
		if (!Status.IsEmpty())
		{
			// "출격 가능" breathes with the region; a clear record or the unlock condition stays still.
			const float Pulse = GetAvailablePulse(Index);
			const bool bReady = !Marker.bLocked && Status.EqualTo(Marker.Availability);
			const FLinearColor StateColor = bSelected ? MapBlue : Marker.bLocked ? FrostDim
				: bReady ? FMath::Lerp(MapFrost, MapBlue, FMath::Clamp((Pulse - .3f) / .45f, 0.f, 1.f)) : MapFrost;
			FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(StatusSize),
				FSlateLayoutTransform(FVector2f(TextX, NamePos.Y + static_cast<float>(NameSize.Y) + 1.f))), Status, StatusFont,
				ESlateDrawEffect::None, WithAlpha(StateColor, .86f * Opacity));
		}
	}

	if (bShowQuestPins)
	{
		const FSlateFontInfo PinFont = QuestFont(LabelTextStyle);
		for (int32 Index = 0; Index < QuestMarkers.Num(); ++Index)
		{
			const FKnightMapQuestMarker& Marker = QuestMarkers[Index];
			const FVector2D Position = ToLocal(Marker.Location, View);
			if (!Bounds.ContainsPoint(Position)) continue;
			const FVector2D PinSize = QuestPinSize(Marker.Label, PinFont);
			const FVector2D TopLeft = FVector2D(Drawn(Position)) - PinSize * 0.5;
			const bool bSelected = Marker.QuestId == SelectedQuestId;
			const FLinearColor Edge = bSelected ? MapBlue : (Marker.bLocked ? LockedGrey : (Index == HoveredQuestIndex ? MapWhite : MapFrost));
			FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(PinSize), FSlateLayoutTransform(FVector2f(TopLeft))),
				White, ESlateDrawEffect::None, WithAlpha(Edge, Opacity));
			const FVector2D TextSize = Measure->Measure(Marker.Label, PinFont);
			FSlateDrawElement::MakeText(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(TextSize),
				FSlateLayoutTransform(FVector2f(TopLeft + (PinSize - TextSize) * .5))), Marker.Label, PinFont, ESlateDrawEffect::None, WithAlpha(MapWhite, Opacity));
		}
	}

	PaintLockTooltip(AllottedGeometry, OutDrawElements, LayerId, Bounds, Opacity);

	// Table edge with corner ticks, and a ruler along the near edge.
	const FVector2D Size = LocalSize;
	FloorLines({ FVector2D(0, 0), FVector2D(Size.X, 0), Size, FVector2D(0, Size.Y), FVector2D(0, 0) }, WithAlpha(MapFrost, .3f), 1.f, 8);
	constexpr double Tick = 22.0;
	for (const FVector2D& Corner : { FVector2D(0, 0), FVector2D(Size.X, 0), Size, FVector2D(0, Size.Y) })
	{
		const FVector2D Inward(Corner.X < Size.X * .5 ? 1.0 : -1.0, Corner.Y < Size.Y * .5 ? 1.0 : -1.0);
		FloorLines({ Corner + FVector2D(Inward.X * Tick, 0), Corner, Corner + FVector2D(0, Inward.Y * Tick) }, WithAlpha(MapFrost, .9f), 2.f);
	}
	{
		const FVector2f NearLeft = Drawn(FVector2D(0, Size.Y)), NearRight = Drawn(Size);
		const int32 Count = FMath::Max(8, FMath::RoundToInt((NearRight.X - NearLeft.X) / 24.f));
		for (int32 Step = 0; Step <= Count; ++Step)
		{
			const float X = FMath::Lerp(NearLeft.X, NearRight.X, float(Step) / Count);
			const float Length = Step % 5 == 0 ? 8.f : 4.f;
			Lines({ FVector2f(X, NearLeft.Y + 2.f), FVector2f(X, NearLeft.Y + 2.f + Length) }, WithAlpha(MapFrost, Step % 5 == 0 ? .6f : .35f), 1.f);
		}
	}
	if (bTransitionReveal)
	{
		// Scan line across the table: a halo and a short tail, laid on the floor like everything else.
		const double X = RevealX;
		const float Glow = FMath::Max(2.f, TransitionGlow);
		const float Direction = bTransitionRetreating ? 1.f : -1.f;
		const FLinearColor Blue(FColor(102, 169, 211));
		auto Strip = [&](double Offset, double Width, float Alpha)
		{
			const double Left = X + Offset - Width * .5, Right = Left + Width;
			const FColor Color = ToColor(WithAlpha(Blue, Alpha * TransitionScan * Opacity));
			PaintPolygon(OutDrawElements, ++LayerId, AllottedGeometry,
				{ Drawn(FVector2D(Left, 0)), Drawn(FVector2D(Right, 0)), Drawn(FVector2D(Right, Size.Y)), Drawn(FVector2D(Left, Size.Y)) }, { Color });
		};
		for (int32 I = -24; I <= 24; ++I)
		{
			const float Offset = I * Glow / 8.f;
			const float Halo = .10f * FMath::Exp(-FMath::Square(Offset / Glow) * 2.f);
			const float Tail = Offset * Direction > 0.f ? .12f * FMath::Exp(-FMath::Abs(Offset) / Glow) : 0.f;
			Strip(Offset, Glow / 8.f, Halo + Tail);
		}
		Strip(0.0, TransitionWidth, .8f);
	}
	OutDrawElements.PopClip();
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
		Anchor = MakeFloor(AllottedGeometry.GetLocalSize()).Project(ToLocal(Pin.Location, View));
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
		const FFloor Floor = MakeFloor(AllottedGeometry.GetLocalSize());
		const FVector2D Flat = ToLocal(Markers[Index].Location, View);
		Anchor = Floor.Project(Flat);
		AnchorGap = Markers[Index].RegionRadius * View.PixelsPerDegree * Floor.Scale(Flat) * .6f + 10.f;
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
