#!/bin/sh
# Downloads Cesium for Unreal 2.32.0 (UE 5.8 build, 1.2 GB), checks it against the SHA-256 GitHub
# publishes, unpacks it into Game/Plugins and applies the one-line fix Xcode 27 needs.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VER=2.32.0
ZIP=CesiumForUnreal-58-v$VER.zip
SHA=9d87774452fa89e4a024958eb8d06a0ffcbeb31f03d66ba9dddcb208d7d58885
DL="$HOME/Downloads/cesium-unreal-$VER"
mkdir -p "$DL"
[ -f "$DL/$ZIP" ] || gh release download "v$VER" -R CesiumGS/cesium-unreal -p "$ZIP" -D "$DL"
echo "$SHA  $DL/$ZIP" | shasum -a 256 -c -
if unzip -Z1 "$DL/$ZIP" | grep -qE '(^/|\.\./)'; then echo "archive has unsafe paths" >&2; exit 1; fi
rm -rf "$ROOT/Game/Plugins/CesiumForUnreal"
unzip -q "$DL/$ZIP" -d "$ROOT/Game/Plugins/"
python3 "$ROOT/tools/patch_cesium.py" "$ROOT/Game/Plugins/CesiumForUnreal"
echo "Cesium for Unreal $VER installed"
