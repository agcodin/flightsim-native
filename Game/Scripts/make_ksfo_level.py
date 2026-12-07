"""Builds /Game/Maps/KSFO: a Cesium globe anchored at San Francisco International with the 777 on
the threshold of runway 28L.

usage: UnrealEditor-Cmd Game/FlightSim.uproject -run=pythonscript -script=Game/Scripts/make_ksfo_level.py

Cesium World Terrain (ion asset 1) and Google Photorealistic 3D Tiles (ion asset 2275207) stream
from Cesium ion, which needs an access token: set one in Project Settings > Plugins > Cesium, or
with the Cesium panel's Connect button.
"""
import unreal

LEVEL = '/Game/Maps/KSFO'
# Runway 28L threshold. The height is above the WGS84 ellipsoid: SFO's 13 ft field elevation plus
# the geoid there (about -32 m), so the runway lands near Unreal's z = 0.
LAT, LON, H = 37.61172, -122.35839, -28.0
HEADING = 297.9                     # true heading of 28L

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    # Rebuild in place: an open map can't be deleted, so empty it instead.
    levels.load_level(LEVEL)
    for a in actors.get_all_level_actors():
        actors.destroy_actor(a)
else:
    levels.new_level(LEVEL)


def spawn(cls, label, loc=unreal.Vector(0, 0, 0), rot=unreal.Rotator(0, 0, 0)):
    a = actors.spawn_actor_from_class(cls, loc, rot)
    a.set_actor_label(label)
    return a


world = unreal.EditorLevelLibrary.get_editor_world()
# Aircraft fly far from the origin; Unreal's bounds check would destroy them.
world.get_world_settings().set_editor_property('enable_world_bounds_checks', False)
# Cesium's actors all attach to the level's default georeference, so set up that one.
geo = unreal.CesiumGeoreference.get_default_georeference(world)
geo.set_actor_label('CesiumGeoreference')
geo.set_editor_property('origin_latitude', LAT)
geo.set_editor_property('origin_longitude', LON)
geo.set_editor_property('origin_height', H)

spawn(unreal.CesiumSunSky, 'CesiumSunSky')

terrain = spawn(unreal.Cesium3DTileset, 'Cesium World Terrain')
terrain.set_editor_property('ion_asset_id', 1)
photo = spawn(unreal.Cesium3DTileset, 'Google Photorealistic 3D Tiles')
photo.set_editor_property('ion_asset_id', 2275207)
photo.set_actor_hidden_in_game(False)

# JSBSim's Unreal plugin places the aircraft through Epic's GeoReferencingSystem, so add one with
# the same origin and a round planet. Both then map Unreal's frame to the same ECEF frame.
epic = spawn(unreal.GeoReferencingSystem, 'GeoReferencingSystem')
epic.set_editor_property('planet_shape', unreal.PlanetShape.ROUND_PLANET)
epic.set_editor_property('origin_at_planet_center', False)
epic.set_editor_property('origin_location_in_projected_crs', False)
epic.set_editor_property('origin_latitude', LAT)
epic.set_editor_property('origin_longitude', LON)
epic.set_editor_property('origin_altitude', H)

# JSBSim finds the ground with line traces. Until the Cesium tiles stream in (and with no ion token
# they never do) there is nothing to hit, so an invisible 8 km slab at the runway's height keeps
# the aircraft on the airport. Where the tiles stand higher, the traces hit them first.
floor = spawn(unreal.StaticMeshActor, 'KSFO collision floor', loc=unreal.Vector(0, 0, -50))
floor.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
floor.set_actor_scale3d(unreal.Vector(8000, 8000, 1))
floor.set_actor_hidden_in_game(True)
floor.static_mesh_component.set_collision_profile_name('BlockAll')

# Unreal at the Cesium origin: +X east, +Y south, +Z up. A true heading h points along
# (sin h, -cos h), so the yaw is h - 90. The aircraft's nose sits on the threshold.
plane = spawn(unreal.AircraftPawn, '777-300ER', rot=unreal.Rotator(0, 0, HEADING - 90))

levels.save_current_level()
for a in actors.get_all_level_actors():
    unreal.log(f'LEVEL {a.get_actor_label()} {a.get_class().get_name()} at {a.get_actor_location()}')
unreal.log(f'GEO {geo.get_editor_property("origin_latitude")} {geo.get_editor_property("origin_longitude")} {geo.get_editor_property("origin_height")}')

# The two georeferences must agree: compare where each puts a few Unreal points in ECEF (metres).
for p in (unreal.Vector(0, 0, 0), unreal.Vector(500000, -300000, 100000), unreal.Vector(-2000000, 1500000, 1000000)):
    c = geo.transform_unreal_position_to_earth_centered_earth_fixed(p)
    e = epic.k2_engine_to_ecef(p)
    e = getattr(e, 'ecef_coordinates', e)
    unreal.log(f'GEOCHECK unreal {p} cesium {c} epic {e}')
