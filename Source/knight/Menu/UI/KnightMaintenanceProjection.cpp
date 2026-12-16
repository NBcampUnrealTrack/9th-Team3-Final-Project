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
			Feather = 1.f / FMath::Max(Geometry.Scale, .25f);   // about one screen pixel in local units
			Center = Size * .5f;
			Opacity = Style.GetColorAndOpacityTint().A;
			const float Radius = FMath::Min(Size.X, Size.Y) * .44f;
			const float Open = 1.f - FMath::Pow(1.f - Reveal, 3.f);
			switch (Display->Mode)
			{
			case FDisplay::EMode::Locator: DrawLocator(); break;
			case FDisplay::EMode::Armory: DrawArmory(Geometry, Size); break;
			case FDisplay::EMode::ListEntry: DrawEntry(Size); break;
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
		// Every stroke and ring rim fades out over about a pixel on both sides, as the hologram lines do. A hard edge
		// steps into stairs along a curve, and along a straight line once the panel projection tilts it.
		void Trace(FVector2f Start, FVector2f End, float Thickness, FColor Color, float Alpha) const
		{
			const FVector2f Direction = (End - Start).GetSafeNormal();
			const FVector2f N(-Direction.Y, Direction.X);
			const float Half = FMath::Max(0.f, (Thickness - Feather) * .5f);   // core plus the two fades carry the full weight
			const SlateIndex Base = (SlateIndex)Vertices.Num();
			for (const FVector2f& P : { Start, End })
			{
				Vertex(P + N * (Half + Feather), Color, 0.f);
				Vertex(P + N * Half, Color, Alpha);
				Vertex(P - N * Half, Color, Alpha);
				Vertex(P - N * (Half + Feather), Color, 0.f);
			}
			for (SlateIndex Strip = 0; Strip < 3; ++Strip)
			{
				const SlateIndex P = Base + Strip, Q = P + 4;
				Indices.Append({ P, (SlateIndex)(P + 1), Q, (SlateIndex)(P + 1), (SlateIndex)(Q + 1), Q });
			}
		}
		void Band(float Inner, float Outer, float Start, float Span, FColor Color, float A, float B,
			float Tilt = 1.f, float Offset = 0.f) const
		{
			if (Span <= .05f) return;
			const int32 Segments = FMath::CeilToInt(Span / 2.5f);
			// A disc (no inner radius) has no inner rim to soften.
			const int32 First = Inner > 0.f ? 0 : 1;
			const float Radii[4] = { FMath::Max(0.f, Inner - Feather), Inner, Outer, Outer + Feather };
			const float Alphas[4] = { 0.f, A, B, 0.f };
			const int32 Rings = 4 - First;
			const SlateIndex Base = (SlateIndex)Vertices.Num();
			for (int32 Index = 0; Index <= Segments; ++Index)
			{
				const FVector2f D = Polar(Start + Span * Index / Segments) * FVector2f(1.f, Tilt);
				for (int32 Ring = First; Ring < 4; ++Ring)
					Vertex(D * Radii[Ring] + FVector2f(0.f, Offset), Color, Alphas[Ring]);
				if (!Index) continue;
				for (int32 Ring = 0; Ring + 1 < Rings; ++Ring)
				{
					const SlateIndex P = Base + (SlateIndex)((Index - 1) * Rings + Ring), Q = P + (SlateIndex)Rings;
					Indices.Append({ P, (SlateIndex)(P + 1), Q, (SlateIndex)(P + 1), (SlateIndex)(Q + 1), Q });
				}
			}
		}
		/** A thin horizontal bar with feathered top and bottom edges, fading from Start to End along X. */
		void Bar(float X0, float X1, float Y0, float Y1, FColor C, float Start, float End) const
		{
			const float Ys[4] = { Y0 - Feather, Y0, Y1, Y1 + Feather };
			const float Rim[4] = { 0.f, 1.f, 1.f, 0.f };
			const SlateIndex Base = (SlateIndex)Vertices.Num();
			for (int32 Row = 0; Row < 4; ++Row)
			{
				Vertex({ X0, Ys[Row] }, C, Start * Rim[Row]);
				Vertex({ X1, Ys[Row] }, C, End * Rim[Row]);
			}
			for (SlateIndex Row = 0; Row < 3; ++Row)
			{
				const SlateIndex P = Base + 2 * Row;
				Indices.Append({ P, (SlateIndex)(P + 1), (SlateIndex)(P + 3), P, (SlateIndex)(P + 3), (SlateIndex)(P + 2) });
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
			const float Radius = 40.f + 28.f * (1.f - Strength);
			Center = Display->Target;
			const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(ToPanel.Y, ToPanel.X));
			// Ring only, no leader: a long hairline across the 3D scene aliases and reads as broken.
			// Leave the joint itself open.
			Band(Radius - 6.f, Radius + 6.f, 0.f, 360.f, Glass, .35f, .06f);
			Band(Radius, Radius + 1.25f, 0.f, 360.f, Line, .82f, .7f);
			for (int32 I = 0; I < 3; ++I)
			{
				const float Start = Bearing + I * 120.f - 22.f + 60.f * (1.f - Strength);
				Band(Radius + 4.f, Radius + 7.f, Start, 44.f, Accent, .92f, .82f);
			}
		}

		// Gradient strip in local space. Like the circular gauge, the whole surface is one Slate batch.
		void Wash(float X0, float X1, float Y0, float Y1, FColor C, float Start, float End) const
		{
			Vertex({X0,Y0}, C, Start); Vertex({X0,Y1}, C, Start);
			Vertex({X1,Y0}, C, End);   Vertex({X1,Y1}, C, End);
			Quad();
		}

		/** A hairline that fades out over a pixel on both sides. Tilted with its row, a hard 1px edge steps into dashes. */
		void Hairline(float X0, float X1, float Y, FColor C, float Start, float End) const
		{
			const float Fade = Feather * 1.25f;
			for (const float Edge : { Y - Fade, Y + Fade })
			{
				Vertex({X0,Edge}, C, 0.f); Vertex({X0,Y}, C, Start);
				Vertex({X1,Edge}, C, 0.f); Vertex({X1,Y}, C, End);
				Quad();
			}
		}

		void DrawArmory(const FGeometry& Geometry, FVector2f Size) const
		{
			using namespace KnightHolo;
			Center = FVector2f::ZeroVector;
			const float W = Size.X, H = Size.Y;
			const FColor Shadow(3, 12, 21);
			// Shade the two reading areas independently. The open middle follows the live hangar.
			const bool bHangar = Display->bHangar;
			const bool bFlatEdges = !bHangar && !Display->bPanelEdges;
			for (bool bRight : {false, true})
			{
				const float Sign = bRight ? -1.f : 1.f;
				const float Edge = bRight ? W : 0.f;
				const float Width = W * (bHangar ? .267f : bRight ? .273f : .238f);
				const float Inner = Edge + Sign * Width;
				const float Alpha = bHangar ? .955f : .68f;
				Wash(Edge, Inner, 0.f, H, Shadow, bHangar ? 1.f : .85f, Alpha);
				const float Penumbra = W * (bHangar ? .132f : .105f);
				Wash(Inner, Inner + Sign * Penumbra * .42f, 0.f, H, Shadow, Alpha, Alpha * .46f);
				Wash(Inner + Sign * Penumbra * .42f, Inner + Sign * Penumbra, 0.f, H, Shadow, Alpha * .46f, 0.f);
				// Fine registration marks along the inside edges, kept clear of the scrolling rows. Crafting's tilted
				// glass draws its own edges, and a flat rule beside it would show the two disagreeing.
				const float X = Inner + Sign * 5.f;
				const float Y = H * .035f + 137.f;
				const float Bottom = H * .885f;
				if (bFlatEdges)
				{
					Trace({X,Y}, {X,Bottom}, 1.f, Line, .22f);
					for (float Mark : {Y, Bottom})
					{
						Trace({X - Sign*6.f,Mark}, {X + Sign*6.f,Mark}, 1.f, Accent, .82f);
						Trace({X,Mark-5.f}, {X,Mark+5.f}, 1.f, Accent, .82f);
					}
				}
				// A shallow, tapered pool of light under the heading.
				if (bFlatEdges) Wash(Edge, Inner, H*.968f, H*.968f+1.f, Line, .1f, .46f);
				Center = {Edge + Sign * W * .10f, Y - 58.f};
				Band(0.f, Width * .73f, 0.f, 360.f, FColor(22,119,166), .14f, 0.f, .54f);
				Center = FVector2f::ZeroVector;
			}
			// A small faceted credit mark shares the right header baseline with the localized balance (not on Crafting,
			// whose balance is a plain hologram readout).
			const UWidget* Balance = Display->Credit.Get();
			if (!bFlatEdges || !Balance || !Balance->IsVisible()) return;
			const FGeometry& Text = Balance->GetCachedGeometry();
			if (Text.GetLocalSize().IsNearlyZero()) return;
			Center = FVector2f(Geometry.AbsoluteToLocal(Text.LocalToAbsolute(FVector2f(0.f, Text.GetLocalSize().Y * .5f))));
			if (Center.X < W * .74f || Center.Y > H * .2f) return;
			Center.X -= 24.f;
			const FColor Metal(246, 207, 134);
			for (int32 Side = 0; Side < 6; ++Side)
			{
				const float A = -90.f + Side * 60.f;
				Trace(Polar(A)*13.f, Polar(A + 60.f)*13.f, 1.6f, Metal, .94f);
			}
			Trace({-5.f,0.f},{0.f,-7.f},2.f,Metal,.9f);
			Trace({0.f,-7.f},{5.f,0.f},2.f,Metal,.9f);
			Trace({5.f,0.f},{0.f,7.f},2.f,Metal,.9f);
			Trace({0.f,7.f},{-5.f,0.f},2.f,Metal,.9f);
		}

		void DrawEntry(FVector2f Size) const
		{
			using namespace KnightHolo;
			Center = FVector2f::ZeroVector;
			const float W = Size.X, H = Size.Y;
			const UCommonButtonBase* Button = Display->Button.Get();
			const bool bSelected = Button && Button->GetSelected();
			const float Light = bSelected ? 1.f : .46f * Focus;
			Wash(0.f, W, 0.f, H, FColor(79, 173, 212), .06f + .38f * Light, .018f + .06f * Light);
			Hairline(0.f, W, H - 1.5f, Line, .46f, .14f);
			const float X = 43.f;
			const float R = FMath::Min(H * .455f, 37.f);
			Center = {X, H * .5f};
			Band(0.f, R, 0.f, 360.f, Tint, .96f, .18f);
			// A pair of open chamfers holds the item silhouette, without a second button frame.
			for (float Sign : {1.f, -1.f})
			{
				const FVector2f Corner(R * .88f * Sign, -R * .88f * Sign);
				Trace(Corner - FVector2f(10.f,0.f)*Sign, Corner + FVector2f(0.f,10.f)*Sign, 1.5f, Accent, .32f + .53f*Light);
			}
			Center = FVector2f::ZeroVector;
			if (Light > .01f)
			{
				const float Length = W * (.21f + .79f * Focus);
				Bar(0.f, Length, 0.f, 1.f, Accent, Light, 0.f);
				Bar(0.f, Length, H-1.f, H, Accent, Light, 0.f);
			}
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
			const float Pulse = .5f + .5f * FMath::Sin(Time * UE_PI * .5f);
			const float Light = bLoaded ? .76f + .16f * Pulse + .08f * Open : .3f;
			// A soft blue backlight and two opposing arcs. Leave the hilt and tip out
			// of the engraved sectors; the illustration is always painted on top.
			Band(0.f, 1.8f * R, 0.f, 360.f, FColor(23, 111, 164), .44f * Light, 0.f);
			Band(0.f, .93f * R, 0.f, 360.f, FColor(69, 172, 211), .36f * Light, 0.f);
			Band(.52f * R, .92f * R, 0.f, 360.f, Accent, 0.f, .046f * Light);
			Band(.92f * R, .92f * R + 1.f, 0.f, 360.f, Line, .29f, .29f);
			for (const float Axis : { 0.f, 180.f })
			{
				const float Start = Axis - 32.f;
				Band(R, R + 1.5f, Start, 66.f, Line, .72f, .52f);
				Scale(R + 6.f, 31, Start, 66.f, Light * .61f);
				const float Edge = Axis + 24.f - Open * 48.f;
				Band(R - 3.f, R, Edge, 8.f, Accent, .95f * Light, .88f * Light);
				Band(R - 36.f, R - 3.f, Edge, 8.f, Accent, 0.f, .24f * Light);
				// Two thin closing leaves when a new blade is projected.
				Band(R * .87f, R * .87f + 1.f, Edge, 60.f, Ink, .7f * (1.f - Open), 0.f);
				Band(R * .91f, R * .94f, Start, 66.f * Open, Line, .06f, .11f);
			}
			if (!bLoaded)
			{
				// A vacant fixture, not a default weapon or a fictitious quote.
				const float Reach = R * (.35f + .015f * Pulse);
				for (int32 I = 0; I < 4; ++I)
				{
					const FVector2f A = Polar(90.f * I) * Reach;
					const FVector2f B = Polar(90.f * (I + 1)) * Reach;
					Trace(A, B, 1.25f, Line, .72f);
					Trace(A * .88f, B * .88f, 1.f, Line, .35f);
					Trace(A * .09f, A * .32f, 2.f, Accent, .72f);
				}
				return;
			}
			// Scatter a few drifting sparks from the light at the foot of the blade.
			// They reset only after fading, and use no shared gameplay random stream.
			for (int32 I = 0; I < 34; ++I)
			{
				const float Phase = FMath::Frac(Time * (1.f + I % 3) / 12.f + I * .618034f);
				const float Fade = FMath::Sin(UE_PI * Phase) * Light;
				const float X = (.42f + .44f * Phase) * FMath::Sin(2.4f * I + Phase);
				const FVector2f P = FVector2f(X, .85f - Phase * (1.28f + (I % 5) * .08f)) * R;
				Trace(P, P + FVector2f(0.f, 2.f + I % 5), 1.f + (I % 2), I % 3 ? Accent : Ink, Fade * .58f);
			}
			Band(0.f, .74f * R, 0.f, 360.f, Accent, .43f * Light, 0.f, .16f, .88f * R);
			Band(0.f, .65f * R, 0.f, 360.f, Ink, .55f * Light, 0.f, .027f, .88f * R);
			// The lower arc uses the unrounded quote, with a moving highlight confined
			// to the filled portion. Selection motion does not change the indicated odds.
			if (Display->Chance >= 0.f)
			{
				constexpr float Sweep = 68.f;
				const float Fill = Sweep * Display->Chance;
				const float Inner = R * 1.015f;
				const float End = 90.f + .5f * Sweep;
				Band(Inner, Inner + 4.f, End - Sweep, Sweep, Line, .33f, .33f);
				Band(Inner, Inner + 4.f, End - Fill, Fill, Accent, .82f, .98f);
				Band(Inner - 22.f, Inner, End - Fill, Fill, Accent, 0.f, .22f);
				const float Head = FMath::Min(6.f, Fill);
				Band(Inner, Inner + 4.f, End - Head - (Fill - Head) * Open, Head, Ink, .96f, 1.f);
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
		mutable float Feather = 1.f;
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
void UKnightMaintenanceProjection::SetArmory(bool bHangar, UWidget* Credit, bool bPanelEdges)
{
	Display->Mode = FDisplay::EMode::Armory;
	Display->bHangar = bHangar;
	Display->bPanelEdges = bPanelEdges;
	Display->Credit = Credit;
}
void UKnightMaintenanceProjection::SetListEntry(UCommonButtonBase* Button)
{
	Display->Mode = FDisplay::EMode::ListEntry;
	Display->Button = Button;
}
void UKnightMaintenanceProjection::SetCarrier()
{
	Display->Mode = FDisplay::EMode::Carrier;
}
TSharedRef<SWidget> UKnightMaintenanceProjection::RebuildWidget()
{
	return SNew(SKnightProjection, Display);
}
