#pragma once

#include "MeshBuild.h"

/**
 * An aircraft hangar from its OpenStreetMap outline: ribbed metal walls with coloured trim, sliding
 * doors in leaves on the sides that face pavement (some of them standing open on the lit inside),
 * and a low gabled or arched metal roof with skylights where the outline is near enough a rectangle.
 * Paved says whether aircraft can stand or taxi at a point. Metres east and north of the airport.
 * Returns 0 if the outline is no use.
 */
int32 AddHangar(FlightMesh::FPavedBuilder& B, TArray<FVector2D> P, const FPavement& Building, TFunctionRef<bool(const FVector2D&)> Paved);
