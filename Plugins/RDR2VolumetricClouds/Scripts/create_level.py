"""Create L_RDR2Cloud_Weather: sky, sun, clouds, the sky dome, a plain ground and the weather controller, set up like the recorded RDR2
frame. Run in a commandlet after the other build scripts.

World origin = the recorded camera's ground position. UE X = game X (east), UE Y = -game Y, so shapes are not mirrored.
The Sky Atmosphere is UE's Earth-sized default, like the game's 6360 km atmosphere: only an atmosphere this large has enough air
along a low sun's path to turn the light orange and red. The clouds bend with the game's own 318 km in their material, independent of it.

The clouds and the sky dome light themselves: their materials take the sunlight and the sky light from this Sky Atmosphere and apply the
game's lighting. The controller gives the sky the weather's air and sets the sun's strength; what the game keeps fixed is set here.
The ground is lit by UE: by the sun through the clouds' shadow (build_ground_shadow.py), and by a sky light that captures this sky.
The picture goes through the game's own last step, a post process material in place of UE's tonemapper (build_color_grade.py).
"""
import math
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import sun_orbit
import weather_table as table

ROOT = "/RDR2VolumetricClouds"
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT])      # a commandlet does not look into plugins by itself
LEVEL = f"{ROOT}/L_RDR2Cloud_Weather"
EYE_HEIGHT = 6601.67                                     # cm
VIEW = unreal.Rotator(pitch=8.79, yaw=-63.70, roll=0)    # recorded camera; its horizontal field of view is 80.1 degrees
FAR_LIMIT = 22.0                                         # km from the eye, where the game stops drawing clouds
DOME_RADIUS = 20000000.0                                 # cm; only has to lie beyond everything else in the level
SHADOW_REACH = 4000000.0                                 # cm from the eye; the clouds' shadow is drawn on the whole ground, 32 km

if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    raise RuntimeError(f"{LEVEL} exists, remove it first")
world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def place(cls, component, label, rotation=unreal.Rotator(), height=0.0, **properties):
    actor = actors.spawn_actor_from_class(cls, unreal.Vector(0, 0, height), rotation)
    actor.set_actor_label(label)
    part = actor.get_component_by_class(component)
    if cls is not unreal.VolumetricCloud:
        part.set_mobility(unreal.ComponentMobility.MOVABLE)
    part.set_editor_properties(properties)
    return actor


# The game's sky gets no light back from the ground. Its ozone thins like the gas, over 8 km: here a tent of the same content. The share of
# repeated scattering was read from one captured frame.
sky = place(unreal.SkyAtmosphere, unreal.SkyAtmosphereComponent, "天空大气",
            transform_mode=unreal.SkyAtmosphereTransformMode.PLANET_TOP_AT_COMPONENT_TRANSFORM, ground_albedo=unreal.Color(r=0, g=0, b=0, a=255),
            multi_scattering_factor=0.357, other_tent_distribution=unreal.TentDistribution(tip_altitude=0.0, tip_value=1.0, width=16.0))
