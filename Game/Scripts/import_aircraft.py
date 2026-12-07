"""Imports a built aircraft (skeletal mesh, materials, textures and animation clips) into the
project and prints what came in, for checking scale, axes and clips.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script="Game/Scripts/import_aircraft.py <fbx> <dest>"
   e.g. ... -script="Game/Scripts/import_aircraft.py Aircraft/B777_300ER/out/B777_300ER.fbx /Game/Aircraft/B777_300ER"
"""
import sys
import unreal

fbx, dest = sys.argv[1], sys.argv[2]
lib = unreal.EditorAssetLibrary
# A re-import over existing assets skips clips it hasn't seen before, so start from an empty folder.
if lib.does_directory_exist(dest):
    lib.delete_directory(dest)
task = unreal.AssetImportTask()
task.filename = fbx
task.destination_path = dest
task.automated = True
task.replace_existing = True
task.save = True
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

name = fbx.rsplit('/', 1)[-1].rsplit('.', 1)[0]
for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    # The FBX importer names clips <file><armature>_<action>; keep just AS_<action>.
    if isinstance(asset, unreal.AnimSequence) and '_Rig_' in asset.get_name():
        new = f"{dest}/AS_{asset.get_name().rsplit('_Rig_', 1)[1]}"
        lib.rename_asset(path.split('.')[0], new)
for path in lib.list_assets(dest, recursive=True):
    asset = lib.load_asset(path)
    unreal.log(f'IMPORTED {asset.get_class().get_name()} {path}')
    if isinstance(asset, unreal.SkeletalMesh):
        b = asset.get_bounds()
        unreal.log(f'BOUNDS origin {b.origin} extent {b.box_extent} (cm)')
    if isinstance(asset, unreal.AnimSequence):
        unreal.log(f'ANIM {asset.get_name()} {asset.get_play_length():.2f}s')
lib.save_directory(dest)
