"""Imports SM_LightDot (or SM_Crown, an 80-triangle ball for tree crowns, from its OBJ), a 20-triangle icosahedron 100 units across (the engine sphere's size), for
the instanced airport, street and city lights. The engine sphere has thousands of triangles, and
there are thousands of lights per airport; M_AirportLight is flat and unlit, so the shape is lost.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script="Game/Scripts/make_light_dot.py OBJ_PATH"
"""
import sys
import unreal

obj = sys.argv[-1]
sphere = unreal.load_asset('/Engine/BasicShapes/Sphere.Sphere')
unreal.log(f'LIGHTDOT engine sphere has {sphere.get_num_triangles(0)} triangles')
task = unreal.AssetImportTask()
task.filename = obj
task.destination_path = '/Game/Meshes'
task.destination_name = __import__('os').path.splitext(__import__('os').path.basename(obj))[0]
task.automated = True
task.replace_existing = True
task.save = True
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
mesh = unreal.load_asset(f'/Game/Meshes/{task.destination_name}')
unreal.log(f'LIGHTDOT imported with {mesh.get_num_triangles(0) if mesh else -1} triangles')
