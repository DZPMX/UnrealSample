"""Create BP_RDR2WeatherController: the C++ weather controller of the RDR2Weather plugin with this prototype's data filled in.
Run in a commandlet after import_assets.py, build_functions.py and build_cloud_shadow.py.

The controller's rules are in the plugin's module RDR2Weather (RDR2WeatherController.cpp); this blueprint holds only data: all 22 presets in
the weights, SUNNY at 1 and the rest at 0, the parameter collection, the sun orbit curve and its tilt from time.xml, and the render
targets and materials of the cloud shadow map (build_cloud_shadow.py).
check_controller.py compares the controller with the same rules in Python.
"""
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import sun_orbit
import weather_table as table

ROOT, NAME, DEFAULT_WEATHER = "/RDR2VolumetricClouds", "BP_RDR2WeatherController", "SUNNY"
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT])      # a commandlet does not look into plugins by itself
PATH = f"{ROOT}/{NAME}"
assets = unreal.EditorAssetLibrary
if assets.does_asset_exist(PATH):
    raise RuntimeError(f"{PATH} exists, remove it first")
factory = unreal.BlueprintFactory()
factory.set_editor_property("parent_class", unreal.RDR2WeatherController)
blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, ROOT, unreal.Blueprint, factory)
unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)

weights = unreal.Map(unreal.CurveTable, float)
for name in table.load()[0]:
    weights[unreal.load_asset(f"{ROOT}/Presets/CT_RDR2Weather_{name}")] = 1.0 if name == DEFAULT_WEATHER else 0.0
defaults = unreal.get_default_object(blueprint.generated_class())
defaults.set_editor_properties(dict(weather_weights=weights, time_of_day=table.RECORDED_HOUR, transition_seconds=30.0,
                                    collection=unreal.load_asset(f"{ROOT}/MPC_RDR2Weather"),
                                    sun_orbit=unreal.load_asset(f"{ROOT}/C_RDR2SunOrbit"), sun_orbit_tilt=sun_orbit.TILT,
                                    coverage_map=unreal.load_asset(f"{ROOT}/Textures/RT_RDR2Weather_CoverageMap"),
                                    coverage_map_material=unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_CoverageMap"),
                                    shadow_rays=unreal.load_asset(f"{ROOT}/Textures/RT_RDR2Weather_ShadowRays"),
                                    shadow_rays_material=unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_ShadowRays"),
                                    cloud_shadow_map=unreal.load_asset(f"{ROOT}/Textures/RT_RDR2Weather_CloudShadow"),
                                    shadow_filter_material=unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_ShadowFilter")))
unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)      # new instances take only defaults the class saw when it was compiled
print("RDR2CLOUD weights", [(str(k.get_name()), v) for k, v in unreal.get_default_object(blueprint.generated_class()).get_editor_property("weather_weights").items()])
print("RDR2CLOUD", PATH, assets.save_asset(PATH, False))
