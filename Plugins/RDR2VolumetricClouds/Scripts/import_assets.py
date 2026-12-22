"""Import the textures, the weather presets and the sun orbit written by make_textures.py and the ground written by make_terrain.py, and
create the noise volume and the render targets the weather controller draws. Run in a commandlet, never in a live editor. Assets that
already exist are kept, presets with the changes made in the editor included; delete one to import it again.
"""
from pathlib import Path
import unreal

SOURCE = Path(__file__).resolve().parents[3] / "tmp/rdr2cloud_20261220"
ROOT = "/RDR2VolumetricClouds"
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT])      # a commandlet does not look into plugins by itself
TARGET, PRESETS = f"{ROOT}/Textures", f"{ROOT}/Presets"
assets, tools = unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools()
compression, address = unreal.TextureCompressionSettings, unreal.TextureAddress
LINEAR = dict(srgb=False, mip_gen_settings=unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS, filter=unreal.TextureFilter.TF_BILINEAR, never_stream=True)
BYTES, HALF = compression.TC_VECTOR_DISPLACEMENTMAP, compression.TC_HDR


def save(asset): print("RDR2CLOUD", asset.get_path_name(), assets.save_loaded_asset(asset, False))


def bring_in(file, folder, name, factory, options=None):
    task = unreal.AssetImportTask()
    task.set_editor_properties(dict(automated=True, filename=file.as_posix(), destination_path=folder, destination_name=name, factory=factory, options=options))
    tools.import_asset_tasks([task])
    return unreal.load_asset(f"{folder}/{name}")


def curves(kind):
    settings = unreal.CSVImportSettings()
    settings.set_editor_properties(dict(import_type=kind, import_curve_interp_mode=unreal.RichCurveInterpMode.RCIM_LINEAR))
    factory = unreal.CSVImportFactory()
    factory.set_editor_property("automated_import_settings", settings)
    return factory


for file, folder, kind in [(f, PRESETS, unreal.CSVImportType.ECSV_CURVE_TABLE) for f in sorted(SOURCE.glob("CT_RDR2Weather_*.csv"))] \
        + [(SOURCE / "C_RDR2SunOrbit.csv", ROOT, unreal.CSVImportType.ECSV_CURVE_FLOAT)]:
    if assets.does_asset_exist(f"{folder}/{file.stem}"):
        print("RDR2CLOUD kept", file.stem)
        continue
    save(bring_in(file, folder, file.stem, curves(kind)))


# (file, compression, address across, address down, extra). Coverage thresholds sit inside a few 8-bit steps, so that noise keeps half floats.
# The shadow rays read the blue noise one texel each, as the game loads it: nearest, and grayscale of a 16-bit grey source stays 16-bit (G16).
for file, format, across, down, extra in (
        ("T_RDR2Weather_Profiles.png", BYTES, address.TA_CLAMP, address.TA_CLAMP, {}),
        ("T_RDR2Weather_CoverageNoise.exr", HALF, address.TA_WRAP, address.TA_WRAP, {}),
        ("T_RDR2Weather_RegionMask.exr", HALF, address.TA_WRAP, address.TA_WRAP, {}),
        ("T_RDR2Weather_Cirrus.png", compression.TC_BC7, address.TA_WRAP, address.TA_WRAP,
         dict(mip_gen_settings=unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE, filter=unreal.TextureFilter.TF_TRILINEAR)),
        ("T_RDR2Cloud_Warp.png", BYTES, address.TA_WRAP, address.TA_WRAP, {}),
        ("T_RDR2Cloud_NoiseSlices.png", BYTES, address.TA_WRAP, address.TA_WRAP, {}),
        ("T_RDR2Weather_LookTables.exr", HALF, address.TA_CLAMP, address.TA_CLAMP, {}),
        ("T_RDR2Weather_MeterMask.png", compression.TC_GRAYSCALE, address.TA_CLAMP, address.TA_CLAMP, {}),
        ("T_RDR2Weather_BlueNoise.png", compression.TC_GRAYSCALE, address.TA_WRAP, address.TA_WRAP, dict(filter=unreal.TextureFilter.TF_NEAREST))):
    name = Path(file).stem
    if assets.does_asset_exist(f"{TARGET}/{name}"):
        print("RDR2CLOUD kept", name)
        continue
    texture = bring_in(SOURCE / file, TARGET, name, unreal.TextureFactory())
    texture.set_editor_properties({**LINEAR, "compression_settings": format, "address_x": across, "address_y": down, **extra})
    print("RDR2CLOUD size", texture.blueprint_get_size_x(), texture.blueprint_get_size_y())
    save(texture)

