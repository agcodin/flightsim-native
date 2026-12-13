#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class AAircraftPawn;

/**
 * A north-up world map that fills the screen beside the panel buttons. Drag to pan, scroll to zoom
 * about the cursor, double-click or the Follow button to keep the aircraft centred. It draws the
 * airports of the runway database as dots (enough of them to trace the continents), a latitude and
 * longitude grid, the planned route as great-circle legs with the active leg brighter, the track
 * flown so far, and the aircraft pointing along its heading.
 */
class SWorldMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SWorldMap) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out,
		int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(400, 300); }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;

	/** Centre on the aircraft at a zoom that shows the whole planned route (or about 600 nm). */
	void Recentre();

private:
	TWeakObjectPtr<UWorld> World;
	FSimpleDelegate OnClose;
	// The view: the centre in longitude and Mercator degrees, and pixels per degree of longitude.
	double CentreLon = 0, CentreMerc = 0, PxPerDeg = 8;
	bool bFollow = true, bDragging = false, bDragged = false;
	FVector2D DragFrom;
	// Where the aircraft has been, sampled every 2 s of real time.
	TArray<FVector2D> Track;
	double TrackClock = 0;

	AAircraftPawn* Plane() const;
	FVector2D Project(double Lat, double Lon, const FVector2D& Size) const;
	void Unproject(const FVector2D& Px, const FVector2D& Size, double& Lat, double& Lon) const;
	// The buttons along the top: Follow, Fit route, Close.
	FSlateRect ButtonRect(int32 K, const FVector2D& Size) const;
};
