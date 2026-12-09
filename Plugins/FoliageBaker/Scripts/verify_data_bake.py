"""Drives the Foliage Baker Data Bake workflow through its script library.

Run with: UnrealEditor.exe <project> -ExecutePythonScript=<this file>

Works on copies of one of this project's demo trees and of its leaf material,
so no project asset is changed. Checks that leaf annotations are kept in the
leaf material and reused by another tree, and that the panel's values reach
Analyze Hierarchy, Resolve Leaves and Bake Wind Data. Writes a JSON report to
<project>/Saved/FoliageBakerVerify/data_bake_report.json after every phase,
deletes the copies, and quits the editor only when no package is left dirty.
"""
import json
import os
import re
import shutil
import struct
import traceback

import unreal

REPORT_PATH = os.path.join(
    unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()),
    "FoliageBakerVerify",
    "data_bake_report.json")
SOURCE_TREE = "/Game/Demo/BillboardClouds/SM_Londontree001"
LEAF_MATERIAL_NAME = "NewMaterial"
WORK_FOLDER = "/Game/__FoliageBakerVerify"
ANNOTATION_TAG = "FoliageBaker.LeafAnnotations"

report = {"checks": [], "steps": [], "notes": [], "error": None}


def flush_report():
    os.makedirs(os.path.dirname(REPORT_PATH), exist_ok=True)
    with open(REPORT_PATH, "w", encoding="utf-8") as report_file:
        json.dump(report, report_file, indent=1, ensure_ascii=False)


def check(name, ok, detail=""):
    report["checks"].append({"name": name, "ok": bool(ok), "detail": str(detail)[:1500]})


def note(**values):
    report["notes"].append({key: str(value)[:2000] for key, value in values.items()})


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


def as_float32(value):
    return struct.unpack("f", struct.pack("f", value))[0]


def island_triangles(island):
    uvs = list(get_prop(island, "triangle_u_vs", "triangle_uvs", "TriangleUVs"))
    return [uvs[index:index + 3] for index in range(0, len(uvs), 3)]


def centroid(triangle, weights=(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0)):
    return unreal.Vector2D(
        sum(weight * corner.x for weight, corner in zip(weights, triangle)),
        sum(weight * corner.y for weight, corner in zip(weights, triangle)))


def pick_points(island, tip_weights=(0.6, 0.2, 0.2)):
    """A PivotUV and a TipUV that both lie inside the island."""
    triangles = island_triangles(island)
    pivot = centroid(triangles[0])
    farthest = max(
        triangles,
        key=lambda triangle: (centroid(triangle).x - pivot.x) ** 2 + (centroid(triangle).y - pivot.y) ** 2)
    if farthest is triangles[0]:
        return pivot, centroid(triangles[0], tip_weights)
    return pivot, centroid(farthest)


def island_state(island):
    pivot = get_prop(island, "pivot_uv", "PivotUV")
    tip = get_prop(island, "tip_uv", "TipUV")
    return {
        "has_pivot": bool(get_prop(island, "has_pivot", "bHasPivot")),
        "has_tip": bool(get_prop(island, "has_tip", "bHasTip")),
        "pivot": (pivot.x, pivot.y),
        "tip": (tip.x, tip.y),
    }


def close(first, second, tolerance=1e-6):
    return abs(first[0] - second[0]) <= tolerance and abs(first[1] - second[1]) <= tolerance


def stored_annotations(material):
    """The annotation map stored in the leaf material, or {} when there is none."""
    text = str(unreal.EditorAssetLibrary.get_metadata_tag(material, ANNOTATION_TAG))
    if not text:
        return {}, text
    parsed = json.loads(text)
    return next(iter(parsed.values())), text


def step_result(label, result):
    mesh = get_prop(result, "static_mesh", "StaticMesh")
    entry = {
        "label": label,
        "mesh": mesh.get_name() if mesh else None,
        "succeeded": bool(get_prop(result, "succeeded", "bSucceeded")),
        "report": str(get_prop(result, "report", "Report")),
        "created": [asset.get_path_name() for asset in get_prop(result, "created_assets", "CreatedAssets") if asset],
    }
    report["steps"].append(entry)
    return entry


def dirty_package_names():
    dirty = list(unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages() or [])
    dirty += list(unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages() or [])
    return [package.get_name() for package in dirty]


