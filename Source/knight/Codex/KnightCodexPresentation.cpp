#include "Codex/KnightCodexPresentation.h"

#include "Components/ButtonSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SLeafWidget.h"

namespace KnightCodexPresentation
{
	FLinearColor Color(const TCHAR* Hex, float Alpha)
	{
		FLinearColor Result(FColor::FromHex(Hex));
		Result.A = Alpha;
		return Result;
	}

	void TextStyle(UTextBlock* Text, int32 Size, bool bStrong, bool bMuted)
	{
		if (!Text) return;
		UFont* Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
		FSlateFontInfo Info(Font, Size, bStrong ? TEXT("SemiBold") : TEXT("Regular"));
		Text->SetFont(Info);
		Text->SetColorAndOpacity(Color(bMuted ? TEXT("91A6B5") : TEXT("E6EEF4")));
		Text->SetShadowOffset(FVector2D::ZeroVector);
		Text->SetAutoWrapText(true);
		Text->SetJustification(ETextJustify::Left);
		Text->SetLineHeightPercentage(1.22f);
		Text->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

namespace
{
	using namespace KnightCodexPresentation;
	void Line(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		std::initializer_list<FVector2D> Points, FLinearColor Ink, float Thickness = 1.f)
	{
		TArray<FVector2D> Path(Points);
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Path, ESlateDrawEffect::None, Ink, true, Thickness);
	}
	class SCodexSymbol : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SCodexSymbol) {} SLATE_END_ARGS()
		void Construct(const FArguments&, UKnightCodexSymbolWidget* InOwner) { Owner = InOwner; SetCanTick(false); }
		virtual FVector2D ComputeDesiredSize(float) const override { return Owner.IsValid() ? Owner->SymbolSize : FVector2D(40.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			if (!Owner.IsValid()) return Layer;
			const FLinearColor Ink = Owner->Ink * Style.GetColorAndOpacityTint();
			const FVector2D Size = G.GetLocalSize();
			if (Owner->Symbol == EKnightCodexSymbol::Accent)
			{
				Line(Out,Layer,G,{{2,Size.Y*.83f},{Size.X-2,Size.Y*.17f}},Ink,2.f);
				return Layer;
			}
			if (Owner->Symbol == EKnightCodexSymbol::Frame)
			{
				const float X = Size.X - 1.f, Y = Size.Y - 1.f, C = 15.f;
				Line(Out, Layer, G, {{0,C},{0,0},{C*3,0}}, Ink, 1.f);
				Line(Out, Layer, G, {{X-C*3,0},{X-C,0},{X,C},{X,C*3}}, Ink, 1.f);
				Line(Out, Layer, G, {{X,Y-C*3},{X,Y-C},{X-C,Y},{X-C*3,Y}}, Ink, 1.f);
				Line(Out, Layer, G, {{C*3,Y},{0,Y},{0,Y-C*3}}, Ink, 1.f);
				FLinearColor Edge = Ink; Edge.A *= .34f;
				Line(Out, Layer, G, {{C*3,0},{X-C*3,0}}, Edge);
				Line(Out, Layer, G, {{0,C*3},{0,Y-C*3}}, Edge);
				Line(Out, Layer, G, {{X,C*3},{X,Y-C*3}}, Edge);
				Line(Out, Layer, G, {{C*3,Y},{X-C*3,Y}}, Edge);
				if (Owner->bGrid)
				{
					FLinearColor Grid = Ink; Grid.A *= .10f;
					for (float PX = 34.f; PX < X-20.f; PX += 78.f)
						for (float PY = 34.f; PY < Y-20.f; PY += 78.f)
						{
							Line(Out, Layer, G, {{PX-2,PY},{PX+2,PY}}, Grid);
							Line(Out, Layer, G, {{PX,PY-2},{PX,PY+2}}, Grid);
						}
				}
				return Layer;
			}
			return Layer;
		}
	private:
		TWeakObjectPtr<UKnightCodexSymbolWidget> Owner;
	};

