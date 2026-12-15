#include "Menu/UI/KnightMaintenanceProjection.h"

#include "CommonButtonBase.h"
#include "Components/Image.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/SLeafWidget.h"

namespace
{
	// Draw the gradients, engraved scale and illuminated segments as one batch. All dimensions are
	// relative to the allotted aperture, so DPI scaling never stretches a circle into an oval.
	class SKnightProjection final : public SLeafWidget
	{
		using FDisplay = UKnightMaintenanceProjection::FDisplay;
	public:
		SLATE_BEGIN_ARGS(SKnightProjection) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedPtr<FDisplay>& State)
		{
			Display = State;
			ForceVolatile(true);
			SetCanTick(true);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual void Tick(const FGeometry&, double Now, float DeltaTime) override
		{
			const UCommonButtonBase* Button = Display->Button.Get();
			const UImage* Image = Display->Weapon.Get();
			const UObject* Texture = Image ? Image->GetBrush().GetResourceObject() : nullptr;
			const bool bHot = Button && !Button->GetLocked() && (Button->GetSelected() || Button->IsHovered()
				|| Button->HasAnyUserFocus() || Button->HasFocusedDescendants());
			if (Now - LastTick > .65 || Texture != PreviousTexture.Get() || (bHot && !bActive))
				Reveal = 0.f;
			LastTick = Now;
			PreviousTexture = Texture;
			bActive = bHot;
			const float Step = FMath::Min(DeltaTime, .08f);
			Time = FMath::Fmod(Time + Step, 360.f);
			Reveal = FMath::Min(1.f, Reveal + Step * 2.2f);
			Focus = FMath::FInterpTo(Focus, bHot ? 1.f : 0.f, Step, 12.f);
		}

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			if (Size.X < 8.f || Size.Y < 8.f) return Layer;
			Vertices.Reset();
			Indices.Reset();
			ToWindow = Geometry.GetAccumulatedRenderTransform();
			Center = Size * .5f;
			Opacity = Style.GetColorAndOpacityTint().A;
			const float Radius = FMath::Min(Size.X, Size.Y) * .44f;
			const float Open = 1.f - FMath::Pow(1.f - Reveal, 3.f);
			switch (Display->Mode)
			{
			case FDisplay::EMode::Locator: DrawLocator(); break;
			case FDisplay::EMode::Turntable: DrawTurntable(Radius, Open); break;
			case FDisplay::EMode::Forge: DrawForge(Radius, Open); break;
			case FDisplay::EMode::Carrier: DrawCarrier(Radius, Open); break;
			case FDisplay::EMode::Socket: DrawSocket(Radius, Open); break;
			}
			// Empty resource selects Slate’s solid-white texture. The vertex colors carry the projection.
			FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Vertices, Indices, nullptr, 0, 0);
			return Layer;
		}

	private:
		void Vertex(FVector2f Position, FColor Color, float Alpha) const
		{
			Color.A = static_cast<uint8>(255.f * FMath::Clamp(Alpha * Opacity, 0.f, 1.f));
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Center + Position,
				FVector2f(.5f, .5f), FVector2f(1.f, 1.f), Color));
		}
		void Quad() const
		{
			const SlateIndex A = Vertices.Num() - 4, B = A + 1, C = A + 2, D = A + 3;
			Indices.Append({ A, B, D, A, D, C });
		}
		static FVector2f Polar(float Degrees)
		{
			float Sine, Cosine;
			FMath::SinCos(&Sine, &Cosine, FMath::DegreesToRadians(Degrees));
			return FVector2f(Cosine, Sine);
		}
		void Trace(FVector2f Start, FVector2f End, float Thickness, FColor Color, float Alpha) const
		{
			const FVector2f Direction = (End - Start).GetSafeNormal();
			const FVector2f N = FVector2f(-Direction.Y, Direction.X) * (.5f * Thickness);
			Vertex(Start - N, Color, Alpha); Vertex(Start + N, Color, Alpha);
			Vertex(End - N, Color, Alpha); Vertex(End + N, Color, Alpha);
			Quad();
		}
		void Band(float Inner, float Outer, float Start, float Span, FColor Color, float A, float B,
			float Tilt = 1.f, float Offset = 0.f) const
		{
			if (Span <= .05f) return;
			const int32 Segments = FMath::CeilToInt(Span / 2.5f);
			for (int32 Index = 0; Index <= Segments; ++Index)
			{
				const FVector2f D = Polar(Start + Span * Index / Segments) * FVector2f(1.f, Tilt);
				Vertex(D * Inner + FVector2f(0.f, Offset), Color, A);
				Vertex(D * Outer + FVector2f(0.f, Offset), Color, B);
				if (Index) Quad();
			}
		}
		void Scale(float R, int32 Count, float Start, float Sweep, float Alpha) const
		{
			for (int32 I = 0; I < Count; ++I)
			{
				const FVector2f D = Polar(Start + Sweep * I / Count);
				const bool bMajor = I % 5 == 0;
				Trace(D * R, D * (R + (bMajor ? 9.f : 4.f)), bMajor ? 1.5f : 1.f, KnightHolo::Accent, bMajor ? Alpha : Alpha * .48f);
			}
		}

		void DrawLocator() const
		{
			using namespace KnightHolo;
			const FVector2f ToPanel = Display->Readout - Display->Target;
			const float Strength = Display->Strength;
			const float Radius = 22.f + 25.f * (1.f - Strength);
			Center = Display->Target;
			const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(ToPanel.Y, ToPanel.X));
			const FVector2f From = Polar(Bearing) * Radius;
			// A fine optical leader links the rig to the readout. Leave the joint itself open.
			Band(Radius - 4.f, Radius + 4.f, 0.f, 360.f, Glass, .35f, .06f);
			Band(Radius, Radius + 1.f, 0.f, 360.f, Line, .82f, .7f);
			for (int32 I = 0; I < 3; ++I)
			{
				const float Start = Bearing + I * 120.f - 22.f + 60.f * (1.f - Strength);
				Band(Radius + 3.f, Radius + 5.f, Start, 44.f, Accent, .92f, .82f);
			}
			const FVector2f End = ToPanel - FVector2f(44.f, 0.f);
			Trace(From, End, 3.f, Glass, .52f);
			Trace(From, End, 1.25f, Accent, .8f);
			Trace(End, ToPanel, 1.5f, Accent, .9f);
			Trace(ToPanel - FVector2f(5.f, 0.f), ToPanel, 5.f, Accent, 1.f);
			const FVector2f Beam = FMath::Lerp(From, End, 1.f - Strength);
			Trace(Beam, Beam + Polar(Bearing) * 12.f, 2.f, Ink, .85f);
		}

		void DrawTurntable(float R, float Open) const
		{
			using namespace KnightHolo;
			// The inner scale is coupled to the drag yaw, the outside index stays fixed.
			const float Index = Display->Rotation + 32.f * (1.f - Open);
			Band(0.f, R * 1.11f, 0.f, 360.f, FColor(44, 147, 205), .34f, 0.f);
			Band(R * .72f, R * .85f, 0.f, 360.f, Line, 0.f, .085f);
			Band(R * .85f, R * .85f + 1.f, 0.f, 360.f, Line, .38f, .38f);
			for (float Start : { -37.f, 143.f })
			{
				Band(R, R + 1.4f, Start, 74.f * Open, Accent, .68f, .52f);
				Scale(R - 13.f, 25, Start + Index, 74.f, .68f);
				Band(R + 4.f, R + 7.f, Start + 32.f, 10.f, Accent, .96f, .7f);
				Band(R - 20.f, R, Start + 32.f, 10.f, Accent, 0.f, .22f);
			}
			for (float Side : { -1.f, 1.f })
			{
				const float Reach = Side * FMath::Min(Center.X - 10.f, R * 1.2f);
				Trace({Side * (R + 10.f), 0.f}, {Reach, 0.f}, 1.f, Line, .65f);
				for (int32 K = -3; K <= 3; ++K)
				{
					const float H = K * 15.f;
					Trace({Reach, H}, {Reach - Side * (K ? 5.f : 9.f), H}, 1.f, Line, .62f);
				}
			}
			const float Foot = R * .97f;
			Band(0.f, R * .78f, 0.f, 360.f, Accent, .36f, 0.f, .14f, Foot);
			Band(R * .66f, R * .67f, 0.f, 360.f, Accent, .52f, .48f, .14f, Foot);
			Band(R * .66f, R * .68f, Index + Time * 28.f, 52.f, Accent, .96f, .82f, .14f, Foot);
		}

		void DrawForge(float R, float Open) const
		{
			using namespace KnightHolo;
			const bool bLoaded = PreviousTexture.IsValid();
			const float Spin = Time * 6.f + 16.f * (1.f - Open);
			const float Pulse = .5f + .5f * FMath::Sin(Time * 2.f);
			Band(0.f, R * 1.6f, 0.f, 360.f, FColor(27, 144, 208), bLoaded ? .26f : .1f, 0.f);
			Band(R * .58f, R * .91f, 0.f, 360.f, Line, 0.f, .12f);
			Band(R * .91f, R * .91f + 1.f, 0.f, 360.f, Accent, .34f, .34f);
			Band(R, R + 1.f, 0.f, 360.f, Line, .64f, .64f);
			Scale(R + 5.f, 120, 0.f, 360.f, .62f * Open);
			for (int32 I = 0; I < 4; ++I)
			{
				const float Axis = 90.f * I + Spin;
				Band(R - 7.f, R - 4.f, Axis, 26.f * Open, Accent, .8f, .6f);
				Band(R - 24.f, R - 7.f, Axis, 26.f * Open, Accent, 0.f, .12f);
				Band(R + 18.f, R + 19.5f, 90.f * I - Spin, 48.f * Open, Line, .48f, .48f);
			}
			// The lower instrument arc is proportional to the live upgrade quote, never the rounded label.
			if (Display->Chance >= 0.f)
			{
				const float Sweep = 132.f * Display->Chance;
				Band(R - 16.f, R - 12.f, 24.f, 132.f, Line, .25f, .25f);
				Band(R - 16.f, R - 12.f, 156.f - Sweep, Sweep, Accent, .84f, .94f);
				Band(R - 30.f, R - 16.f, 156.f - Sweep, Sweep, Accent, 0.f, .17f);
			}
			for (const float Side : { -1.f, 1.f })
			{
				const float Span = FMath::Max(0.f, Center.X - R - 46.f) * Open;
				const float Origin = Side * (R + 21.f);
				Trace({Origin, 0.f}, {Origin + Side * Span, 0.f}, 1.f, Line, .55f);
				for (int32 I = 0; I < 3; ++I)
				{
					const float X = Origin + Side * (7.f + I * 8.f);
					Trace({X, -5.f}, {X + Side * 5.f, 5.f}, 2.f, Accent, .78f - I * .21f);
				}
			}
			if (bLoaded)
			{
				const float Y = R * .92f;
				Band(0.f, R * .76f, 0.f, 360.f, Accent, .27f + Pulse * .09f, 0.f, .12f, Y);
				Band(R * .63f, R * .64f, 0.f, 360.f, Accent, .58f, .64f, .12f, Y);
			}
		}

		void DrawCarrier(float R, float Open) const
		{
			using namespace KnightHolo;
			Band(0.f, R * 1.45f, 0.f, 360.f, FColor(16, 126, 198), .32f, 0.f);
			for (const float Start : { 32.f, 212.f })
			{
				Band(R - 20.f, R, Start, 116.f * Open, Accent, 0.f, .10f);
				Band(R, R + 1.f, Start, 116.f * Open, Line, .7f, .7f);
				Scale(R + 4.f, 45, Start, 116.f, .48f * Open);
				const float T = Start + 45.f + 24.f * FMath::Sin(Time * .55f);
				Band(R - 5.f, R - 2.f, T, 26.f, Accent, .62f, .62f);
			}
			Band(R * 1.34f, R * 1.35f, 0.f, 360.f, Line, .55f, .4f, .12f, R * .7f);
			Band(0.f, R * 1.35f, 0.f, 360.f, Accent, .16f, 0.f, .12f, R * .7f);
		}

		void DrawSocket(float R, float Open) const
		{
			using namespace KnightHolo;
			const auto* Button = Display->Button.Get();
			const bool bLocked = !Button || Button->GetLocked();
			const FColor Light = bLocked ? Reason : Accent;
			const float Energy = bLocked ? .52f : .78f + Focus * .22f;
			const float Spin = Time * (Display->SlotIndex % 2 ? -6.f : 6.f);
			Band(0.f, R, 0.f, 360.f, Glass, .95f, .7f);
			Band(.52f * R, R, 0.f, 360.f, Light, 0.f, .12f + Focus * .19f);
			Scale(R, 60, 0.f, 360.f, .52f);
			for (int32 I = 0; I < 3; ++I)
			{
				const float Start = Spin + I * 120.f + Display->SlotIndex * 30.f;
				Band(R - 4.f, R - 2.f, Start, 104.f, Light, Energy, Energy);
				Band(R - 11.f, R - 7.f, Start + 60.f, 32.f * Open, Light, Energy * .85f, Energy);
			}
			if (Display->bHasArt && !bLocked) return;
			const float W = R * .185f;
			if (bLocked)
			{
				// Draw a lock inside the instrument, independently of the localized status underneath it.
				Band(W * .59f, W * .76f, 180.f, 180.f, Reason, .96f, .96f, 1.f, -W * .56f);
				Trace({-W, -.56f*W}, {W, -.56f*W}, 2.f, Reason, .86f);
				Trace({-W, .97f*W}, {W, .97f*W}, 2.f, Reason, .86f);
				for (float X : {-W, W}) Trace({X, -.56f*W}, {X, .97f*W}, 2.f, Reason, .86f);
				Trace({0.f, -.1f*W}, {0.f, .48f*W}, 3.f, Reason, .96f);
			}
			else
			{
				Trace({-W, 0.f}, {W, 0.f}, 2.f, Accent, Energy);
				Trace({0.f, -W}, {0.f, W}, 2.f, Accent, Energy);
			}
		}

		TSharedPtr<FDisplay> Display;
		TWeakObjectPtr<const UObject> PreviousTexture;
		double LastTick = -1.;
		float Time = 0.f, Reveal = 0.f, Focus = 0.f;
		bool bActive = false;
		mutable FVector2f Center;
		mutable float Opacity = 1.f;
		mutable FSlateRenderTransform ToWindow;
		mutable TArray<FSlateVertex> Vertices;
		mutable TArray<SlateIndex> Indices;
	};
}

