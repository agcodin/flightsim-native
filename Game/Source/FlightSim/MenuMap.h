#pragma once

#include "CoreMinimal.h"
#include "GeoData.h"
#include "Widgets/SLeafWidget.h"

/**
 * The start menu's airport map: runways, taxiways, terminals and the gates the chosen aircraft can
 * use, north up. A click picks a gate or a runway end, the wheel zooms about the cursor and a drag
 * moves the map.
 */
class SMenuMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMenuMap) {}
		/** The gate and runway end to show as picked, empty for none. */
		SLATE_ATTRIBUTE(FString, PickedGate)
		SLATE_ATTRIBUTE(FString, PickedRunway)
		SLATE_EVENT(TDelegate<void(const FString&)>, OnGate)
		SLATE_EVENT(TDelegate<void(const FString&)>, OnRunway)
	SLATE_END_ARGS()

	struct FGate
	{
		FString Ref;
		FVector2D At;   // metres east and north of the airport's reference point
	};

	void Construct(const FArguments& InArgs);
	/** Shows an airport. Pavements may be empty for one that hasn't been flown from yet. */
	void SetAirport(const FAirport* Airport, const TArray<FPavement>& Pavements);
	/** The gates to offer. */
	void SetGates(TArray<FGate> InGates) { Gates = MoveTemp(InGates); Hover.Reset(); }

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200, 200); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& E) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& E) override;
	virtual FReply OnMouseMove(const FGeometry& Geo, const FPointerEvent& E) override;
	virtual FReply OnMouseWheel(const FGeometry& Geo, const FPointerEvent& E) override;
	virtual void OnMouseLeave(const FPointerEvent& E) override { SLeafWidget::OnMouseLeave(E); Hover.Reset(); }
	virtual FCursorReply OnCursorQuery(const FGeometry& Geo, const FPointerEvent& E) const override;

private:
	struct FStrip
	{
		FVector2D A, B;
		FString Ident[2];
		double WidthM;
	};
	struct FLine
	{
		TArray<FVector2D> Points;
		bool bBuilding;
	};
	/** What the cursor is on: a gate, or a runway end. */
	struct FHit
	{
		FString Ref;
		bool bGate = false;
		bool IsSet() const { return !Ref.IsEmpty(); }
		void Reset() { Ref.Reset(); }
	};

	TArray<FStrip> Strips;
	TArray<FLine> Lines;
	TArray<FGate> Gates;
	FBox2D Bounds = FBox2D(ForceInit);
	TAttribute<FString> PickedGate, PickedRunway;
	FHit Hover;
	double Zoom = 1.0;
	FVector2D Centre = FVector2D::ZeroVector;   // metres
	FVector2D Dragged = FVector2D::ZeroVector;   // since the button went down, in Slate units
	TDelegate<void(const FString&)> OnGate, OnRunway;

	double Scale(const FGeometry& Geo) const;
	FVector2D ToScreen(const FGeometry& Geo, const FVector2D& M) const;
	/** Where a runway end's label goes: a little beyond the end. */
	FVector2D EndLabel(const FGeometry& Geo, const FStrip& S, int32 End) const;
	FHit HitAt(const FGeometry& Geo, const FVector2D& Local) const;
	void KeepInView();
};
