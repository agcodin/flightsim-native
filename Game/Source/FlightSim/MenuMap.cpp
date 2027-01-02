#include "MenuMap.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

void SMenuMap::Construct(const FArguments& InArgs)
{
	PickedGate = InArgs._PickedGate;
	PickedRunway = InArgs._PickedRunway;
	OnGate = InArgs._OnGate;
	OnRunway = InArgs._OnRunway;
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SMenuMap::SetAirport(const FAirport* Airport, const TArray<FPavement>& Pavements)
{
	Strips.Reset();
	Lines.Reset();
	Gates.Reset();
	Hover.Reset();
	Zoom = 1.0;
	Bounds = FBox2D(ForceInit);
	if (!Airport)
	{
		return;
	}
	auto Local = [&](double Lat, double Lon) { return Geo::ToLocal(Airport->Lat, Airport->Lon, Lat, Lon); };
	for (const FRunway& R : Airport->Runways)
	{
		FStrip S{ Local(R.Ends[0].Lat, R.Ends[0].Lon), Local(R.Ends[1].Lat, R.Ends[1].Lon), { R.Ends[0].Ident, R.Ends[1].Ident }, FMath::Max(R.WidthM, 20.0) };
		Bounds += S.A;
		Bounds += S.B;
		Strips.Add(MoveTemp(S));
	}
	Centre = Bounds.GetCenter();
	const FBox2D Near = Bounds.ExpandBy(600.0);
	for (const FPavement& P : Pavements)
	{
		const bool bTerminal = P.Kind == FPavement::EKind::Building && P.Use == FPavement::EUse::Terminal;
		if ((P.Kind != FPavement::EKind::Taxiway && !bTerminal) || P.LonLat.Num() < 2)
		{
			continue;
		}
		FLine L;
		L.bBuilding = bTerminal;
		for (const FVector2D& Q : P.LonLat)
		{
			// Points closer than a pixel or so add nothing at this size.
			const FVector2D M = Local(Q.Y, Q.X);
			if (L.Points.IsEmpty() || FVector2D::Distance(L.Points.Last(), M) > 6.0 || &Q == &P.LonLat.Last())
			{
				L.Points.Add(M);
			}
		}
		if (Near.IsInside(L.Points[0]))
		{
			Lines.Add(MoveTemp(L));
		}
	}
}

double SMenuMap::Scale(const FGeometry& Geo) const
{
	const FVector2D Size(Geo.GetLocalSize()), Span = Bounds.bIsValid ? Bounds.GetSize() : FVector2D(1000, 1000);
	return FMath::Min((Size.X - 90.0) / FMath::Max(Span.X, 400.0), (Size.Y - 70.0) / FMath::Max(Span.Y, 400.0)) * Zoom;
}

FVector2D SMenuMap::ToScreen(const FGeometry& Geo, const FVector2D& M) const
{
	const FVector2D D = (M - Centre) * Scale(Geo);
	return FVector2D(Geo.GetLocalSize()) / 2 + FVector2D(D.X, -D.Y);
}

FVector2D SMenuMap::EndLabel(const FGeometry& Geo, const FStrip& S, int32 End) const
{
	const FVector2D E = ToScreen(Geo, End == 0 ? S.A : S.B), O = ToScreen(Geo, End == 0 ? S.B : S.A);
	return E + (E - O).GetSafeNormal() * 17.0;
}

SMenuMap::FHit SMenuMap::HitAt(const FGeometry& Geo, const FVector2D& Local) const
{
	FHit Hit;
	double Best = 11.0;
	for (const FGate& G : Gates)
	{
		if (const double D = FVector2D::Distance(ToScreen(Geo, G.At), Local); D < Best)
		{
			Best = D;
			Hit = { G.Ref, true };
		}
	}
	for (const FStrip& S : Strips)
	{
		for (int32 E = 0; E < 2 && !Hit.bGate; ++E)
		{
			if (const double D = FVector2D::Distance(EndLabel(Geo, S, E), Local); D < FMath::Max(Best, 15.0))
			{
				Best = D;
				Hit = { S.Ident[E], false };
			}
		}
	}
	return Hit;
}

int32 SMenuMap::OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	static const FSlateRoundedBoxBrush Pill(FLinearColor::White, 6.0f), Dot(FLinearColor::White);   // no radius given: half the height, a circle
	const FLinearColor Accent(0.12f, 0.55f, 1.0f);
	const double Px = Scale(Geo);
	const FString GateNow = PickedGate.Get(), RunwayNow = PickedRunway.Get();
	auto Line = [&](const TArray<FVector2f>& P, const FLinearColor& C, float W, int32 L)
	{
		FSlateDrawElement::MakeLines(Out, L, Geo.ToPaintGeometry(), P, ESlateDrawEffect::None, C, true, W);
	};
	auto Box = [&](const FVector2D& At, const FVector2D& Size, const FSlateBrush& B, const FLinearColor& C, int32 L)
	{
		FSlateDrawElement::MakeBox(Out, L, Geo.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At - Size / 2))), &B, ESlateDrawEffect::None, C);
	};
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	auto Label = [&](const FVector2D& At, const FString& T, int32 Size, const FLinearColor& Ink, const FLinearColor& Back, int32 L)
	{
		const FSlateFontInfo F = FCoreStyle::GetDefaultFontStyle("Bold", Size);
		const FVector2D S(Measure->Measure(T, F));
		Box(At, S + FVector2D(10, 3), Pill, Back, L);
		FSlateDrawElement::MakeText(Out, L + 1, Geo.ToPaintGeometry(FVector2f(S), FSlateLayoutTransform(FVector2f(At - S / 2))), T, F, ESlateDrawEffect::None, Ink);
	};
	for (const FLine& L : Lines)
	{
		TArray<FVector2f> P;
		P.Reserve(L.Points.Num());
		for (const FVector2D& M : L.Points)
		{
			P.Add(FVector2f(ToScreen(Geo, M)));
		}
		Line(P, L.bBuilding ? FLinearColor(0.55f, 0.68f, 0.85f, 0.85f) : FLinearColor(0.35f, 0.42f, 0.5f, 0.35f), L.bBuilding ? 1.5f : 1.0f, Layer + (L.bBuilding ? 1 : 0));
	}
	for (const FStrip& S : Strips)
	{
		Line({ FVector2f(ToScreen(Geo, S.A)), FVector2f(ToScreen(Geo, S.B)) }, FLinearColor(0.75f, 0.8f, 0.86f), FMath::Max(S.WidthM * Px, 3.5), Layer + 2);
	}
	for (const FGate& G : Gates)
	{
		const bool bPicked = G.Ref == GateNow, bHover = Hover.bGate && G.Ref == Hover.Ref;
		const double D = bPicked ? 13.0 : bHover ? 12.0 : FMath::Clamp(5.0 * FMath::Sqrt(Zoom), 5.0, 10.0);
		Box(ToScreen(Geo, G.At), FVector2D(D, D), Dot, bPicked ? Accent : bHover ? FLinearColor::White : FLinearColor(0.3f, 0.75f, 0.95f, 0.9f), Layer + (bPicked || bHover ? 4 : 3));
	}
	for (const FStrip& S : Strips)
	{
		for (int32 E = 0; E < 2; ++E)
		{
			const bool bPicked = S.Ident[E] == RunwayNow, bHover = !Hover.bGate && Hover.Ref == S.Ident[E];
			Label(EndLabel(Geo, S, E), S.Ident[E], 9, FLinearColor::White, bPicked ? Accent : bHover ? FLinearColor(0.2f, 0.27f, 0.36f) : FLinearColor(0.03f, 0.045f, 0.065f, 0.9f), Layer + 5);
		}
	}
	// The picked gate and the one under the cursor carry their names.
	for (const FGate& G : Gates)
	{
		const bool bHover = Hover.bGate && G.Ref == Hover.Ref;
		if (G.Ref == GateNow || bHover)
		{
			Label(ToScreen(Geo, G.At) - FVector2D(0, 18), FStand::Shown(G.Ref), 10, FLinearColor::White, G.Ref == GateNow ? Accent : FLinearColor(0.2f, 0.27f, 0.36f), Layer + (bHover ? 9 : 7));
		}
	}
	return Layer + 11;
}

