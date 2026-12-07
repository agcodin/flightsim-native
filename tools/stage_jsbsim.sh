#!/bin/sh
# Copies JSBSim's Unreal plugin, its headers, the native library and our flight model files into
# the game project. Run after building libJSBSim (see README) and after changing anything in FDM/.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC="$ROOT/ThirdParty/jsbsim"
PLUGIN="$ROOT/Game/Plugins/JSBSimFlightDynamicsModel"
TP="$PLUGIN/Source/ThirdParty/JSBSim"

# Plugin sources (only on the first run, so local edits to the plugin are kept).
if [ ! -d "$PLUGIN" ]; then
  mkdir -p "$ROOT/Game/Plugins"
  rsync -a --exclude 'Source/ThirdParty/JSBSim/Include' --exclude 'Source/ThirdParty/JSBSim/Lib' \
    "$SRC/UnrealEngine/Plugins/JSBSimFlightDynamicsModel/" "$PLUGIN/"
fi

# Headers, as JSBSim's JSBSimForUnrealMac.sh lays them out.
rm -rf "$TP/Include"; mkdir -p "$TP/Include"
rsync -am --include='*.h' --include='*.hpp' --include='*.hxx' -f 'hide,! */' "$SRC/src/" "$TP/Include/"

# One real dylib (no symlinks) whose install name matches its file name.
rm -rf "$TP/Lib/Mac"; mkdir -p "$TP/Lib/Mac"
cp "$(readlink -f "$SRC/build/src/libJSBSim.dylib")" "$TP/Lib/Mac/libJSBSim.dylib"
install_name_tool -id @rpath/libJSBSim.dylib "$TP/Lib/Mac/libJSBSim.dylib"
codesign -f -s - "$TP/Lib/Mac/libJSBSim.dylib" 2>/dev/null

# Flight model data, where the plugin looks for it.
rm -rf "$PLUGIN/Resources/JSBSim"; mkdir -p "$PLUGIN/Resources/JSBSim"
cp -R "$ROOT/FDM/aircraft" "$ROOT/FDM/engine" "$ROOT/FDM/systems" "$PLUGIN/Resources/JSBSim/"
echo "staged JSBSim into $PLUGIN"
