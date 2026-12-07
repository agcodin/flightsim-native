"""Fixes the one place Cesium for Unreal 2.32.0 fails to compile under Xcode 27
(-Werror,-Wuninitialized): a Close button lambda that captures its window by reference while the
window is still being built. The window is modal, so routing the capture through a holder declared
first keeps the behaviour. Keeps the file's CRLF line endings."""
import pathlib, sys
f = pathlib.Path(sys.argv[1]) / 'Source/CesiumEditor/Private/IonQuickAddPanel.cpp'
s = f.read_bytes().decode()
nl = '\r\n' if '\r\n' in s else '\n'
s = s.replace('\r\n', '\n')
if 'WindowHolder' in s:
    sys.exit(0)
edits = [
    ("  TSharedRef<SWindow> AssetDepotConfirmWindow =",
     "  // Filled in below, once the window exists, for the Close button (the window is modal, so this\n"
     "  // local outlives every click).\n  TSharedPtr<SWindow> WindowHolder;\n  TSharedRef<SWindow> AssetDepotConfirmWindow ="),
    ("                  [&AssetDepotConfirmWindow]() {\n                    AssetDepotConfirmWindow\n                        ->RequestDestroyWindow();",
     "                  [&WindowHolder]() {\n                    WindowHolder->RequestDestroyWindow();"),
    ("  GEditor->EditorAddModalWindow(AssetDepotConfirmWindow);",
     "  WindowHolder = AssetDepotConfirmWindow;\n  GEditor->EditorAddModalWindow(AssetDepotConfirmWindow);"),
]
for old, new in edits:
    if s.count(old) != 1:
        sys.exit(f'patch_cesium: expected text not found in {f}')
    s = s.replace(old, new)
f.write_bytes(s.replace('\n', nl).encode())
print('patched', f)