void SMenuMap::KeepInView()
{
	if (Bounds.bIsValid)
	{
		Centre.X = FMath::Clamp(Centre.X, Bounds.Min.X, Bounds.Max.X);
		Centre.Y = FMath::Clamp(Centre.Y, Bounds.Min.Y, Bounds.Max.Y);
	}
}

FReply SMenuMap::OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	Dragged = FVector2D::ZeroVector;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SMenuMap::OnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& E)
{
	if (E.GetEffectingButton() != EKeys::LeftMouseButton || !HasMouseCapture())
	{
		return FReply::Unhandled();
	}
	// A press that hardly moved is a click.
	if (Dragged.Size() < 5.0)
	{
		if (const FHit Hit = HitAt(Geo, FVector2D(Geo.AbsoluteToLocal(E.GetScreenSpacePosition()))); Hit.IsSet())
		{
			(Hit.bGate ? OnGate : OnRunway).ExecuteIfBound(Hit.Ref);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMenuMap::OnMouseMove(const FGeometry& Geo, const FPointerEvent& E)
{
	if (HasMouseCapture())
	{
		const FVector2D D = FVector2D(E.GetCursorDelta()) / FMath::Max(Geo.Scale, 0.01f);
		Dragged += D.GetAbs();
		if (Dragged.Size() >= 5.0)
		{
			Centre += FVector2D(-D.X, D.Y) / Scale(Geo);
			KeepInView();
		}
		return FReply::Handled();
	}
	Hover = HitAt(Geo, FVector2D(Geo.AbsoluteToLocal(E.GetScreenSpacePosition())));
	return FReply::Unhandled();
}

FReply SMenuMap::OnMouseWheel(const FGeometry& Geo, const FPointerEvent& E)
{
	// The spot under the cursor stays there.
	const FVector2D Off = FVector2D(Geo.AbsoluteToLocal(E.GetScreenSpacePosition())) - FVector2D(Geo.GetLocalSize()) / 2;
	const FVector2D Flip(Off.X, -Off.Y);
	const double Before = Scale(Geo);
	Zoom = FMath::Clamp(Zoom * FMath::Pow(1.2, double(E.GetWheelDelta())), 1.0, 14.0);
	Centre += Flip / Before - Flip / Scale(Geo);
	KeepInView();
	if (Zoom <= 1.0 && Bounds.bIsValid)
	{
		Centre = Bounds.GetCenter();
	}
	return FReply::Handled();
}

FCursorReply SMenuMap::OnCursorQuery(const FGeometry& Geo, const FPointerEvent& E) const
{
	return FCursorReply::Cursor(HasMouseCapture() && Dragged.Size() >= 5.0 ? EMouseCursor::GrabHandClosed : Hover.IsSet() ? EMouseCursor::Hand : EMouseCursor::Default);
}