for name in ("SM_RDR2Weather_Ground", "SM_RDR2Weather_GroundFar"):
    if assets.does_asset_exist(f"{ROOT}/Meshes/{name}"):
        print("RDR2CLOUD kept", name)
        continue
    options = unreal.FbxImportUI()
    options.set_editor_properties(dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_STATIC_MESH,
                                       import_as_skeletal=False, import_materials=False, import_textures=False))
    options.static_mesh_import_data.set_editor_properties(dict(
        combine_meshes=True, auto_generate_collision=False, generate_lightmap_u_vs=False, build_nanite=True,
        vertex_color_import_option=unreal.VertexColorImportOption.REPLACE))
    ground = bring_in(SOURCE / f"{name}.fbx", f"{ROOT}/Meshes", name, unreal.FbxFactory(), options)
    ground.set_material(0, unreal.load_asset(f"{ROOT}/Ground/M_ValleyLoam"))
    # The surfaces repeat some 11000 times to the rim, beyond half floats. Things can stand on the ground as it is drawn: collision uses
    # Nanite's fallback mesh, which by default would keep 252 of the triangles.
    build = unreal.EditorStaticMeshLibrary.get_lod_build_settings(ground, 0)
    build.set_editor_property("use_full_precision_u_vs", True)
    unreal.EditorStaticMeshLibrary.set_lod_build_settings(ground, 0, build)
    nanite = ground.get_editor_property("nanite_settings")
    nanite.set_editor_properties(dict(enabled=True, fallback_target=unreal.NaniteFallbackTarget.PERCENT_TRIANGLES, fallback_percent_triangles=1.0))
    ground.set_editor_property("nanite_settings", nanite)
    ground.get_editor_property("body_setup").set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    print("RDR2CLOUD ground", ground.get_num_triangles(0), "triangles", ground.get_bounding_box().max.to_tuple())
    save(ground)

name = "VT_RDR2Cloud_Noise"
if not assets.does_asset_exist(f"{TARGET}/{name}"):
    volume = tools.create_asset(name, TARGET, unreal.VolumeTexture, unreal.VolumeTextureFactory())
    volume.set_editor_property("source2d_texture", unreal.load_asset(f"{TARGET}/T_RDR2Cloud_NoiseSlices"))
    for axis in "xy":                                    # only a single-property edit that changes the value rebuilds the volume
        volume.set_editor_property(f"source2d_tile_size_{axis}", 32)
    volume.set_editor_properties(dict(LINEAR, address_mode=address.TA_WRAP, compression_settings=BYTES))
    save(volume)

# Drawn by the weather controller every frame (build_cloud_shadow.py): (name, texels a side, format, address, initial value). The coverage
# map holds one 32 km period of the coverage and wraps. The shadow maps hold e^(exponent x depth), up to about e^50, beyond half floats;
# their initial value reads as unshadowed until the controller first draws them.
UNSHADOWED = 1.0e30
for name, size, format, mode, start in (
        ("RT_RDR2Weather_CoverageMap", 512, unreal.TextureRenderTargetFormat.RTF_RG16F, address.TA_WRAP, 0.0),
        ("RT_RDR2Weather_ShadowRays", 1024, unreal.TextureRenderTargetFormat.RTF_R32F, address.TA_CLAMP, UNSHADOWED),
        ("RT_RDR2Weather_CloudShadow", 1024, unreal.TextureRenderTargetFormat.RTF_R32F, address.TA_CLAMP, UNSHADOWED)):
    if assets.does_asset_exist(f"{TARGET}/{name}"):
        print("RDR2CLOUD kept", name)
        continue
    target = tools.create_asset(name, TARGET, unreal.TextureRenderTarget2D, unreal.TextureRenderTargetFactoryNew())
    target.set_editor_properties(dict(size_x=size, size_y=size, render_target_format=format, address_x=mode, address_y=mode,
                                      clear_color=unreal.LinearColor(start, start, start, 0.0), auto_generate_mips=False))
    save(target)
