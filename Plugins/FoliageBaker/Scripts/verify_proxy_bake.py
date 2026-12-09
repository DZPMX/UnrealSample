"""Drives the Foliage Baker Proxy Bake workflow through its script library.

Run with: UnrealEditor.exe <project> -ExecutePythonScript=<this file>

Bakes this project's demo trees with every Proxy Bake feature and checks that
values set on the panel's settings objects reach the bake. Writes a JSON report
to <project>/Saved/FoliageBakerVerify/proxy_bake_report.json, deletes every
asset it created, and quits the editor only when no package is left dirty.
"""
import json
import os
import traceback

import unreal

REPORT_PATH = os.path.join(
    unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()),
    "FoliageBakerVerify",
    "proxy_bake_report.json")
LONDON_TREE = "/Game/Demo/BillboardClouds/SM_Londontree001"
OAK_TREE = "/Game/Demo/BillboardClouds/SM_OakTree_LargeB"

report = {"checks": [], "bakes": [], "notes": [], "error": None}
created_assets = []


def check(name, ok, detail=""):
    report["checks"].append({"name": name, "ok": bool(ok), "detail": str(detail)})


def get_prop(obj, *names):
    last_error = None
    for name in names:
        try:
            return obj.get_editor_property(name)
        except Exception as error:  # try the next spelling
            last_error = error
    raise last_error


def set_prop(obj, value, *names):
    last_error = None
    for name in names:
        try:
            obj.set_editor_property(name, value)
            return
        except Exception as error:
            last_error = error
    raise last_error


def asset_names(objects):
    return [obj.get_name() for obj in objects if obj]


def run_bake(lib, label, kind, options):
    results = lib.bake_proxies(kind, options)
    entry = {"label": label, "meshes": []}
    for result in results:
        assets = list(result.get_editor_property("created_assets"))
        created_assets.extend(asset for asset in assets if asset)
        mesh = result.get_editor_property("static_mesh")
        entry["meshes"].append({
            "mesh": mesh.get_name() if mesh else None,
            "succeeded": bool(get_prop(result, "succeeded", "bSucceeded")),
            "created": asset_names(assets),
            "report": str(result.get_editor_property("report")),
        })
    report["bakes"].append(entry)
    return entry


