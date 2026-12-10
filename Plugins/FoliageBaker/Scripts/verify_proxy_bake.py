"""Drives the Foliage Baker Proxy Bake workflow through its script library.

Run with: UnrealEditor.exe <project> -ExecutePythonScript=<this file>
    -EditorPerProjectUserSettingsINI=<a file that does not exist yet>
The second switch gives the run its own, empty user settings file: the panels
then start from the project defaults, whatever is saved on this machine, and
nothing the script saves reaches the user's own settings.

Bakes this project's demo trees with every Proxy Bake feature and checks that
values set on the panel's settings objects reach the bake. Checks the asset
pre-check on an unsaved copy of one tree with Nanite enabled, then bakes proxy
LODs onto that copy: what a rebake reuses and what it leaves alone. Writes a JSON
report to <project>/Saved/FoliageBakerVerify/proxy_bake_report.json, deletes
every asset it created, and quits the editor only when no package is left
dirty.
"""
import json
import os
import re
import traceback

import unreal

REPORT_PATH = os.path.join(
    unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()),
    "FoliageBakerVerify",
    "proxy_bake_report.json")
LONDON_TREE = "/Game/Demo/BillboardClouds/SM_Londontree001"
OAK_TREE = "/Game/Demo/BillboardClouds/SM_OakTree_LargeB"
# The Nanite test copy sits one folder down, so its bake output also lands
# inside the work folder.
WORK_FOLDER = "/Game/__FoliageBakerVerify"
NANITE_TREE = WORK_FOLDER + "/Meshes/SM_VerifyNaniteTree"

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


def is_nanite_enabled(mesh):
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    return bool(get_prop(subsystem.get_nanite_settings(mesh), "enabled", "bEnabled"))


def enable_nanite(mesh):
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    settings = subsystem.get_nanite_settings(mesh)
    set_prop(settings, True, "enabled", "bEnabled")
    subsystem.set_nanite_settings(mesh, settings, True)


def issue_summary(issues):
    return [(get_prop(issue, "static_mesh", "StaticMesh").get_name(),
             str(get_prop(issue, "check", "Check")),
             str(get_prop(issue, "problem", "Problem")),
             str(get_prop(issue, "fix", "Fix"))) for issue in issues]


def enum_value(enum_type, *names):
    for name in names:
        if hasattr(enum_type, name):
            return getattr(enum_type, name)
    raise AttributeError("%s has none of %s" % (enum_type, names))


def material_slot_names(mesh):
    return [str(slot.material_slot_name) for slot in mesh.static_materials]


def saved_setting(object_and_class_name, key):
    """A value in the settings object's saved config section, or None."""
    override = re.search(
        r'-EditorPerProjectUserSettingsINI=(?:"([^"]+)"|(\S+))',
        unreal.SystemLibrary.get_command_line(), re.IGNORECASE)
    config_path = (override.group(1) or override.group(2)) if override else os.path.join(
        unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()),
        "Config", "WindowsEditor", "EditorPerProjectUserSettings.ini")
    with open(config_path, "r", encoding="utf-8", errors="ignore") as config_file:
        lines = config_file.read().splitlines()
    header = "[%s %s]" % (object_and_class_name, object_and_class_name)
    if header not in lines:
        return None
    for line in lines[lines.index(header) + 1:]:
        if line.startswith("["):
            break
        if line.startswith(key + "="):
            return line[len(key) + 1:]
    return None