UKnightMaintenanceProjection::UKnightMaintenanceProjection() : Display(MakeShared<FDisplay>())
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
}
void UKnightMaintenanceProjection::ObserveWeapon(UImage* Image)
{
	Display->Weapon = Image;
}
void UKnightMaintenanceProjection::SetChance(double Value)
{
	Display->Chance = static_cast<float>(FMath::Clamp(Value, -1.0, 1.0));
}
void UKnightMaintenanceProjection::ObserveSocket(UCommonButtonBase* Button, bool bHasArt, int32 SlotIndex)
{
	Display->Mode = FDisplay::EMode::Socket;
	Display->Button = Button;
	Display->bHasArt = bHasArt;
	Display->SlotIndex = SlotIndex;
}
void UKnightMaintenanceProjection::Locate(FVector2f CenterPoint, FVector2f Readout, float Alpha)
{
	Display->Mode = FDisplay::EMode::Locator;
	Display->Target = CenterPoint;
	Display->Readout = Readout;
	Display->Strength = Alpha;
}
void UKnightMaintenanceProjection::SetTurntable(float Rotation)
{
	Display->Mode = FDisplay::EMode::Turntable;
	Display->Rotation = Rotation;
}
void UKnightMaintenanceProjection::SetCarrier()
{
	Display->Mode = FDisplay::EMode::Carrier;
}
TSharedRef<SWidget> UKnightMaintenanceProjection::RebuildWidget()
{
	return SNew(SKnightProjection, Display);
}