def main():
    lib = unreal.FoliageBakerScriptLibrary
    kind_enum = unreal.FoliageBakerProxyFeatureKind
    kinds = {
        "Billboard": kind_enum.BILLBOARD,
        "CrossCards": kind_enum.CROSS_CARDS,
        "Impostor": kind_enum.IMPOSTOR,
        "MultiBillboard": kind_enum.MULTI_BILLBOARD,
        "BillboardClouds": kind_enum.BILLBOARD_CLOUDS,
    }

    london = unreal.load_asset(LONDON_TREE)
    oak = unreal.load_asset(OAK_TREE)
    check("test meshes load", london is not None and oak is not None)

    # ---- panel settings objects: one per feature, same object on every call
    for name, kind in kinds.items():
        settings = lib.get_panel_settings(kind)
        again = lib.get_panel_settings(kind)
        check("panel settings identity: " + name, settings == again, settings.get_class().get_name())
        report["notes"].append({
            "feature": name,
            "settings_class": settings.get_class().get_name(),
            "da_suffix": str(get_prop(settings, "base_color_alpha_mask_texture_suffix", "BaseColorAlphaMaskTextureSuffix")),
            "nr_suffix": str(get_prop(settings, "normal_mask_depth_texture_suffix", "NormalMaskDepthTextureSuffix")),
            "mi_suffix": str(get_prop(settings, "material_instance_name_suffix", "MaterialInstanceNameSuffix")),
            "parent_material": str(get_prop(settings, "material_instance_template", "MaterialInstanceTemplate")),
        })

    billboard = lib.get_panel_settings(kinds["Billboard"])

    # ---- the Bake button's requirement hint
    lib.set_queued_static_meshes([])
    check("blocker: empty queue",
          str(lib.get_bake_blocker(kinds["Billboard"])) == "Queue at least one Static Mesh.",
          lib.get_bake_blocker(kinds["Billboard"]))
    empty_results = lib.bake_proxies(kinds["Billboard"], unreal.FoliageBakerScriptBakeOptions())
    check("blocked bake returns no results", len(empty_results) == 0, len(empty_results))

    lib.set_queued_static_meshes([london, oak])
    check("queue round trip", asset_names(lib.get_queued_static_meshes()) == ["SM_Londontree001", "SM_OakTree_LargeB"],
          asset_names(lib.get_queued_static_meshes()))
    for name, kind in kinds.items():
        check("blocker clear when queued: " + name, str(lib.get_bake_blocker(kind)) == "", lib.get_bake_blocker(kind))

    set_prop(billboard, False, "bake_base_color_alpha_mask", "bBakeBaseColorAlphaMask")
    set_prop(billboard, False, "bake_normal_mask_depth", "bBakeNormalMaskDepth")
    check("blocker: no texture output",
          str(lib.get_bake_blocker(kinds["Billboard"])) == "Enable at least one texture output.",
          lib.get_bake_blocker(kinds["Billboard"]))
    set_prop(billboard, True, "bake_base_color_alpha_mask", "bBakeBaseColorAlphaMask")
    set_prop(billboard, True, "bake_normal_mask_depth", "bBakeNormalMaskDepth")

    options = unreal.FoliageBakerScriptBakeOptions()
    options.set_editor_property("mesh_output", unreal.FoliageBakerScriptMeshOutput.SEPARATE_MESH_ASSET)
    options.set_editor_property("existing_assets", unreal.FoliageBakerScriptExistingAssets.UPDATE_EXISTING)

    # ---- a value set on the panel's settings object reaches the bake
    set_prop(billboard, "_PyTest_DA", "base_color_alpha_mask_texture_suffix", "BaseColorAlphaMaskTextureSuffix")
    entry = run_bake(lib, "Billboard, two meshes, DA suffix changed on the panel object", kinds["Billboard"], options)
    set_prop(billboard, "_Billboard_DA", "base_color_alpha_mask_texture_suffix", "BaseColorAlphaMaskTextureSuffix")
    check("Billboard batch baked both meshes",
          len(entry["meshes"]) == 2 and all(m["succeeded"] for m in entry["meshes"]), entry["meshes"])
    all_created = [name for m in entry["meshes"] for name in m["created"]]
    check("panel suffix value reached the bake",
          "T_Londontree001_PyTest_DA" in all_created and "T_OakTree_LargeB_PyTest_DA" in all_created, all_created)
    check("untouched suffixes kept their defaults",
          "T_Londontree001_Billboard_NR" in all_created and "MI_Londontree001_Billboard" in all_created, all_created)

    # ---- every other feature, one mesh each
    lib.set_queued_static_meshes([london])
    for name in ["CrossCards", "Impostor", "BillboardClouds"]:
        entry = run_bake(lib, name + ", one mesh", kinds[name], options)
        check(name + " baked", len(entry["meshes"]) == 1 and entry["meshes"][0]["succeeded"], entry["meshes"])

    # ---- MultiBillboard: the test tree's leaf material asset is named NewMaterial
    multi = lib.get_panel_settings(kinds["MultiBillboard"])
    entry = run_bake(lib, "MultiBillboard, default Leaf keyword (no material matches)", kinds["MultiBillboard"], options)
    check("MultiBillboard reports the unmatched keyword",
          len(entry["meshes"]) == 1 and not entry["meshes"][0]["succeeded"]
          and "Leaf Material Keywords" in entry["meshes"][0]["report"], entry["meshes"])
    set_prop(multi, ["NewMaterial"], "leaf_material_keywords", "LeafMaterialKeywords")
    entry = run_bake(lib, "MultiBillboard, keyword set on the panel object", kinds["MultiBillboard"], options)
    set_prop(multi, ["Leaf"], "leaf_material_keywords", "LeafMaterialKeywords")
    check("MultiBillboard baked with the panel keyword",
          len(entry["meshes"]) == 1 and entry["meshes"][0]["succeeded"], entry["meshes"])

    # ---- Create New keeps the existing assets and versions the new set
    create_new = unreal.FoliageBakerScriptBakeOptions()
    create_new.set_editor_property("mesh_output", unreal.FoliageBakerScriptMeshOutput.SEPARATE_MESH_ASSET)
    create_new.set_editor_property("existing_assets", unreal.FoliageBakerScriptExistingAssets.CREATE_NEW)
    entry = run_bake(lib, "CrossCards, Create New", kinds["CrossCards"], create_new)
    check("Create New baked", len(entry["meshes"]) == 1 and entry["meshes"][0]["succeeded"], entry["meshes"])
    check("Create New puts its version between the mesh name and the suffix",
          "T_Londontree001_01_Billboard_DA" in entry["meshes"][0]["created"], entry["meshes"][0]["created"])

    # ---- PRTShadowTex and its suffix setting
    set_prop(billboard, True, "bake_prt_shadow_tex", "bBakePRTShadowTex")
    entry = run_bake(lib, "Billboard with PRTShadowTex", kinds["Billboard"], options)
    set_prop(billboard, False, "bake_prt_shadow_tex", "bBakePRTShadowTex")
    prt_created = [name for m in entry["meshes"] for name in m["created"]]
    check("PRTShadowTex baked with its configured suffix",
          "T_Londontree001_Billboard_PRTShadowTex" in prt_created, prt_created)

    lib.set_queued_static_meshes([])


def cleanup():
    unique_assets = []
    for asset in created_assets:
        if asset and asset not in unique_assets:
            unique_assets.append(asset)
    report["created_asset_paths"] = [asset.get_path_name() for asset in unique_assets]
    for asset in unique_assets:
        try:
            unreal.EditorAssetLibrary.delete_loaded_asset(asset)
        except Exception as error:
            report["notes"].append({"delete_failed": str(error)})
    dirty = list(unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages() or [])
    dirty += list(unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages() or [])
    report["dirty_packages_after_cleanup"] = [package.get_name() for package in dirty]
    return len(dirty) == 0


try:
    main()
except Exception:
    report["error"] = traceback.format_exc()

clean = False
try:
    clean = cleanup()
except Exception:
    report["cleanup_error"] = traceback.format_exc()

report["quit"] = clean
os.makedirs(os.path.dirname(REPORT_PATH), exist_ok=True)
with open(REPORT_PATH, "w", encoding="utf-8") as report_file:
    json.dump(report, report_file, indent=1, ensure_ascii=False)

if clean:
    unreal.SystemLibrary.quit_editor()
