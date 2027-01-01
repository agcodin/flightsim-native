#pragma once

#include "MeshBuild.h"

/**
 * An airport terminal from its OpenStreetMap outline, built up in parts the way the real ones are: a
 * solid service level with roller doors, a ledge over it, a glass hall between upright fins with a
 * blank panel here and there, and a pale flat roof that overhangs the walls and carries solar
 * panels, skylights and air handlers. M_Building draws the panes, panels and doors from the walls'
 * texture coordinates. Metres east and north of the airport. Returns 0 if the outline is no use.
 */
int32 AddTerminal(FlightMesh::FPavedBuilder& B, TArray<FVector2D> P, const FPavement& Building);
