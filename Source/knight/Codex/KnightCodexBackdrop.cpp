#include "Codex/KnightCodexPresentation.h"

#include "Engine/Texture2D.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

namespace
{
	// Reuse the operation map's terrain mask independently of its camera and selected region.
	class SKnightCodexBackdrop final : public SLeafWidget
	{
		static constexpr int32 Rows = 36, Columns = 48;

	public:
		SLATE_BEGIN_ARGS(SKnightCodexBackdrop) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, UKnightCodexBackdrop* InOwner)
		{
			Owner = InOwner;
			BuildHemisphere();
			SetCanTick(false);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			if (!Owner.IsValid()) return Layer;
			const int32 Page = Owner->GetPage();
			const FVector2f Size = G.GetLocalSize();
			const FLinearColor Tint = Style.GetColorAndOpacityTint();
			const FSlateBrush& Artwork = Owner->GetArtwork();
			using KnightCodexPresentation::Color;
			auto Wash = [&](std::initializer_list<FSlateGradientStop> Stops, EOrientation Axis)
			{
				FSlateDrawElement::MakeGradient(Out, ++Layer, G.ToPaintGeometry(),
					TArray<FSlateGradientStop>(Stops), Axis);
			};
			const FLinearColor Base = Color(TEXT("04101A")) * Tint;
			if (Page == 1 && Artwork.GetResourceObject())
			{
				// Keep the eyes in the open right third. Preserve the painting's aspect, even on ultrawide.
				const float Height = FMath::Min(Size.Y, Size.X * .53f);
				const FVector2f Extent(Height * (1672.f / 941.f), Height);
				const FVector2f Origin(Size.X * .82f - Extent.X * .69f, Size.Y * .115f);
				FSlateDrawElement::MakeBox(Out, ++Layer, G.ToPaintGeometry(Extent, FSlateLayoutTransform(Origin)),
					&Artwork, ESlateDrawEffect::None, Tint);
				Wash({{FVector2f(0,0), Base}, {FVector2f(Size.X*.60f,0), Base},
					{FVector2f(Size.X*.79f,0), Color(TEXT("061421"), .05f)*Tint}}, Orient_Vertical);
				Wash({{FVector2f(0,Size.Y*.12f), Base}, {FVector2f(0,Size.Y*.27f), Color(TEXT("061421"),0)*Tint},
					{FVector2f(0,Size.Y*.64f), Color(TEXT("061421"),0)*Tint}, {FVector2f(0,Size.Y*.94f), Base}}, Orient_Horizontal);
			}
			else
			{
				Wash({{FVector2f(0,0), Base}, {FVector2f(Size.X*(Page == 0 ? .8f : .45f),0),
					Color(Page == 0 ? TEXT("102D42") : TEXT("0C2234"))*Tint}, {FVector2f(Size.X,0), Base}}, Orient_Vertical);
			}
			if (Page == 0)
			{
				const FVector2f O(Size.X * .808f, Size.Y * .485f);
				const float R = FMath::Min(Size.X * .124f, Size.Y * .235f);
				// The source stores land in R, coastline in G and terrain detail in B.
				// Tint the coast and relief directly so the archive needs no animated map material.
				const FPaintGeometry Disk = G.ToPaintGeometry(FVector2f(2.f*R, 2.f*R),
					FSlateLayoutTransform(O-FVector2f(R,R)), FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(-24.f))));
				if (Artwork.GetResourceObject())
					FSlateDrawElement::MakeBox(Out, ++Layer, Disk, &Artwork, ESlateDrawEffect::NoPixelSnapping,
						FLinearColor(.027f, .44f, .24f, .77f)*Tint);
				// A thin sunlit limb, a clear central reading area and a shaded night side.
				FSlateDrawElement::MakeGradient(Out, ++Layer, Disk, {
					{FVector2f(0,0), Color(TEXT("89E8FF"), .64f)*Tint},
					{FVector2f(0,R*.23f), Color(TEXT("329DCB"), .29f)*Tint},
					{FVector2f(0,R), Color(TEXT("195883"), .14f)*Tint},
					{FVector2f(0,R*1.85f), Color(TEXT("061221"), .68f)*Tint},
					{FVector2f(0,R*2.f), Color(TEXT("268AB9"), .36f)*Tint}},
					Orient_Horizontal, ESlateDrawEffect::NoPixelSnapping, FVector4f(R, R, R, R));
				{
					auto Grid = [&](int32 Start, int32 Step, int32 Count)
					{
						TArray<FVector2f> Points;
						Points.Reserve(Count + 1);
						for (int32 I = 0; I <= Count; ++I)
							Points.Add(O + Sphere[Start + Step*I] * R);
						FSlateDrawElement::MakeLines(Out, Layer+1, G.ToPaintGeometry(), MoveTemp(Points),
							ESlateDrawEffect::None, Color(TEXT("67D0FF"), .23f)*Tint, true, 1.f);
					};
					for (int32 X = 4; X < Columns; X += 4) Grid(X, Columns+1, Rows);
					for (int32 Y = 3; Y < Rows; Y += 3) Grid(Y*(Columns+1), 1, Columns);
					auto Orbit = [&](float Radius, float Aspect, float From, float Span, float Alpha, float Width)
					{
						TArray<FVector2f> Points;
						const int32 Steps = FMath::Max(6, FMath::CeilToInt(Span * 27.f));
						Points.Reserve(Steps + 1);
						for (int32 I = 0; I <= Steps; ++I)
						{
							const float A = From + I * Span / Steps;
							Points.Add(O + FVector2f(FMath::Cos(A), FMath::Sin(A)*Aspect).GetRotated(-24.f) * (R*Radius));
						}
						FSlateDrawElement::MakeLines(Out, Layer+1, G.ToPaintGeometry(), MoveTemp(Points),
							ESlateDrawEffect::None, Color(TEXT("82DFFF"), Alpha)*Tint, true, Width);
					};
					Orbit(1.f, 1.f, 0.f, 2.f*UE_PI, .42f, 1.5f);
					Orbit(1.025f, 1.f, 0.f, 2.f*UE_PI, .15f, 1.f);
					Orbit(1.18f, 1.f, 0.f, 2.f*UE_PI, .15f, 1.f);
					Orbit(1.47f, .25f, -.80f, UE_PI+1.60f, .60f, 1.f);
					Orbit(1.52f, .25f, -.80f, UE_PI+1.60f, .18f, 1.f);
					for (int32 I = 0; I < 4; ++I)
					{
						const float From = I * UE_PI * .5f;
						Orbit(1.18f, 1.f, From, .16f, .82f, 2.f);
						Orbit(1.18f, 1.f, From + .18f, .035f, .65f, 2.f);
					}
					++Layer;
				}
			}
			return Layer;
		}

	private:
		void BuildHemisphere()
		{
			// Latitude and longitude curves share the same pole angle as the map.
			Sphere.Reserve((Rows+1)*(Columns+1));
			for (int32 Y = 0; Y <= Rows; ++Y)
			{
				const float Lat = UE_PI * (float(Y)/Rows - .5f);
				for (int32 X = 0; X <= Columns; ++X)
				{
					const float Lon = UE_PI * (float(X)/Columns - .5f);
					const FVector2f P(FMath::Sin(Lon)*FMath::Cos(Lat), FMath::Sin(Lat));
					Sphere.Add(P.GetRotated(-24.f));
				}
			}
		}

		TWeakObjectPtr<UKnightCodexBackdrop> Owner;
		TArray<FVector2f> Sphere;
	};
}

void UKnightCodexBackdrop::SetPage(int32 InPage)
{
	if (Page == InPage) return;
	Page = InPage;
	if (Page == 0 && !Atlas.GetResourceObject())
	{
		Atlas.DrawAs = ESlateBrushDrawType::RoundedBox;
		Atlas.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Atlas.SetUVRegion(FBox2f(FVector2f(.32f, .14f), FVector2f(.68f, .86f)));
		Atlas.SetResourceObject(LoadObject<UTexture2D>(nullptr,
			TEXT("/Game/Knight/UI/Menu/Textures/T_UI_GlobeLand.T_UI_GlobeLand")));
	}
	if (Page == 1 && !Frame.GetResourceObject())
	{
		Frame.SetResourceObject(LoadObject<UTexture2D>(nullptr, TEXT("/Game/Knight/UI/Menu/SaveSelect/Textures/T_SaveSelect_Robot.T_SaveSelect_Robot")));
	}
	if (const TSharedPtr<SWidget> Surface = GetCachedWidget()) Surface->Invalidate(EInvalidateWidgetReason::Paint);
}

TSharedRef<SWidget> UKnightCodexBackdrop::RebuildWidget()
{
	return SNew(SKnightCodexBackdrop, this);
}
