"""Two changes to Cesium for Unreal 2.32.0, applied to the plugin folder given as the argument.
Running it again changes nothing, and the files keep their line endings.

1. IonQuickAddPanel.cpp fails to compile under Xcode 27 (-Werror,-Wuninitialized): a Close button
   lambda captures its window by reference while the window is still being built. The window is modal,
   so routing the capture through a holder declared first keeps the behaviour.
2. CesiumGltfComponent.cpp ran MikkTSpace on every terrain tile with a water mask, only so the water's
   ripples have a direction. It took up to 30 ms a tile on the background workers, and the render
   thread waited for a small task queued behind it. Terrain is textured in straight lines, so one
   direction per tile does, and the tile keeps its shared vertices."""
import pathlib, sys

root = pathlib.Path(sys.argv[1])


def patch(path, done, edits):
    f = root / path
    s = f.read_bytes().decode()
    nl = '\r\n' if '\r\n' in s else '\n'
    s = s.replace('\r\n', '\n')
    if done in s:
        return
    for old, new in edits:
        if s.count(old) != 1:
            sys.exit(f'patch_cesium: expected text not found in {f}')
        s = s.replace(old, new)
    f.write_bytes(s.replace('\n', nl).encode())
    print('patched', f)


patch('Source/CesiumEditor/Private/IonQuickAddPanel.cpp', 'WindowHolder', [
    ("  TSharedRef<SWindow> AssetDepotConfirmWindow =",
     "  // Filled in below, once the window exists, for the Close button (the window is modal, so this\n"
     "  // local outlives every click).\n  TSharedPtr<SWindow> WindowHolder;\n  TSharedRef<SWindow> AssetDepotConfirmWindow ="),
    ("                  [&AssetDepotConfirmWindow]() {\n                    AssetDepotConfirmWindow\n                        ->RequestDestroyWindow();",
     "                  [&WindowHolder]() {\n                    WindowHolder->RequestDestroyWindow();"),
    ("  GEditor->EditorAddModalWindow(AssetDepotConfirmWindow);",
     "  WindowHolder = AssetDepotConfirmWindow;\n  GEditor->EditorAddModalWindow(AssetDepotConfirmWindow);"),
])

patch('Source/CesiumRuntime/Private/CesiumGltfComponent.cpp', 'computeWaterTangents', [
    ("static void computeTangentSpace(FStaticMeshVertexBuffers& vertices) {",
     """// FlightSim: one tangent direction for a whole terrain tile, squared up to each vertex's normal.
static void computeWaterTangents(
    FStaticMeshVertexBuffers& vertices,
    const TArray<uint32>& indices) {
  const FPositionVertexBuffer& positions = vertices.PositionVertexBuffer;
  FStaticMeshVertexBuffer& buffer = vertices.StaticMeshVertexBuffer;
  FVector3f alongU(0.0f), alongV(0.0f);
  for (int32 i = 0; i + 2 < indices.Num(); i += 3) {
    const uint32 a = indices[i], b = indices[i + 1], c = indices[i + 2];
    const FVector3f p1 =
        positions.VertexPosition(b) - positions.VertexPosition(a);
    const FVector3f p2 =
        positions.VertexPosition(c) - positions.VertexPosition(a);
    const FVector2f uv = buffer.GetVertexUV(a, 0);
    const FVector2f d1 = buffer.GetVertexUV(b, 0) - uv;
    const FVector2f d2 = buffer.GetVertexUV(c, 0) - uv;
    const float side = FMath::Sign(d1.X * d2.Y - d2.X * d1.Y);
    alongU += (p1 * d2.Y - p2 * d1.Y) * side;
    alongV += (p2 * d1.X - p1 * d2.X) * side;
  }
  for (uint32 i = 0; i < buffer.GetNumVertices(); ++i) {
    const FVector3f z = FVector3f(buffer.VertexTangentZ(i)).GetSafeNormal();
    FVector3f x = (alongU - z * FVector3f::DotProduct(z, alongU)).GetSafeNormal();
    if (x.IsZero()) {
      FVector3f unused;
      z.FindBestAxisVectors(x, unused);
    }
    FVector3f y = FVector3f::CrossProduct(z, x);
    if (FVector3f::DotProduct(y, alongV) < 0.0f) {
      y = -y;
    }
    buffer.SetVertexTangents(i, x, y, z);
  }
}

static void computeTangentSpace(FStaticMeshVertexBuffers& vertices) {"""),
    ("  bool duplicateVertices = needToGenerateFlatNormals || needToGenerateTangents;\n",
     """  // FlightSim: tangents wanted only for the water ripples don't need MikkTSpace.
  bool waterTangentsOnly =
      needToGenerateTangents && hasNormals && isTriangles && !hasNormalMap &&
      !options.pMeshOptions->pNodeOptions->pModelOptions->alwaysIncludeTangents;
  bool duplicateVertices = needToGenerateFlatNormals ||
                           (needToGenerateTangents && !waterTangentsOnly);
"""),
    ("  if (needsTangents && !hasTangents) {\n",
     """  if (waterTangentsOnly) {
    TRACE_CPUPROFILER_EVENT_SCOPE(Cesium::ComputeWaterTangents)
    computeWaterTangents(LODResources.VertexBuffers, indices);
  } else if (needsTangents && !hasTangents) {
"""),
])
