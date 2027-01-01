#pragma once

#include "MeshBuild.h"

/**
 * An airport control tower on its OpenStreetMap outline: a shaft with lit stair windows, a flared
 * neck, an equipment floor, a railed walkway and a cab whose glass leans outward under a wide roof.
 * A broad outline is taken for the building at the tower's foot, and a round shaft rises from its
 * middle. The building's height is the cab's floor. Metres east and north of the airport. Returns 0
 * if the outline is no use.
 */
int32 AddControlTower(FlightMesh::FPavedBuilder& B, const TArray<FVector2D>& Outline, const FPavement& Building);