east, north, up = sun_orbit.direction(table.RECORDED_HOUR)  # the controller turns it with the hour; this is its default
pitch = -math.degrees(math.asin(up))
yaw = math.degrees(math.atan2(north, -east))
sun = place(unreal.DirectionalLight, unreal.DirectionalLightComponent, "太阳", unreal.Rotator(pitch=pitch, yaw=yaw, roll=0), 500,
      intensity=10.0, atmosphere_sun_light=True, cast_cloud_shadows=False,
      light_function_material=unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_GroundShadow"), light_function_fade_distance=SHADOW_REACH, disabled_brightness=1.0)
place(unreal.SkyLight, unreal.SkyLightComponent, "天空光", height=1300, real_time_capture=True)
for label, name in (("地面", "SM_RDR2Weather_Ground"), ("远处地面", "SM_RDR2Weather_GroundFar")):
    place(unreal.StaticMeshActor, unreal.StaticMeshComponent, label, static_mesh=unreal.load_asset(f"{ROOT}/Meshes/{name}"))
# 22 km from the eye, the game's far limit. The first 160 m belong to the game's near volume, which is not part of this prototype.
# Scale 8 reaches the engine's limit of 768 samples; with 4 the cloud edges are visibly grainy. The game stops a ray at 0.05 of the light left.
# The cloud material brings its own air, so UE's starts beyond the clouds.
place(unreal.VolumetricCloud, unreal.VolumetricCloudComponent, "体积云", height=900,
      material=unreal.load_asset(f"{ROOT}/Materials/MI_RDR2Weather_Clouds"), layer_bottom_altitude=0.0, layer_height=1.5,
      tracing_max_distance_mode=unreal.VolumetricCloudTracingMaxDistanceMode.DISTANCE_FROM_POINT_OF_VIEW, tracing_max_distance=FAR_LIMIT,
      tracing_start_distance_from_camera=0.16, view_sample_count_scale=8.0, stop_tracing_transmittance_threshold=0.05,
      aerial_pespective_rayleigh_scattering_start_distance=1000.0, aerial_pespective_mie_scattering_start_distance=1000.0)
sphere = unreal.load_asset("/Engine/EngineSky/SM_SkySphere")
dome = place(unreal.StaticMeshActor, unreal.StaticMeshComponent, "天空穹顶（高空卷云和薄幕）", cast_shadow=False, static_mesh=sphere,
             override_materials=[unreal.load_asset(f"{ROOT}/Materials/MI_RDR2Weather_HighClouds")])
dome.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
dome.set_actor_scale3d(unreal.Vector(1, 1, 1) * (DOME_RADIUS / sphere.get_bounding_box().max.x))
controller = actors.spawn_actor_from_class(unreal.EditorAssetLibrary.load_blueprint_class(f"{ROOT}/BP_RDR2WeatherController"), unreal.Vector(0, 0, 1300))
controller.set_actor_label("天气控制器")
controller.set_editor_properties(dict(Sun=sun, Sky=sky))
grade = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 1300))
grade.set_actor_label("原作调色")
settings, blendables = grade.get_editor_property("settings"), unreal.WeightedBlendables()
blendables.set_editor_property("array", [unreal.WeightedBlendable(weight=1.0, object=unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_ColorGrade"))])
settings.set_editor_property("weighted_blendables", blendables)
# UE measures the scene's average brightness for the material the way the game does: in the middle of the picture, without the darkest 30%
# and the brightest 20%. Lumen is off: open ground needs no bounced light, and what Lumen keeps of the day would glow after sunset, when the
# exposure rises.
# The game's curve has no lower end. UE's default, EV -10, would be about 10 nits here, a quarter of an hour after sunset; -16 is 0.2 nits.
settings.set_editor_properties(dict(override_dynamic_global_illumination_method=True, dynamic_global_illumination_method=unreal.DynamicGlobalIlluminationMethod.NONE,
                                    override_reflection_method=True, reflection_method=unreal.ReflectionMethod.NONE,
                                    override_auto_exposure_method=True, auto_exposure_method=unreal.AutoExposureMethod.AEM_HISTOGRAM,
                                    override_auto_exposure_bias=True, auto_exposure_bias=0.0,
                                    override_auto_exposure_meter_mask=True, auto_exposure_meter_mask=unreal.load_asset(f"{ROOT}/Textures/T_RDR2Weather_MeterMask"),
                                    override_auto_exposure_low_percent=True, auto_exposure_low_percent=30.0,
                                    override_auto_exposure_high_percent=True, auto_exposure_high_percent=80.0,
                                    override_auto_exposure_min_brightness=True, auto_exposure_min_brightness=-16.0, override_histogram_log_min=True, histogram_log_min=-16.0))
grade.set_editor_properties(dict(unbound=True, settings=settings))
start = actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, EYE_HEIGHT), VIEW)
start.set_actor_label("起点（原作那一帧的相机）")
views = ["()"] * 8
views[3] = f"(CamPosition=(X=0,Y=0,Z={EYE_HEIGHT}),CamRotation=(Pitch={VIEW.pitch},Yaw={VIEW.yaw},Roll=0),CamUpdated=True)"
unreal.SystemLibrary.execute_console_command(None, f"SETNOPEC {world.get_name()} EditorViews ({','.join(views)})")
actors.clear_actor_selection_set()
print("RDR2CLOUD LEVEL", sphere.get_bounding_box(), unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL))