def check_reset_parameters(lib, kinds, billboard):
    """Reset Parameters on one panel: class defaults, saved, undoable; the rest stays."""
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    impostor = lib.get_panel_settings(kinds["Impostor"])
    defaults = unreal.get_default_object(billboard.get_class())
    density = ("target_texels_per_meter", "TargetTexelsPerMeter")
    suffix = ("base_color_alpha_mask_texture_suffix", "BaseColorAlphaMaskTextureSuffix")
    axis = ("single_capture_axis", "SingleCaptureAxis")
    probes = [density, suffix, axis]
    originals = [get_prop(billboard, *names) for names in probes]
    impostor_original = get_prop(impostor, *density)
    queue_before = asset_names(lib.get_queued_static_meshes())
    try:
        set_prop(billboard, 123.0, *density)
        set_prop(billboard, "_PyTest_Reset", *suffix)
        set_prop(billboard, unreal.FoliageBakerSingleCaptureAxis.NEGATIVE_Y, *axis)
        set_prop(impostor, 77.0, *density)
        edited = [get_prop(billboard, *names) for names in probes]

        lib.reset_panel_settings(kinds["Billboard"])
        after_reset = [get_prop(billboard, *names) for names in probes]
        check("Reset Parameters restores the class defaults",
              after_reset == [get_prop(defaults, *names) for names in probes] and after_reset != edited,
              (edited, after_reset))
        check("Reset Parameters leaves the other panels alone", get_prop(impostor, *density) == 77.0,
              get_prop(impostor, *density))
        check("Reset Parameters leaves the mesh queue alone",
              asset_names(lib.get_queued_static_meshes()) == queue_before, lib.get_queued_static_meshes())
        saved = saved_setting("FoliageBakerBillboardSettings", "TargetTexelsPerMeter")
        check("the reset values are saved",
              saved is not None and float(saved) == get_prop(defaults, *density), saved)

        unreal.SystemLibrary.execute_console_command(world, "TRANSACTION UNDO")
        check("undo takes the reset back", [get_prop(billboard, *names) for names in probes] == edited,
              [get_prop(billboard, *names) for names in probes])
        saved = saved_setting("FoliageBakerBillboardSettings", "TargetTexelsPerMeter")
        check("the values undo restored are saved", saved is not None and float(saved) == 123.0, saved)
        unreal.SystemLibrary.execute_console_command(world, "TRANSACTION REDO")
        check("redo applies the reset again",
              [get_prop(billboard, *names) for names in probes] == after_reset,
              [get_prop(billboard, *names) for names in probes])
        check("the class defaults are not changed by editing, saving or resetting",
              [get_prop(defaults, *names) for names in probes] == after_reset,
              [get_prop(defaults, *names) for names in probes])

        # Impostor's Parent Material Instance is set only in the project's default config.
        lib.reset_panel_settings(kinds["Impostor"])
        check("a reset keeps the project's default Parent Material Instance",
              str(lib.get_bake_blocker(kinds["Impostor"])) == "" and get_prop(impostor, *density) != 77.0,
              (lib.get_bake_blocker(kinds["Impostor"]), get_prop(impostor, *density)))
        unreal.SystemLibrary.execute_console_command(world, "TRANSACTION UNDO")
        check("undo takes that reset back too", get_prop(impostor, *density) == 77.0, get_prop(impostor, *density))
    finally:
        # Put back what the panels held before this check, also in the saved config.
        for names, value in zip(probes, originals):
            set_prop(billboard, value, *names)
        set_prop(impostor, impostor_original, *density)
        lib.save_panel_settings(billboard)
        lib.save_panel_settings(impostor)