	class SCodexArchiveButton : public SButton
	{
	public:
		void Construct(const SButton::FArguments& Args, UKnightCodexArchiveButton* InOwner)
		{
			Owner = InOwner; SButton::Construct(Args); SetCanTick(false);
		}
		void RevealSelection()
		{
			Reveal = 0.f;
			SetCanTick(true);
		}
		virtual void Tick(const FGeometry& Geometry, double Time, float Dt) override
		{
			SButton::Tick(Geometry, Time, Dt);
			Reveal = FMath::Min(1.f, Reveal + Dt * 4.5f);
			Invalidate(EInvalidateWidgetReason::Paint);
			if (Reveal >= 1.f) SetCanTick(false);
		}
		// This control paints focus on its existing outer edge; suppress only its
		// default Slate focus brush, keeping keyboard/controller focus functional.
		virtual const FSlateBrush* GetFocusBrush() const override { return nullptr; }
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Clip,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& PaintStyle, bool ParentEnabled) const override
		{
			const bool Enabled = ParentEnabled && IsEnabled();
			const float Selected = Owner.IsValid() && Owner->IsRecordSelected() ? 1.f : 0.f;
			const float Hover = Enabled && IsHovered() ? 1.f : 0.f;
			const FVector2D S = G.GetLocalSize();
			const float X = S.X - 1.f, Y = S.Y - 1.f, C = 9.f;
			const bool Tab=Owner.IsValid() && Owner->bCategoryTile;
			const bool TextOnly=Owner.IsValid() && Owner->bTextOnly;
			const FLinearColor Tint=PaintStyle.GetColorAndOpacityTint();
			FWidgetStyle ContentStyle=PaintStyle;
			const bool bFocused = HasAnyUserFocus().IsSet();
			ContentStyle.BlendColorAndOpacityTint(Selected || Hover || bFocused ? FLinearColor::White : FLinearColor(.60f,.69f,.76f,1.f));
			const float Open = 1.f - FMath::Pow(1.f - Reveal, 3.f);
			if (Selected || Hover || bFocused)
			{
				const float Strength = IsPressed() ? .54f : Selected ? .32f : bFocused ? .22f : .14f;
				const FLinearColor Blue = Color(TEXT("3685AB"), Strength) * Tint;
				TArray<FSlateGradientStop> Stops;
				Stops.Emplace(FVector2f(0.f,0.f), Tab ? FLinearColor::Transparent : Blue);
				Stops.Emplace(FVector2f(X*.5f,0.f), Blue);
				Stops.Emplace(FVector2f(X,0.f), FLinearColor::Transparent);
				FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(), MoveTemp(Stops), Orient_Vertical);
			}
			if(Tab || TextOnly)
			{
				if(Selected && Tab)
				{
					const float Half = X*(.06f+.34f*Open);
					Line(Out,Layer+1,G,{{X*.5f-Half,Y-1},{X*.5f+Half,Y-1}},Color(TEXT("6BE1FF"))*Tint,2.5f);
				}
				if (bFocused)
				{
					for (const float Side : {-1.f,1.f})
					{
						const float A = X*.5f + Side*(X*.5f - 6.f);
						Line(Out,Layer+1,G,{{A-Side*7,Y*.3f},{A,Y*.3f},{A,Y*.7f},{A-Side*7,Y*.7f}},Color(TEXT("A1EAFF"))*Tint,1.5f);
					}
				}
				else if(Hover)
					Line(Out,Layer+1,G,{{16,Y-7},{X-16,Y-7}},Color(TEXT("709DB6"),.65f)*Tint,1.f);
				return SButton::OnPaint(Args,G,Clip,Out,Layer+2,ContentStyle,ParentEnabled);
			}
			if (bFocused)
				Line(Out, Layer+3, G, {{1,1},{X,1},{X,Y-C},{X-C,Y},{1,Y},{1,1}}, Color(TEXT("B6F0FF"))*Tint, 1.5f);
			else Line(Out,Layer+3,G,{{0,Y},{X,Y}},Color(TEXT("476D82"),Hover?.65f:.30f)*Tint);
			if (Selected > .01f)
			{
				const float Half = Y * (.09f + .36f * Open);
				Line(Out, Layer+3, G, {{3,Y*.5f-Half},{3,Y*.5f+Half}}, Color(TEXT("7ADFFF"))*Tint, 3.f);
			}
			return SButton::OnPaint(Args, G, Clip, Out, Layer+4, ContentStyle, ParentEnabled);
		}
	private:
		TWeakObjectPtr<UKnightCodexArchiveButton> Owner;
		float Reveal = 1.f;
	};
}

void UKnightCodexSymbolWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren); SymbolSlate.Reset();
}
TSharedRef<SWidget> UKnightCodexSymbolWidget::RebuildWidget()
{
	SymbolSlate = SNew(SCodexSymbol, this); return SymbolSlate.ToSharedRef();
}
UKnightCodexArchiveButton::UKnightCodexArchiveButton(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	FButtonStyle Style;
	Style.SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource()).SetDisabled(FSlateNoResource());
	Style.SetNormalPadding(FMargin()).SetPressedPadding(FMargin());
	SetStyle(Style); InitIsFocusable(true);
}
void UKnightCodexArchiveButton::SetRecordState(bool bSelected, bool bLocked)
{
	if (MyButton && bSelected && !bRecordSelected)
		StaticCastSharedPtr<SCodexArchiveButton>(MyButton)->RevealSelection();
	bRecordSelected = bSelected; bRecordLocked = bLocked;
	if (MyButton) MyButton->Invalidate(EInvalidateWidgetReason::Paint);
}
TSharedRef<SWidget> UKnightCodexArchiveButton::RebuildWidget()
{
	MyButton = SNew(SCodexArchiveButton, this)
		.OnClicked(BIND_UOBJECT_DELEGATE(FOnClicked, SlateHandleClicked))
		.OnPressed(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandlePressed))
		.OnReleased(BIND_UOBJECT_DELEGATE(FSimpleDelegate, SlateHandleReleased))
		.OnHovered_UObject(this, &ThisClass::SlateHandleHovered)
		.OnUnhovered_UObject(this, &ThisClass::SlateHandleUnhovered)
		.OnReceivedFocus_UObject(this, &ThisClass::SlateHandleOnReceivedFocus)
		.OnLostFocus_UObject(this, &ThisClass::SlateHandleOnLostFocus)
		.ButtonStyle(&GetStyle()).ClickMethod(GetClickMethod()).TouchMethod(GetTouchMethod())
		.PressMethod(GetPressMethod()).IsFocusable(GetIsFocusable());
	if (GetChildrenCount() > 0) CastChecked<UButtonSlot>(GetContentSlot())->BuildSlot(MyButton.ToSharedRef());
	return MyButton.ToSharedRef();
}
