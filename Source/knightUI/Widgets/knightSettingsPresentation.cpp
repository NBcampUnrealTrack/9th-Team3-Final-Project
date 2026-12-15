#include "Widgets/knightSettingsPresentation.h"
#include "Brushes/SlateNoResource.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

UknightSettingsButtonStyle::UknightSettingsButtonStyle()
{
	NormalBase=NormalHovered=NormalPressed=SelectedBase=SelectedHovered=SelectedPressed=Disabled=FSlateNoResource();
	ButtonPadding=FMargin(); CustomPadding=FMargin(); MinWidth=MinHeight=0;
}

namespace KnightSettingsArt
{
	using namespace KnightHolo;
	using ELayer = UknightSettingsArt::ELayer;
	using FDisplay = UknightSettingsArt::FDisplay;
	using FPoint = FVector2f;

	struct FPlot
	{
		FSlateWindowElementList& Out;
		const FGeometry& Geometry;
		int32 Layer;
		FLinearColor InkTint;
		FPoint Size;

		void Stroke(TArray<FPoint> Points, const FColor& Color, float Alpha, float Weight = 1.f) const
		{
			if (Alpha <= 0.f) return;
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), MoveTemp(Points),
				ESlateDrawEffect::None, Col(Color, Alpha) * InkTint, true, Weight);
		}

		void Wash(float Top, float Height, const FColor& Color, float L, float M, float R) const
		{
			TArray<FSlateGradientStop> Stops;
			Stops.Emplace(FPoint::ZeroVector, Col(Color, L) * InkTint);
			Stops.Emplace(FPoint(.55f * Size.X, 0.f), Col(Color, M) * InkTint);
			Stops.Emplace(FPoint(Size.X, 0.f), Col(Color, R) * InkTint);
			FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(FPoint(Size.X, Height),
				FSlateLayoutTransform(FPoint(0.f, Top))), MoveTemp(Stops), Orient_Vertical);
		}

		void Arc(FPoint Center, float Radius, float From, float To, float Alpha, float Weight = 1.f, float Aspect = 1.f) const
		{
			TArray<FPoint> Points;
			const int32 Steps = FMath::Clamp(FMath::CeilToInt((To - From) * Radius / 7.f), 12, 112);
			Points.Reserve(Steps + 1);
			for (int32 I = 0; I <= Steps; ++I)
			{
				const float A = FMath::Lerp(From, To, float(I) / Steps);
				Points.Add(Center + FPoint(FMath::Cos(A) * Aspect, FMath::Sin(A)) * Radius);
			}
			Stroke(MoveTemp(Points), Accent, Alpha, Weight);
		}

		void ScrollEdge() const
		{
			const float H = FMath::Min(UknightSettingsArt::ScrollFadeHeight, Size.Y);
			const FColor Shade(5, 17, 28);
			TArray<FSlateGradientStop> Stops;
			Stops.Emplace(FPoint::ZeroVector, Col(Shade, 0.f) * InkTint);
			Stops.Emplace(FPoint(0.f, H * .46f), Col(Shade, .55f) * InkTint);
			Stops.Emplace(FPoint(0.f, H), Col(Shade, 1.f) * InkTint);
			FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(FPoint(Size.X, H),
				FSlateLayoutTransform(FPoint(0.f, Size.Y - H))), MoveTemp(Stops), Orient_Horizontal);
		}

		void Field(bool bCalibration) const
		{
			const float W = Size.X, H = Size.Y;
			if (bCalibration)
			{
				// Leave the scene visible behind the instrument and shade just the controls.
				const FColor Shade(3, 13, 21);
				TArray<FSlateGradientStop> Stops;
				Stops.Emplace(FPoint::ZeroVector, Col(Shade, .54f) * InkTint);
				Stops.Emplace(FPoint(W * .64f, 0.f), Col(Shade, .42f) * InkTint);
				Stops.Emplace(FPoint(W * .76f, 0.f), Col(Shade, 0.f) * InkTint);
				FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Stops), Orient_Vertical);
				return;
			}
			Wash(0.f, H, Tint, .18f, .55f, .05f);
			// A perspective horizon beyond the right-hand projector, never a box around the whole menu.
			const FPoint Center(W * .82f, H * .44f);
			for (float R : {.34f, .46f, .47f, .63f})
				Arc(Center, R * H, 0.f, 2.f * UE_PI, .055f);
			for (int32 I = -22; I <= 10; ++I)
			{
				const float Shift = I * H * .082f;
				Stroke({{Center.X + Shift * .25f, H * .53f}, {Center.X + Shift * 1.45f, H}}, Line, .055f);
			}
			for (int32 I = 1; I < 16; ++I)
			{
				const float Y = H * (.53f + .002f * I * I);
				Stroke({{0.f,Y},{W,Y}}, Line, .04f);
			}
			// Trace paths terminate in narrow lights at the edge of the field.
			for (int32 I = 0; I < 9; ++I)
			{
				const float X = W * .68f + I * 14.f;
				const float Y = H * .21f + I * 36.f;
				Stroke({{X + 270.f, -10.f}, {X, Y}, {X, Y + 300.f}, {W + 20.f, H * .94f}}, Line, .10f);
				Stroke({{X, Y + 35.f}, {X, Y + 68.f}}, Accent, .26f);
			}
		}

		void Icon(const FDisplay& D) const
		{
			// The same four silhouettes appear in the navigation strip and on the instruments.
			const float A = D.bSelected ? 1.f : .78f;
			const FColor C = D.bSelected ? Accent : Reason;
			const FPoint O = Size * .5f;
			auto Trace = [&](TArray<FPoint> Points)
			{
				for (auto& P : Points) P += O;
				Stroke(MoveTemp(Points), C, A, 1.7f);
			};
			switch (D.Category)
			{
			case 0:
				Trace({{-13,8},{-13,-7},{-10,-10},{13,-10},{13,8},{-13,8}});
				Trace({{-8,12},{8,12}}); Trace({{0,8},{0,12}});
				Trace({{-9,4},{-4,-2},{-1,1},{4,-5},{9,2}});
				break;
			case 1:
				Trace({{-15,7},{-12,-6},{-8,-9},{8,-9},{12,-6},{15,7},{13,10},{10,10},{6,5},{-6,5},{-10,10},{-13,10},{-15,7}});
				Trace({{-10,-2},{-3,-2}}); Trace({{-6.5f,-5.5f},{-6.5f,1.5f}});
				Arc(O + FPoint(5,0), 1.f, 0.f, 2.f * UE_PI, A, 1.7f);
				Arc(O + FPoint(9,-4), 1.f, 0.f, 2.f * UE_PI, A, 1.7f);
				break;
			case 2:
				for (int32 I = -3; I <= 3; ++I)
				{
					static constexpr float Height[] = {3, 7, 13, 6, 10, 5, 2};
					Trace({{I*4.f, -Height[I+3]}, {I*4.f, Height[I+3]}});
				}
				break;
			default:
				Arc(O, 7.f, 0.f, 2.f * UE_PI, A, 1.6f);
				for (int32 I = 0; I < 8; ++I)
				{
					const float T = UE_PI * I * .25f;
					const FPoint Dir(FMath::Sin(T), FMath::Cos(T));
					Trace({ Dir * 10.f, Dir * 14.f });
				}
			}
		}

		void Selection(const FDisplay& D) const
		{
			if (!D.bSelected) return;
			const float W = Size.X, H = Size.Y;
			const float X = D.Reveal * (W - 16.f) + 8.f;
			Wash(2.f, H - 4.f, Line, .31f, .12f, .04f);
			Stroke({{1, H-4.f},{1,4}}, Accent, .24f, 6.f);
			Stroke({{2, H-3.f},{2,3}}, Accent, .92f, 2.f);
			Stroke({{2, 2},{X, 2}}, Accent, .38f);
			Stroke({{2, H-2.f},{X, H-2.f}}, Accent, .22f);
			Stroke({{X-8.f, H-2.f},{X, H-2.f},{X+6.f, H-8.f}}, Accent, .86f, 1.5f);
			Stroke({{X-6.f, 4.f},{X-6.f, H-4.f}}, Ink, .4f * (1.f - D.Reveal), 2.f);
		}

		void Globe(FPoint O, float R, float Time) const
		{
			Arc(O, R, 0.f, 2.f * UE_PI, .9f, 1.7f);
			for (int32 I = 0; I < 12; ++I)
			{
				const float T = I * UE_PI / 6.f + Time * .12f;
				Arc(O, R, -UE_PI*.5f, UE_PI*.5f, FMath::Sin(T)>0 ? .63f : .14f, 1.f, FMath::Cos(T));
			}
			for (int32 I = -4; I <= 4; ++I)
			{
				const float Y = R * FMath::Sin(I * UE_PI * .1f);
				const float X = R * FMath::Cos(I * UE_PI * .1f);
				Stroke({O + FPoint(-X,Y),O + FPoint(X,Y)}, Accent, I ? .38f : .84f);
			}
			// Tilted orbital paths with a travelling signal.
			auto Orbit = [&](float T) { return O + FPoint(1.55f * FMath::Cos(T), .34f * FMath::Sin(T) - .48f * FMath::Cos(T)) * R; };
			TArray<FPoint> Ring;
			for (int32 I = 0; I <= 96; ++I) Ring.Add(Orbit(I * UE_PI / 48.f));
			Stroke(MoveTemp(Ring), Ink, .61f);
			const FPoint Dot = Orbit(Time * .63f);
			Arc(Dot, 5.f, 0.f, 2.f*UE_PI, .22f, 6.f);
			Arc(Dot, 2.f, 0.f, 2.f*UE_PI, 1.f, 4.f);
		}

		void Landscape(FPoint O, float W, const FDisplay& D) const
		{
			// Two overlapping wireframe ridges preview the projection, with the denser grid nearer the lens.
			const float P = D.Seconds * .075f;
			auto Vertex = [&](float U, float V)
			{
				const float X = (U - .5f) * 2.f;
				const float Crest = FMath::Exp(-FMath::Square((X - .25f + .17f * V) * 4.f)) * (1.2f - .8f * V)
					+ .69f * FMath::Exp(-FMath::Square((X + .42f + .2f * V) * 4.5f));
				const float Ridge = Crest * (.83f + .13f * FMath::Cos(27.f * U + V * 4.f + P) + .09f * FMath::Cos(50.f * U + V * 13.f));
				return O + FPoint(W * X * (.34f + .12f * V), W * (.02f + V*.15f - Ridge * .22f * (1.f - V * V)));
			};
			for (int32 J = 0; J < 19; ++J)
			{
				TArray<FPoint> Path;
				for (int32 I = 0; I <= 64; ++I) Path.Add(Vertex(I / 64.f, J / 18.f));
				Stroke(MoveTemp(Path), Accent, J == 0 ? .95f : .46f, J == 0 ? 1.8f : 1.f);
			}
			for (int32 I = 0; I <= 32; ++I)
			{
				TArray<FPoint> Path;
				for (int32 J = 0; J <= 18; ++J) Path.Add(Vertex(I / 32.f, J / 18.f));
				Stroke(MoveTemp(Path), Line, .42f);
			}
		}

		void Instrument(const FDisplay& D) const
		{
			const float W = Size.X, H = Size.Y, R = FMath::Min(W * .235f, H * .37f);
			const FPoint O(W * .5f, H * .5f);
			const float Phase = D.Seconds * .16f;
			// A graduated dial, register marks and optical sight shared across the four categories.
			Arc(O, R * 1.18f, 0.f, 2.f * UE_PI, .19f);
			Arc(O, R * 1.23f, Phase, Phase + .85f, .56f, 2.f);
			Arc(O, R * 1.23f, Phase + UE_PI, Phase + UE_PI + .85f, .56f, 2.f);
			for (int32 I = 0; I < 48; ++I)
			{
				const float T = UE_PI * I / 24.f;
				const FPoint Dir(FMath::Cos(T), FMath::Sin(T));
				Stroke({O + Dir * R * 1.18f, O + Dir * R * (I % 4 ? 1.21f : 1.26f)}, Line, .42f);
			}
			for (float X : {0.f, W})
			{
				const float S = X == 0.f ? 1.f : -1.f;
				Stroke({{X + S * 18.f, 8.f}, {X, 8.f}, {X, 26.f}}, Accent, .64f);
				Stroke({{X + S * 18.f, H-8.f}, {X,H-8.f}, {X,H-26.f}}, Accent, .64f);
			}
			const float ScanY = 9.f + (H - 18.f) * D.Reveal;
			Stroke({{0.f,ScanY},{W,ScanY}}, Accent, .45f * (1.f - D.Reveal), 2.f);
			if (D.bLanguage) { Globe(O, R*.8f, D.Seconds); return; }
			if (D.Category == 0) { Landscape(O, W, D); return; }
			if (D.Category == 2)
			{
				for (int32 I = -34; I <= 34; ++I)
				{
					const float X = W * I / 74.f;
					const float A = (.6f + .4f * FMath::Sin(I * .57f + D.Seconds * 2.f)) * (.72f + .28f * FMath::Cos(I * 1.31f - D.Seconds));
					const float Amp = 2.f + R * D.Level * A * (1.f - FMath::Square(I / 35.f));
					Stroke({O+FPoint(X,-Amp),O+FPoint(X,Amp)}, Accent, .87f, 2.5f);
				}
				return;
			}
			if (D.Category == 1)
			{
				// Thumbstick dead centre, orbit and response radius.
				const FPoint Knob = O + FPoint(FMath::Cos(Phase*4.f), FMath::Sin(Phase*4.f)) * (R * .56f * D.Level);
				for (int32 I = 1; I <= 4; ++I)
					Arc(O, R * .225f * I, 0.f, 2.f * UE_PI, .45f);
				Stroke({O-FPoint(R*1.7f,0.f),O+FPoint(R*1.7f,0.f)}, Accent, .48f);
				Stroke({O-FPoint(0.f,R),O+FPoint(0.f,R)}, Accent, .48f);
				Arc(Knob, 8.f, 0.f, 2.f*UE_PI, .29f, 12.f);
				Arc(Knob, 5.f, 0.f, 2.f*UE_PI, 1.f, 3.f);
				return;
			}
			// Neutral calibration steps; never recolour the scene behind the controls.
			for (int32 I = 0; I < 15; ++I)
			{
				const float X = W * (I - 7) / 18.f;
				const uint8 V = uint8(I * 255 / 14);
				Stroke({O+FPoint(X,-R*.34f),O+FPoint(X,R*.34f)}, FColor(V,V,V), 1.f, W / 20.f);
			}
		}
	};

	class SKnightSettingsArt : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKnightSettingsArt) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const TSharedPtr<FDisplay>& InDisplay)
		{
			Display = InDisplay;
			SetCanTick(false);
		}
		virtual FVector2D ComputeDesiredSize(float) const override
		{
			if (Display->Layer == ELayer::Icon) return FVector2D(36.f, 34.f);
			if (Display->Layer == ELayer::Instrument) return FVector2D(0.f, 280.f);
			return FVector2D::ZeroVector;
		}
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			const FPlot Plot{Out, Geometry, Layer, Style.GetColorAndOpacityTint(), Geometry.GetLocalSize()};
			if (Plot.Size.X <= 0.f || Plot.Size.Y <= 0.f) return Layer;
			switch (Display->Layer)
			{
			case ELayer::Field: Plot.Field(Display->Category == 3); break;
			case ELayer::ScrollEdge: Plot.ScrollEdge(); break;
			case ELayer::Icon: Plot.Icon(*Display); break;
			case ELayer::Instrument: Plot.Instrument(*Display); break;
			case ELayer::Selection: Plot.Selection(*Display); break;
			}
			return Layer + 1;
		}
	private:
		TSharedPtr<FDisplay> Display;
	};
}

UknightSettingsArt* UknightSettingsArt::Make(UObject* Outer, ELayer Layer, int32 Category)
{
	auto* Art = NewObject<UknightSettingsArt>(Outer);
	Art->SetVisibility(ESlateVisibility::HitTestInvisible);
	Art->Display->Layer = Layer;
	Art->Display->Category = Category;
	return Art;
}

void UknightSettingsArt::SetSelected(bool bSelected)
{
	if (Display->bSelected == bSelected) return;
	Display->bSelected = bSelected;
	if (auto Slate = GetCachedWidget()) Slate->Invalidate(EInvalidateWidgetReason::Paint);
}

void UknightSettingsArt::Show(int32 Category, bool bLanguage, float Level, float Reveal, float Seconds)
{
	Display->Category = Category;
	Display->bLanguage = bLanguage;
	Display->Level = Level;
	Display->Reveal = Reveal;
	Display->Seconds = Seconds;
	if (auto Slate = GetCachedWidget()) Slate->Invalidate(EInvalidateWidgetReason::Paint);
}

TSharedRef<SWidget> UknightSettingsArt::RebuildWidget()
{
	return SNew(KnightSettingsArt::SKnightSettingsArt, Display);
}