def check_failed_bake_is_rolled_back(lib, kinds, billboard, tree, options):
    """Blocks the proxy mesh's path with another asset, so the bake fails after it
    has written textures and the Material Instance. Both must be put back."""
    materials = unreal.MaterialEditingLibrary
    editor_assets = unreal.EditorAssetLibrary
    lib.set_queued_static_meshes([tree])
    results = lib.bake_proxies(kinds["Billboard"], options)
    assets = [asset for asset in results[0].get_editor_property("created_assets") if asset] if len(results) == 1 else []
    created_assets.extend(assets)
    proxy_mesh = next((asset for asset in assets if isinstance(asset, unreal.StaticMesh)), None)
    instance = next((asset for asset in assets if isinstance(asset, unreal.MaterialInstanceConstant)), None)
    textures = [asset for asset in assets if isinstance(asset, unreal.Texture2D)]
    check("bake before the blocked bake", proxy_mesh is not None and instance is not None and len(textures) == 2,
          asset_names(assets))
    if proxy_mesh is None or instance is None or len(textures) != 2:
        return

    def instance_state():
        state = []
        for name in ("ColorOpacity", "NormalMask", "PRTShadowTex"):
            texture = materials.get_material_instance_texture_parameter_value(instance, name)
            state.append(texture.get_path_name() if texture else None)
        state.append(bool(materials.get_material_instance_static_switch_parameter_value(instance, "UsePRTShadowTex")))
        state.append(instance.get_editor_property("parent").get_path_name())
        return state

    mesh_package = proxy_mesh.get_path_name().split(".")[0]
    mesh_folder, mesh_name = mesh_package.rsplit("/", 1)
    texture_folder = textures[0].get_path_name().split(".")[0].rsplit("/", 1)[0]
    shadow_texture_path = texture_folder + "/T_" + tree.get_name()[len("SM_"):] + "_Billboard_PRTShadowTex"
    check("the shadow texture does not exist before the blocked bake",
          not editor_assets.does_asset_exist(shadow_texture_path), shadow_texture_path)

    created_assets[:] = [asset for asset in created_assets if asset != proxy_mesh]
    editor_assets.delete_loaded_asset(proxy_mesh)
    blocker = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        mesh_name, mesh_folder, unreal.Material, unreal.MaterialFactoryNew())
    created_assets.append(blocker)
    check("another asset now sits on the proxy mesh's path", isinstance(blocker, unreal.Material), mesh_package)

    before = instance_state()
    set_prop(billboard, True, "bake_prt_shadow_tex", "bBakePRTShadowTex")
    try:
        entry = run_bake(lib, "Billboard with PRTShadowTex, proxy mesh path blocked by another asset",
                         kinds["Billboard"], options)
    finally:
        set_prop(billboard, False, "bake_prt_shadow_tex", "bBakePRTShadowTex")
    failed = entry["meshes"][0] if len(entry["meshes"]) == 1 else {}
    check("the blocked bake fails when it reaches the mesh",
          bool(failed) and not failed["succeeded"] and "is not a StaticMesh" in failed["report"],
          failed.get("report", "")[:300])
    check("the failed bake reports no created assets", failed.get("created") == [], failed.get("created"))
    check("the failed bake leaves no new texture behind",
          not editor_assets.does_asset_exist(shadow_texture_path), shadow_texture_path)
    check("the failed bake puts the Material Instance back", instance_state() == before, (before, instance_state()))

    created_assets[:] = [asset for asset in created_assets if asset != blocker]
    editor_assets.delete_loaded_asset(blocker)
    entry = run_bake(lib, "Billboard after the blocking asset is removed", kinds["Billboard"], options)
    check("the next bake over the restored assets succeeds",
          len(entry["meshes"]) == 1 and entry["meshes"][0]["succeeded"], entry["meshes"])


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

    # ---- Reset Parameters
    check_reset_parameters(lib, kinds, billboard)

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

    # ---- Capture Axis is a choice for One View only; the other modes capture from +X
    axis = ("single_capture_axis", "SingleCaptureAxis")
    billboard_mode = ("billboard_mode", "BillboardMode")

    def baked_report(label, kind):
        baked = run_bake(lib, label, kind, options)["meshes"]
        return baked[0]["report"] if len(baked) == 1 and baked[0]["succeeded"] else None

    try:
        one_view_x = baked_report("Billboard One View, Capture Axis +X", kinds["Billboard"])
        set_prop(billboard, unreal.FoliageBakerSingleCaptureAxis.NEGATIVE_Y, *axis)
        one_view_y = baked_report("Billboard One View, Capture Axis -Y", kinds["Billboard"])
        check("One View bakes from the chosen Capture Axis",
              one_view_x is not None and one_view_y is not None and one_view_x != one_view_y)
        set_prop(billboard, unreal.FoliageBakerBillboardMode.SINGLE_PLANE_TWO_VIEWS, *billboard_mode)
        two_views_y = baked_report("Billboard Two Views, Capture Axis left at -Y", kinds["Billboard"])
        set_prop(billboard, unreal.FoliageBakerSingleCaptureAxis.POSITIVE_X, *axis)
        two_views_x = baked_report("Billboard Two Views, Capture Axis +X", kinds["Billboard"])
        check("Two Views captures from +X whatever Capture Axis holds",
              two_views_x is not None and two_views_x == two_views_y,
              (two_views_x or "")[:200])
    finally:
        set_prop(billboard, unreal.FoliageBakerSingleCaptureAxis.POSITIVE_X, *axis)
        set_prop(billboard, unreal.FoliageBakerBillboardMode.SINGLE_PLANE, *billboard_mode)

    # ---- MultiBillboard: the test tree's leaf material asset is named NewMaterial
    multi = lib.get_panel_settings(kinds["MultiBillboard"])
    entry = run_bake(lib, "MultiBillboard, default Leaf keyword (no material matches)", kinds["MultiBillboard"], options)
    check("MultiBillboard reports the unmatched keyword",
          len(entry["meshes"]) == 1 and not entry["meshes"][0]["succeeded"]
          and "Leaf Material Keywords" in entry["meshes"][0]["report"], entry["meshes"])
    set_prop(multi, ["NewMaterial"], "leaf_material_keywords", "LeafMaterialKeywords")
    entry = run_bake(lib, "MultiBillboard, keyword set on the panel object", kinds["MultiBillboard"], options)
    set_prop(multi, unreal.FoliageBakerSingleCaptureAxis.NEGATIVE_Y, *axis)
    multi_y = baked_report("MultiBillboard, Capture Axis set to -Y on the panel object", kinds["MultiBillboard"])
    set_prop(multi, unreal.FoliageBakerSingleCaptureAxis.POSITIVE_X, *axis)
    check("MultiBillboard captures from +X whatever Capture Axis holds",
          len(entry["meshes"]) == 1 and multi_y is not None and multi_y == entry["meshes"][0]["report"],
          (multi_y or "")[:200])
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

    # ---- asset pre-check: a mesh with Nanite enabled is not baked until fixed
    check("pre-check passes the project's trees", len(lib.find_asset_issues([london, oak])) == 0,
          issue_summary(lib.find_asset_issues([london, oak])))
    nanite_tree = unreal.EditorAssetLibrary.duplicate_asset(LONDON_TREE, NANITE_TREE)
    check("Nanite test copy created", nanite_tree is not None)
    enable_nanite(nanite_tree)
    check("test copy has Nanite enabled", is_nanite_enabled(nanite_tree))
    issues = issue_summary(lib.find_asset_issues([london, nanite_tree]))
    report["notes"].append({"nanite_issue": issues})
    check("pre-check reports only the Nanite mesh, as NaniteEnabled",
          len(issues) == 1 and issues[0][0] == "SM_VerifyNaniteTree" and issues[0][1] == "NaniteEnabled", issues)

    lib.set_queued_static_meshes([nanite_tree, london])
    entry = run_bake(lib, "Billboard, one Nanite mesh and one normal mesh", kinds["Billboard"], options)
    by_mesh = {m["mesh"]: m for m in entry["meshes"]}
    refused = by_mesh.get("SM_VerifyNaniteTree", {})
    check("mesh with an issue is not baked and its result names the issue",
          refused and not refused["succeeded"] and refused["created"] == []
          and "asset pre-check" in refused["report"] and "Nanite" in refused["report"], refused)
    check("the other queued mesh still bakes",
          by_mesh.get("SM_Londontree001", {}).get("succeeded") is True, by_mesh.get("SM_Londontree001"))
    check("a scripted bake leaves the mesh's Nanite setting alone", is_nanite_enabled(nanite_tree))

    remaining = issue_summary(lib.fix_asset_issues([nanite_tree, london]))
    check("the fix removes the issue", remaining == [], remaining)
    check("the fix disabled Nanite", not is_nanite_enabled(nanite_tree))
    check("the fix did not touch a mesh without issues", not is_nanite_enabled(london))
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    unreal.SystemLibrary.execute_console_command(world, "TRANSACTION UNDO")
    check("undo takes the fix back", is_nanite_enabled(nanite_tree))
    unreal.SystemLibrary.execute_console_command(world, "TRANSACTION REDO")
    check("redo applies the fix again", not is_nanite_enabled(nanite_tree))

    lib.set_queued_static_meshes([nanite_tree])
    entry = run_bake(lib, "Billboard, the Nanite mesh after the fix", kinds["Billboard"], options)
    check("the fixed mesh bakes", len(entry["meshes"]) == 1 and entry["meshes"][0]["succeeded"], entry["meshes"])

    # ---- proxy LOD on the source mesh: created assets, rebakes, and a LOD replaced by hand
    mesh_subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    add_lod = unreal.FoliageBakerScriptBakeOptions()
    add_lod.set_editor_property("mesh_output", enum_value(
        unreal.FoliageBakerScriptMeshOutput, "ADD_TO_SOURCE_MESH_LODS", "ADD_TO_SOURCE_MESH_LO_DS"))
    add_lod.set_editor_property("existing_assets", unreal.FoliageBakerScriptExistingAssets.UPDATE_EXISTING)
    lods_before = mesh_subsystem.get_lod_count(nanite_tree)
    entry = run_bake(lib, "BillboardClouds, Add To Source Mesh LODs", kinds["BillboardClouds"], add_lod)
    baked = entry["meshes"][0] if entry["meshes"] else {}
    check("Add LOD baked and appended one LOD",
          baked.get("succeeded") is True and mesh_subsystem.get_lod_count(nanite_tree) == lods_before + 1,
          (baked.get("report", "")[:300], mesh_subsystem.get_lod_count(nanite_tree)))
    check("Add LOD does not list the source mesh as a created asset",
          baked.get("created") and "SM_VerifyNaniteTree" not in baked["created"], baked.get("created"))
    slots_after_add = material_slot_names(nanite_tree)

    entry = run_bake(lib, "BillboardClouds, Add LOD again", kinds["BillboardClouds"], add_lod)
    check("a rebake reuses the LOD it generated",
          entry["meshes"][0]["succeeded"] and mesh_subsystem.get_lod_count(nanite_tree) == lods_before + 1,
          mesh_subsystem.get_lod_count(nanite_tree))
    check("a rebake leaves the material slots as they were",
          material_slot_names(nanite_tree) == slots_after_add, material_slot_names(nanite_tree))

    add_lod_new = unreal.FoliageBakerScriptBakeOptions()
    add_lod_new.set_editor_property("mesh_output", add_lod.get_editor_property("mesh_output"))
    add_lod_new.set_editor_property("existing_assets", unreal.FoliageBakerScriptExistingAssets.CREATE_NEW)
    entry = run_bake(lib, "BillboardClouds, Add LOD, Create New", kinds["BillboardClouds"], add_lod_new)
    slots_after_new = material_slot_names(nanite_tree)
    check("Create New into the reused LOD leaves no unused proxy material slot",
          entry["meshes"][0]["succeeded"] and mesh_subsystem.get_lod_count(nanite_tree) == lods_before + 1
          and len(slots_after_new) == len(slots_after_add) and slots_after_new != slots_after_add,
          (slots_after_add, slots_after_new))

    cube = unreal.load_asset("/Engine/BasicShapes/Cube")
    mesh_subsystem.set_lod_from_static_mesh(nanite_tree, lods_before, cube, 0, True)
    hand_made_triangles = nanite_tree.get_static_mesh_description(lods_before).get_triangle_count()
    entry = run_bake(lib, "BillboardClouds, Add LOD after the generated LOD was replaced by hand",
                     kinds["BillboardClouds"], add_lod)
    check("a LOD replaced by hand is kept and the bake adds a new LOD",
          entry["meshes"][0]["succeeded"] and mesh_subsystem.get_lod_count(nanite_tree) == lods_before + 2
          and nanite_tree.get_static_mesh_description(lods_before).get_triangle_count() == hand_made_triangles,
          (mesh_subsystem.get_lod_count(nanite_tree), hand_made_triangles,
           nanite_tree.get_static_mesh_description(lods_before).get_triangle_count()))

    # ---- a bake that fails partway puts back what it had already written
    check_failed_bake_is_rolled_back(lib, kinds, billboard, nanite_tree, options)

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
    if unreal.EditorAssetLibrary.does_directory_exist(WORK_FOLDER):
        unreal.EditorAssetLibrary.delete_directory(WORK_FOLDER)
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