def main():
    lib = unreal.FoliageBakerScriptLibrary
    assets = unreal.EditorAssetLibrary

    # ---- working copies: two trees that share one leaf material
    source_tree = unreal.load_asset(SOURCE_TREE)
    check("source tree loads", source_tree is not None)
    slots = list(source_tree.static_materials)
    slot_names = [slot.material_interface.get_name() if slot.material_interface else None for slot in slots]
    note(source_material_slots=slot_names)
    leaf_index = slot_names.index(LEAF_MATERIAL_NAME)
    source_leaf = slots[leaf_index].material_interface
    source_leaf_tag_before = str(assets.get_metadata_tag(source_leaf, ANNOTATION_TAG))

    leaf = assets.duplicate_asset(source_leaf.get_path_name(), WORK_FOLDER + "/M_VerifyLeaf")
    tree_a = assets.duplicate_asset(SOURCE_TREE, WORK_FOLDER + "/SM_VerifyTreeA")
    tree_b = assets.duplicate_asset(SOURCE_TREE, WORK_FOLDER + "/SM_VerifyTreeB")
    check("working copies created", leaf is not None and tree_a is not None and tree_b is not None)
    tree_a.set_material(leaf_index, leaf)
    tree_b.set_material(leaf_index, leaf)
    check("copied leaf material starts without annotations", stored_annotations(leaf)[0] == {})
    flush_report()

    # ---- the panel's settings object and source
    settings = lib.get_data_bake_settings()
    check("data bake settings identity", settings == lib.get_data_bake_settings(), settings.get_class().get_name())
    original_hierarchy = get_prop(settings, "pivot_hierarchy", "PivotHierarchy")
    original_voxel_resolution = get_prop(settings, "voxel_resolution", "VoxelResolution")
    note(original_hierarchy=original_hierarchy, original_voxel_resolution=original_voxel_resolution)

    check("null source is refused", lib.set_data_bake_source(None, 0) is False)
    check("source set", lib.set_data_bake_source(tree_a, 99) is True)
    check("panel shows the source mesh", get_prop(settings, "source_static_mesh", "SourceStaticMesh") == tree_a)
    check("LOD is clamped as the panel clamps it", get_prop(settings, "source_lod_index", "SourceLODIndex") == 7,
          get_prop(settings, "source_lod_index", "SourceLODIndex"))
    lib.set_data_bake_source(tree_a, 0)
    check("LOD 0 set", get_prop(settings, "source_lod_index", "SourceLODIndex") == 0)

    # ---- steps refuse to run while their button is disabled
    entry = step_result("analyze without a leaf material", lib.analyze_data_bake_hierarchy())
    check("analyze needs a leaf material", not entry["succeeded"] and "Leaf Material Section" in entry["report"], entry)
    entry = step_result("bake without a leaf material", lib.bake_wind_data())
    check("bake names the first missing requirement",
          not entry["succeeded"] and "Leaf Material Section" in entry["report"], entry)

    check("unknown material slot is refused", lib.select_data_bake_leaf_material(99) is False)
    check("leaf material selected", lib.select_data_bake_leaf_material(leaf_index) is True)
    entry = step_result("bake without an analysis", lib.bake_wind_data())
    check("bake needs an analysis", not entry["succeeded"] and "Analyze Hierarchy" in entry["report"], entry)
    islands = list(lib.get_data_bake_leaf_islands())
    note(island_count=len(islands), triangles_per_island=[len(island_triangles(island)) for island in islands][:40])
    check("leaf islands listed", len(islands) > 0, len(islands))
    check("no island is annotated yet",
          not any(island_state(island)["has_pivot"] or island_state(island)["has_tip"] for island in islands))
    flush_report()

    # ---- annotate every island; the annotations land in the leaf material
    points = [pick_points(island) for island in islands]
    stored = [lib.set_data_bake_leaf_annotation(index, pivot, tip) for index, (pivot, tip) in enumerate(points)]
    check("every island annotated", all(stored), stored)
    check("a point outside the island is refused",
          lib.set_data_bake_leaf_annotation(0, unreal.Vector2D(5.0, 5.0), unreal.Vector2D(6.0, 6.0)) is False)

    states = [island_state(island) for island in lib.get_data_bake_leaf_islands()]
    check("panel shows every annotation",
          all(state["has_pivot"] and state["has_tip"] for state in states))
    check("panel shows the values that were set",
          all(close(state["pivot"], (pivot.x, pivot.y)) and close(state["tip"], (tip.x, tip.y))
              for state, (pivot, tip) in zip(states, points)),
          states[:3])

    # ---- an annotation edit is one undo step; the last one stored a TipUV
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    last_pivot, last_tip = points[-1]
    unreal.SystemLibrary.execute_console_command(world, "TRANSACTION UNDO")
    undone = island_state(list(lib.get_data_bake_leaf_islands())[-1])
    check("undo takes back the last stored point", undone["has_pivot"] and not undone["has_tip"], undone)
    check("undo also changed what the material stores",
          str(unreal.EditorAssetLibrary.get_metadata_tag(leaf, ANNOTATION_TAG)).count('"bHasTip":true') == len(islands) - 1)
    unreal.SystemLibrary.execute_console_command(world, "TRANSACTION REDO")
    redone = island_state(list(lib.get_data_bake_leaf_islands())[-1])
    check("redo stores it again",
          redone["has_tip"] and close(redone["tip"], (last_tip.x, last_tip.y)), redone)

    in_material, raw_text = stored_annotations(leaf)
    note(stored_text_head=raw_text[:600], stored_text_length=len(raw_text))
    check("leaf material stores one entry per island", len(in_material) == len(islands), len(in_material))
    stored_pivots = set()
    for value in in_material.values():
        lowered = {key.lower(): item for key, item in value.items()}
        pivot_uv = {key.lower(): item for key, item in lowered["pivotuv"].items()}
        stored_pivots.add((pivot_uv["x"], pivot_uv["y"]))
    expected_pivots = {(as_float32(pivot.x), as_float32(pivot.y)) for pivot, _ in points}
    check("stored PivotUV values are the float values the panel holds, exactly",
          stored_pivots == expected_pivots, sorted(stored_pivots)[:3])
    check("island keys are 40-character SHA-1 text",
          all(re.fullmatch(r"[0-9A-Fa-f]{40}", key) for key in in_material), list(in_material)[:2])
    check("leaf material package is marked unsaved", leaf.get_outermost().get_name() in dirty_package_names())
    check("the project's own leaf material is untouched",
          str(assets.get_metadata_tag(source_leaf, ANNOTATION_TAG)) == source_leaf_tag_before)

    lib.clear_data_bake_leaf_annotation(0)
    check("clearing one island removes its entry", len(stored_annotations(leaf)[0]) == len(islands) - 1)
    check("panel shows the island cleared",
          not island_state(list(lib.get_data_bake_leaf_islands())[0])["has_pivot"])
    lib.set_data_bake_leaf_annotation(0, points[0][0], points[0][1])
    check("annotating it again restores the entry", len(stored_annotations(leaf)[0]) == len(islands))
    flush_report()

    # ---- another tree with the same leaf material picks the annotations up
    lib.set_data_bake_source(tree_b, 0)
    check("second tree starts with no section selected", len(lib.get_data_bake_leaf_islands()) == 0)
    lib.select_data_bake_leaf_material(leaf_index)
    states_b = [island_state(island) for island in lib.get_data_bake_leaf_islands()]
    check("second tree lists the same islands", len(states_b) == len(islands), len(states_b))
    check("second tree reuses every annotation without being annotated",
          all(state["has_pivot"] and state["has_tip"] for state in states_b)
          and all(close(state["pivot"], (pivot.x, pivot.y)) and close(state["tip"], (tip.x, tip.y))
                  for state, (pivot, tip) in zip(states_b, points)),
          states_b[:3])
    flush_report()

    # ---- Data Bake on the second tree; panel values must reach the analysis
    set_prop(settings, unreal.FoliageBakerPivotHierarchy.THREE_LEVELS, "pivot_hierarchy", "PivotHierarchy")
    set_prop(settings, 800, "voxel_resolution", "VoxelResolution")
    entry = step_result("analyze, 3 levels, voxel 800", lib.analyze_data_bake_hierarchy())
    check("analyze succeeded (3 levels)", entry["succeeded"], entry["report"][:400])
    check("analysis used the panel's mesh, LOD and leaf section",
          entry["mesh"] == "SM_VerifyTreeB" and "analyzed LOD 0" in entry["report"]
          and ("Leaf Material Section %d excluded" % leaf_index) in entry["report"], entry["report"][:400])
    check("analysis used Pivot Hierarchy = 3 Levels", "trunk -> branch -> leaf" in entry["report"])
    check("analysis used Voxel Resolution = 800", "Voxel resolution 800." in entry["report"])
    flush_report()

    set_prop(settings, unreal.FoliageBakerPivotHierarchy.FOUR_LEVELS, "pivot_hierarchy", "PivotHierarchy")
    set_prop(settings, 820, "voxel_resolution", "VoxelResolution")
    entry = step_result("analyze, 4 levels, voxel 820", lib.analyze_data_bake_hierarchy())
    check("analyze succeeded (4 levels)", entry["succeeded"], entry["report"][:400])
    check("analysis used Pivot Hierarchy = 4 Levels", "trunk -> primary branch -> subbranch -> leaf" in entry["report"])
    check("analysis used Voxel Resolution = 820", "Voxel resolution 820." in entry["report"])
    flush_report()

    entry = step_result("resolve leaves", lib.resolve_data_bake_leaves())
    resolved = re.search(r"(\d+) resolved UV-template instance", entry["report"])
    check("resolve succeeded with the reused annotations",
          entry["succeeded"] and resolved is not None and int(resolved.group(1)) > 0, entry["report"][:500])
    flush_report()

    entry = step_result("bake wind data", lib.bake_wind_data())
    created_names = [path.rsplit(".", 1)[-1] for path in entry["created"]]
    check("wind data baked", entry["succeeded"], entry["report"][:500])
    check("bake created the PivPos and PivAxis textures beside the mesh",
          len(entry["created"]) == 2 and all(path.startswith(WORK_FOLDER + "/") for path in entry["created"])
          and any(name.endswith("_PivPos") for name in created_names)
          and any(name.endswith("_PivAxis") for name in created_names), entry["created"])
    leaf_bones = re.search(r"\((\d+) trunk/branch, (\d+) leaf\)", entry["report"])
    check("bake wrote leaf bone records", leaf_bones is not None and int(leaf_bones.group(2)) > 0,
          leaf_bones.group(0) if leaf_bones else None)
    flush_report()

    # ---- a changed annotation makes Bake resolve again by itself
    moved_pivot, moved_tip = pick_points(islands[0], tip_weights=(0.2, 0.6, 0.2))
    check("annotation changed after resolve", lib.set_data_bake_leaf_annotation(0, moved_pivot, moved_tip) is True)
    entry = step_result("bake wind data after an annotation change", lib.bake_wind_data())
    check("bake resolves the changed annotations itself", entry["succeeded"], entry["report"][:300])
    flush_report()

    # ---- the annotations are in the saved material file and survive a reload
    check("leaf material saved", assets.save_loaded_asset(leaf, False))
    leaf_file = os.path.join(unreal.Paths.project_content_dir(), "__FoliageBakerVerify", "M_VerifyLeaf.uasset")
    with open(leaf_file, "rb") as saved_file:
        saved_bytes = saved_file.read()
    first_key = next(iter(stored_annotations(leaf)[0]))
    check("saved material file holds the annotation tag and an island key",
          ANNOTATION_TAG.encode("ascii") in saved_bytes
          and (first_key.encode("ascii") in saved_bytes or first_key.encode("utf-16-le") in saved_bytes),
          len(saved_bytes))
    flush_report()

    try:
        reload_result = unreal.EditorLoadingAndSavingUtils.reload_packages(
            [leaf.get_outermost()], unreal.ReloadPackagesInteractionMode.ASSUME_POSITIVE)
        note(reload_result=reload_result)
        leaf = unreal.load_asset(WORK_FOLDER + "/M_VerifyLeaf")
        lib.set_data_bake_source(tree_a, 0)
        lib.select_data_bake_leaf_material(leaf_index)
        states_reloaded = [island_state(island) for island in lib.get_data_bake_leaf_islands()]
        check("annotations read back after the material was reloaded from disk",
              len(states_reloaded) == len(islands)
              and all(state["has_pivot"] and state["has_tip"] for state in states_reloaded),
              states_reloaded[:2])
    except Exception:
        note(reload_error=traceback.format_exc())
    flush_report()

    # ---- clearing every island removes the stored value
    lib.set_data_bake_source(tree_a, 0)
    lib.select_data_bake_leaf_material(leaf_index)
    for index in range(len(lib.get_data_bake_leaf_islands())):
        lib.clear_data_bake_leaf_annotation(index)
    check("clearing every island removes the tag from the material",
          str(assets.get_metadata_tag(leaf, ANNOTATION_TAG)) == "")

    set_prop(settings, original_hierarchy, "pivot_hierarchy", "PivotHierarchy")
    set_prop(settings, original_voxel_resolution, "voxel_resolution", "VoxelResolution")


def cleanup():
    if unreal.EditorAssetLibrary.does_directory_exist(WORK_FOLDER):
        unreal.EditorAssetLibrary.delete_directory(WORK_FOLDER)
    work_dir = os.path.join(unreal.Paths.project_content_dir(), "__FoliageBakerVerify")
    if os.path.isdir(work_dir):
        report["notes"].append({"leftover_files_removed": str(os.listdir(work_dir))})
        shutil.rmtree(work_dir, ignore_errors=True)
    report["work_folder_on_disk_after_cleanup"] = os.path.isdir(work_dir)
    report["dirty_packages_after_cleanup"] = dirty_package_names()
    return not report["dirty_packages_after_cleanup"]


try:
    main()
except Exception:
    report["error"] = traceback.format_exc()
flush_report()

clean = False
try:
    clean = cleanup()
except Exception:
    report["cleanup_error"] = traceback.format_exc()

report["quit"] = clean
flush_report()

if clean:
    unreal.SystemLibrary.quit_editor()
