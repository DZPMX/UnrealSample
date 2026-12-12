"""Import the Blender-built wooden figure and its training dummy into the Character3C plugin and make the figure the
default pawn.

Run inside the Unreal Editor after build_wooden_figure.py has written WoodenFigure.fbx, WoodenShield.fbx and
WoodenDummy.fbx:
    UnrealEditor.exe <project> -ExecutePythonScript="<this file>"
Requires the VibeUE editor plugin (state machine and skeleton services) and the input actions in
/Character3C/Input. Refuses to run when its target folder already contains assets (delete
/Character3C/WoodenFigure to reimport). Existing Blueprints are updated in place, so components and settings
added to them elsewhere (such as the figure's LocalWind motors) are kept. The import opens each locomotion blend
space's editor while setting its samples (see create_direction_blend_space), so it needs the full editor, not a
commandlet. Writes a JSON report next to this file.

The FBX is in centimetres (Blender unit scale 0.01), so it imports without unit conversion.
"""
import json
import math

import unreal

FBX_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/WoodenFigure.fbx"
SHIELD_FBX_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/WoodenShield.fbx"
DUMMY_FBX_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/WoodenDummy.fbx"
TIMINGS_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/WoodenFigure_timings.json"  # written by build_wooden_figure.py
DASH_SPEED_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/WoodenFigure_DashSpeed.csv"  # written by build_wooden_figure.py
REPORT_PATH = "G:/UnrealSample/SourceArt/WoodenFigure/import_report.json"

FIGURE_DIR = "/Character3C/WoodenFigure"
ANIMATION_DIR = f"{FIGURE_DIR}/Animations"
MONTAGE_DIR = f"{FIGURE_DIR}/Montages"
BLUEPRINT_DIR = "/Character3C/Blueprints"
FIGURE_BLUEPRINT = "BP_WoodenFigure"
THROWN_SHIELD_BLUEPRINT = "BP_WoodenThrownShield"
DUMMY_BLUEPRINT = "BP_WoodenDummy"
GAME_MODE_PATH = "/Character3C/Blueprints/BP_SwordShieldGameMode"
INPUT_DIR = "/Character3C/Input"

# Must match build_wooden_figure.py: the body is 128 cm tall, 64 cm wide, with its origin at the bottom.
CAPSULE_HALF_HEIGHT = 64.0
CAPSULE_RADIUS = 32.0

# Locked-on locomotion: each gait's loop toward each heading, as the suffix of its name and its MoveDirection
# (degrees from the facing, as USwordShieldAnimInstance sets it). Backward sits at both ends of the wrapping axis.
LOCOMOTION_GAITS = ["Walk", "Run"]
LOCOMOTION_DIRECTIONS = [("Backward", -180.0), ("Left", -90.0), ("", 0.0), ("Right", 90.0), ("Backward", 180.0)]
DIRECTION_AXIS_NAME = "MoveDirection"  # the USwordShieldAnimInstance property the blend spaces are driven by
DIRECTIONAL_DASHES = ["DashBackward", "DashLeft", "DashRight"]
ANIMATIONS = ["Idle", "Walk", "Run", "WalkBackward", "WalkLeft", "WalkRight", "RunBackward", "RunLeft", "RunRight",
              "Attack1", "Attack2", "Attack3", "Attack4", "Charge", "SpinAttack", "Whirlwind",
              "ShieldThrow", "ShieldRecall", "Dash", *DIRECTIONAL_DASHES, "Plunge"]
LIGHT_ATTACKS = ["Attack1", "Attack2", "Attack3", "Attack4"]  # combo order
SHIELD_RELEASE_TRACK = "ShieldRelease"
SHIELD_CATCH_SECTION = "Catch"  # matches ASwordShieldCharacter::ShieldCatchSectionName
# Match ASwordShieldCharacter::ShieldRaiseSectionName, ShieldAimingSectionName and ShieldThrowSectionName.
SHIELD_RAISE_SECTION = "Raise"
SHIELD_AIMING_SECTION = "Aiming"
SHIELD_THROW_SECTION = "Throw"
# The plunge's sections, as build_wooden_figure.py times them; the land section matches
# ASwordShieldCharacter::PlungeLandSectionName.
PLUNGE_START_SECTION = "Start"
PLUNGE_FALLING_SECTION = "Falling"
PLUNGE_LAND_SECTION = "Land"
# Every figure animation is compressed with a copy of the engine's default ACL settings in which all bones are measured
# at the virtual vertex distance ACL already uses for socket and key end-effector bones (here the hands). At the default
# 3 cm for other bones, ACL stores the body's slow idle sway as steps, and the LocalWind motor on the body sits up to a
# metre from that bone, so each step becomes a sudden move that injects a pulse of wind.
DEFAULT_BONE_COMPRESSION_SETTINGS = "/ACLPlugin/ACLAnimBoneCompressionSettings"
BONE_COMPRESSION_SETTINGS = "ABCS_WoodenFigure"
# Must match build_wooden_figure.py: 30 fps keyed twice a frame (FPS * KEYS_PER_FRAME).
ANIMATION_SAMPLE_RATE = 60
CANCEL_WINDOW_TRACK = "CancelWindow"
WHIRLWIND_LOOP_SECTION = "Default"
# Montage blend times (blend in, blend out) in seconds. Hits 2-4 start from the previous hit's hold pose,
# so they blend in quickly to keep their short wind-ups.
MONTAGE_BLENDS = {"Attack1": (0.1, 0.2), "Attack2": (0.08, 0.2), "Attack3": (0.08, 0.2), "Attack4": (0.08, 0.25),
                  "Charge": (0.15, 0.2), "SpinAttack": (0.05, 0.25), "Whirlwind": (0.2, 0.25),
                  "ShieldThrow": (0.1, 0.2), "ShieldRecall": (0.12, 0.2), "Dash": (0.05, 0.1),
                  **{name: (0.05, 0.1) for name in DIRECTIONAL_DASHES}, "Plunge": (0.08, 0.2)}
WALK_SPEED_THRESHOLD = 10.0   # cm/s
RUN_SPEED_THRESHOLD = 350.0   # cm/s; the default maximum walk speed is 500

# Matches DUMMY_ARM_HEIGHT in build_wooden_figure.py: the dummy is locked on to at its arms.
DUMMY_LOCK_ON_HEIGHT = 104.0  # cm above its pivot

# Leaning into turns (degrees of roll per degree/second of yaw, capped), as in the reference demo.
MAX_TURN_LEAN_ANGLE = 20.0
TURN_LEAN_PER_YAW_SPEED = 0.08
TURN_LEAN_INTERP_SPEED = 8.0

WOOD_COLOR = unreal.LinearColor(0.55, 0.30, 0.13, 1.0)  # linear; about sRGB (195, 150, 100), a warm tan wood
WOOD_ROUGHNESS = 0.65

CHARACTER_INPUT_PROPERTIES = {
    "move_action": "IA_Move",
    "look_action": "IA_Look",
    "jump_action": "IA_Jump",
    "light_attack_action": "IA_LightAttack",
    "whirlwind_action": "IA_Whirlwind",
    "dash_action": "IA_Dash",
    "shield_throw_action": "IA_ShieldThrow",
    "lock_on_action": "IA_LockOn",
    "camera_zoom_action": "IA_CameraZoom",
}

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
asset_library = unreal.EditorAssetLibrary
report = {"errors": []}


def record_error(message):
    unreal.log_error(f"[WoodenFigure] {message}")
    report["errors"].append(message)


def vector_list(vector):
    return [round(vector.x, 2), round(vector.y, 2), round(vector.z, 2)]


def import_fbx():
    options = unreal.FbxImportUI()
    options.import_mesh = True
    options.import_as_skeletal = True
    options.import_animations = True
    options.import_materials = False
    options.import_textures = False
    options.create_physics_asset = False
    options.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    options.original_import_type = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    options.anim_sequence_import_data.set_editor_property(
        "animation_length", unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME)
    options.anim_sequence_import_data.set_editor_property("use_default_sample_rate", False)
    options.anim_sequence_import_data.set_editor_property("custom_sample_rate", ANIMATION_SAMPLE_RATE)
    task = unreal.AssetImportTask()
    task.filename = FBX_PATH
    task.destination_path = FIGURE_DIR
    task.destination_name = "SK_WoodenFigure"
    task.automated = True
    task.save = False
    task.options = options
    task.factory = unreal.FbxFactory()
    asset_tools.import_asset_tasks([task])
    return unreal.load_asset(f"{FIGURE_DIR}/SK_WoodenFigure")


def collect_animations():
    """Rename the imported takes (named after the Blender actions) to A_WoodenFigure_<Action>."""
    sequences = {}
    for path in asset_library.list_assets(FIGURE_DIR, recursive=False):
        asset = unreal.load_asset(path)
        if not isinstance(asset, unreal.AnimSequence):
            continue
        name = asset.get_name()
        action = next((a for a in ANIMATIONS if name.endswith(f"_{a}")), None)
        if action is None:
            record_error(f"unexpected animation take {name}")
            continue
        target = f"{ANIMATION_DIR}/A_WoodenFigure_{action}"
        if asset_library.rename_asset(asset.get_path_name().split(".")[0], target):
            sequences[action] = unreal.load_asset(target)
    for action in ANIMATIONS:
        if action not in sequences:
            record_error(f"animation {action} missing after import")
    report["animation_lengths"] = {a: round(s.get_play_length(), 3) for a, s in sequences.items()}
    return sequences


def apply_bone_compression(sequences):
    """Compress the sequences with the default ACL settings, measuring every bone at the socket bones' distance."""
    settings = asset_library.duplicate_asset(DEFAULT_BONE_COMPRESSION_SETTINGS, f"{ANIMATION_DIR}/{BONE_COMPRESSION_SETTINGS}")
    for codec in settings.get_editor_property("codecs"):
        # Python does not expose the ACL codec's options under snake_case names; they are set by their C++ names.
        codec.set_editor_property("DefaultVirtualVertexDistance", codec.get_editor_property("SafeVirtualVertexDistance"))
    for sequence in sequences.values():
        # Set as an edited property, as the Details panel does, so the sequence recompresses with the new settings.
        sequence.set_editor_property("bone_compression_settings", settings)


def import_static_mesh(fbx_path, asset_name, material):
    """A static mesh from an FBX exported with the figure's axis settings, with the wood material."""
    options = unreal.FbxImportUI()
    options.import_mesh = True
    options.import_as_skeletal = False
    options.import_animations = False
    options.import_materials = False
    options.import_textures = False
    options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    options.original_import_type = unreal.FBXImportType.FBXIT_STATIC_MESH
    options.static_mesh_import_data.set_editor_property("auto_generate_collision", False)
    options.static_mesh_import_data.set_editor_property("combine_meshes", True)
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = FIGURE_DIR
    task.destination_name = asset_name
    task.automated = True
    task.save = False
    task.options = options
    task.factory = unreal.FbxFactory()
    asset_tools.import_asset_tasks([task])
    mesh = unreal.load_asset(f"{FIGURE_DIR}/{asset_name}")
    if mesh is None:
        record_error(f"{asset_name} import failed")
        return None
    mesh.set_material(0, material)
    return mesh


def import_shield_mesh(material):
    """The thrown shield's static mesh: the shield alone, pivot at its center, in the skeletal mesh's axes."""
    mesh = import_static_mesh(SHIELD_FBX_PATH, "SM_WoodenShield", material)
    if mesh is None:
        return None
    # Expected: half the shield's thickness (X), width (Y) and height (Z), as in the skeletal mesh.
    report["shield_mesh_extent_cm"] = vector_list(mesh.get_bounds().box_extent)
    return mesh


def create_material():
    material = asset_tools.create_asset("M_WoodenFigure", FIGURE_DIR, unreal.Material, unreal.MaterialFactoryNew())
    library = unreal.MaterialEditingLibrary
    color = library.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, 0)
    color.set_editor_property("constant", WOOD_COLOR)
    library.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    roughness = library.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 200)
    roughness.set_editor_property("r", WOOD_ROUGHNESS)
    library.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
    material.set_editor_property("used_with_skeletal_mesh", True)
    library.recompile_material(material)
    return material


def assign_material(mesh, material):
    # Struct elements read from an Unreal array are copies, so the edited slots are written back as a new list.
    slots = []
    for slot in mesh.get_editor_property("materials"):
        slot.set_editor_property("material_interface", material)
        slots.append(slot)
    mesh.set_editor_property("materials", slots)


def inspect_skeleton(mesh):
    """Report the reference pose and derive the mesh yaw that turns the figure's front to +X."""
    path = mesh.get_path_name().split(".")[0]
    bones = {}
    for bone in ("root", "body", "shield_hand", "sword_hand"):
        transform = unreal.SkeletonService.get_bone_transform(path, bone, True)
        bones[bone] = {"location": vector_list(transform.translation), "scale": vector_list(transform.scale3d)}
    report["bones_component_space"] = bones
    report["bounds_cm"] = vector_list(mesh.get_bounds().box_extent * 2.0)

    # The sword is modelled in front of the body, so in the reference pose the sword hand's horizontal offset
    # points mostly forward.
    front = unreal.SkeletonService.get_bone_transform(path, "sword_hand", True).translation
    front_yaw = math.degrees(math.atan2(front.y, front.x))
    mesh_yaw = round(-front_yaw / 90.0) * 90.0
    report["mesh_yaw"] = mesh_yaw
    return mesh_yaw


def create_montage(action, sequence):
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property("source_animation", sequence)
    montage = asset_tools.create_asset(f"AM_WoodenFigure_{action}", MONTAGE_DIR, unreal.AnimMontage, factory)
    path = f"{MONTAGE_DIR}/AM_WoodenFigure_{action}"
    blend_in, blend_out = MONTAGE_BLENDS[action]
    unreal.AnimMontageService.set_blend_in(path, blend_in)
    unreal.AnimMontageService.set_blend_out(path, blend_out)
    return montage, path


def add_cancel_window(montage, start):
    """An Action Cancel Window from start (seconds) to the end of the montage."""
    unreal.AnimationLibrary.add_animation_notify_track(montage, CANCEL_WINDOW_TRACK)
    unreal.AnimationLibrary.add_animation_notify_state_event(
        montage, CANCEL_WINDOW_TRACK, start, montage.get_play_length() - start, unreal.AnimNotifyState_ActionCancelWindow)


def create_montages(sequences, timings):
    service = unreal.AnimMontageService
    montages = {}

    for action in LIGHT_ATTACKS:
        montage, _ = create_montage(action, sequences[action])
        add_cancel_window(montage, timings["cancel_window_start"][action])
        montages[action] = montage

    # Charge: the draw-back leads into the charging loop; the charging and charged loops are each linked to themselves.
    montage, path = create_montage("Charge", sequences["Charge"])
    sections = timings["charge_sections"]
    if not service.rename_section(path, "Default", "Enter"):
        record_error("charge montage: renaming the default section failed")
    for section in ("Charging", "Charged"):
        if not service.add_section(path, section, sections[section]):
            record_error(f"charge montage: adding section {section} failed")
    for section, next_section in (("Enter", "Charging"), ("Charging", "Charging"), ("Charged", "Charged")):
        if not service.set_next_section(path, section, next_section):
            record_error(f"charge montage: linking section {section} to {next_section} failed")
    montages["Charge"] = montage

    montages["SpinAttack"], _ = create_montage("SpinAttack", sequences["SpinAttack"])

    montage, path = create_montage("Whirlwind", sequences["Whirlwind"])
    if not service.set_next_section(path, WHIRLWIND_LOOP_SECTION, WHIRLWIND_LOOP_SECTION):
        record_error("whirlwind montage: looping the default section failed")
    montages["Whirlwind"] = montage

    # Shield throw: the raise leads into the aiming loop; the character goes on to the throw section when the
    # throw input is released. The shield leaves the hand at the release notify; the cancel window covers the recovery.
    montage, path = create_montage("ShieldThrow", sequences["ShieldThrow"])
    throw = timings["shield_throw"]
    if not service.rename_section(path, "Default", SHIELD_RAISE_SECTION):
        record_error("shield throw montage: renaming the default section failed")
    for section in (SHIELD_AIMING_SECTION, SHIELD_THROW_SECTION):
        if not service.add_section(path, section, throw["sections"][section]):
            record_error(f"shield throw montage: adding section {section} failed")
    for section, next_section in ((SHIELD_RAISE_SECTION, SHIELD_AIMING_SECTION), (SHIELD_AIMING_SECTION, SHIELD_AIMING_SECTION)):
        if not service.set_next_section(path, section, next_section):
            record_error(f"shield throw montage: linking section {section} to {next_section} failed")
    unreal.AnimationLibrary.add_animation_notify_track(montage, SHIELD_RELEASE_TRACK)
    unreal.AnimationLibrary.add_animation_notify_event(
        montage, SHIELD_RELEASE_TRACK, throw["release"], unreal.AnimNotify_ShieldRelease)
    add_cancel_window(montage, throw["cancel_window_start"])
    montages["ShieldThrow"] = montage

    # Shield recall: the reach leads into the waiting loop; the character jumps to the catch when the shield arrives.
    montage, path = create_montage("ShieldRecall", sequences["ShieldRecall"])
    recall = timings["shield_recall"]
    if not service.rename_section(path, "Default", "Reach"):
        record_error("shield recall montage: renaming the default section failed")
    for section in ("Waiting", SHIELD_CATCH_SECTION):
        if not service.add_section(path, section, recall["sections"][section]):
            record_error(f"shield recall montage: adding section {section} failed")
    for section, next_section in (("Reach", "Waiting"), ("Waiting", "Waiting")):
        if not service.set_next_section(path, section, next_section):
            record_error(f"shield recall montage: linking section {section} to {next_section} failed")
    add_cancel_window(montage, recall["cancel_window_start"])
    montages["ShieldRecall"] = montage

    montages["Dash"], _ = create_montage("Dash", sequences["Dash"])
    for name in DIRECTIONAL_DASHES:
        montages[name], _ = create_montage(name, sequences[name])

    # Plunge: the start (played while rising to a stop) leads into the falling loop; the character jumps to the
    # land section when it lands. The cancel window covers the land section's recovery.
    montage, path = create_montage("Plunge", sequences["Plunge"])
    plunge = timings["plunge"]
    if not service.rename_section(path, "Default", PLUNGE_START_SECTION):
        record_error("plunge montage: renaming the default section failed")
    for section in (PLUNGE_FALLING_SECTION, PLUNGE_LAND_SECTION):
        if not service.add_section(path, section, plunge["sections"][section]):
            record_error(f"plunge montage: adding section {section} failed")
    for section, next_section in ((PLUNGE_START_SECTION, PLUNGE_FALLING_SECTION),
                                  (PLUNGE_FALLING_SECTION, PLUNGE_FALLING_SECTION)):
        if not service.set_next_section(path, section, next_section):
            record_error(f"plunge montage: linking section {section} to {next_section} failed")
    add_cancel_window(montage, plunge["cancel_window_start"])
    montages["Plunge"] = montage

    report["montages"] = {name: {"length": round(m.get_play_length(), 3),
                                 "sections": [str(s.section_name) for s in service.list_sections(m.get_path_name().split(".")[0])]}
                          for name, m in montages.items()}
    return montages


def import_dash_speed_curve():
    """The dash speed curve (multiple of the sprint speed over the dash's normalized time), keyed linearly from the CSV."""
    factory = unreal.CSVImportFactory()
    settings = factory.get_editor_property("automated_import_settings")
    settings.set_editor_property("import_type", unreal.CSVImportType.ECSV_CURVE_FLOAT)
    factory.set_editor_property("automated_import_settings", settings)
    task = unreal.AssetImportTask()
    task.filename = DASH_SPEED_PATH
    task.destination_path = FIGURE_DIR
    task.destination_name = "C_WoodenFigure_DashSpeed"
    task.automated = True
    task.save = False
    task.factory = factory
    asset_tools.import_asset_tasks([task])
    curve = unreal.load_asset(f"{FIGURE_DIR}/C_WoodenFigure_DashSpeed")
    if not isinstance(curve, unreal.CurveFloat):
        record_error("dash speed curve import failed")
        return None
    report["dash_speed"] = {f"{t:.1f}": round(curve.get_float_value(t), 3) for t in (0.0, 0.2, 0.4, 0.6, 0.8, 1.0)}
    return curve


def create_direction_blend_space(gait, mesh, sequences):
    """BS_WoodenFigure_<gait>: the gait's loops by MoveDirection, wrapping around behind the figure."""
    factory = unreal.BlendSpaceFactory1D()
    factory.set_editor_property("target_skeleton", mesh.get_editor_property("skeleton"))
    factory.set_editor_property("preview_skeletal_mesh", mesh)
    blend_space = asset_tools.create_asset(f"BS_WoodenFigure_{gait}", ANIMATION_DIR, unreal.BlendSpace1D, factory)

    parameters = blend_space.get_editor_property("blend_parameters")
    axis = parameters[0]
    axis.set_editor_property("display_name", DIRECTION_AXIS_NAME)
    axis.set_editor_property("min", LOCOMOTION_DIRECTIONS[0][1])
    axis.set_editor_property("max", LOCOMOTION_DIRECTIONS[-1][1])
    axis.set_editor_property("grid_num", len(LOCOMOTION_DIRECTIONS) - 1)
    axis.set_editor_property("snap_to_grid", True)
    axis.set_editor_property("wrap_input", True)
    parameters[0] = axis
    blend_space.set_editor_property("blend_parameters", parameters)

    samples = []
    for suffix, direction in LOCOMOTION_DIRECTIONS:
        sample = unreal.BlendSample()
        sample.set_editor_property("animation", sequences[gait + suffix])
        sample.set_editor_property("sample_value", unreal.Vector(direction, 0.0, 0.0))
        samples.append(sample)
    # Scripts cannot call UBlendSpace::ValidateSampleData and ResampleData, which build the data the blend space
    # plays from; its editor calls both whenever the blend space changes while the editor is open.
    editors = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
    editors.open_editor_for_assets([blend_space])
    blend_space.set_editor_property("sample_data", samples)
    editors.close_all_editors_for_asset(blend_space)

    report.setdefault("blend_spaces", {})[gait] = [
        (round(s.get_editor_property("sample_value").x), s.get_editor_property("animation").get_name())
        for s in blend_space.get_editor_property("sample_data")]
    return blend_space


def create_animation_blueprint(mesh, sequences, blend_spaces):
    factory = unreal.AnimBlueprintFactory()
    factory.set_editor_property("target_skeleton", mesh.get_editor_property("skeleton"))
    factory.set_editor_property("parent_class", unreal.SwordShieldAnimInstance)
    factory.set_editor_property("preview_skeletal_mesh", mesh)
    blueprint = asset_tools.create_asset("ABP_WoodenFigure", FIGURE_DIR, unreal.AnimBlueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)

    def speed_rule(op, value):
        return {"type": "comparison", "variable": "GroundSpeed", "op": op, "value": value}

    spec = {
        "states": [
            {"name": "Idle", "animation": f"{ANIMATION_DIR}/A_WoodenFigure_Idle", "loop": True, "pos": [0, 0]},
            {"name": "Walk", "pos": [300, 0]},
            {"name": "Run", "pos": [600, 0]},
        ],
        "transitions": [
            {"from": "Idle", "to": "Walk", "rule": speed_rule("greater", WALK_SPEED_THRESHOLD)},
            {"from": "Walk", "to": "Idle", "rule": speed_rule("less_equal", WALK_SPEED_THRESHOLD)},
            {"from": "Walk", "to": "Run", "rule": speed_rule("greater", RUN_SPEED_THRESHOLD)},
            {"from": "Run", "to": "Walk", "rule": speed_rule("less_equal", RUN_SPEED_THRESHOLD)},
        ],
        "entry": "Idle",
    }
    path = f"{FIGURE_DIR}/ABP_WoodenFigure"
    graph = unreal.AnimGraphService
    report["state_machine"] = graph.build_state_machine(path, "Locomotion", json.dumps(spec), 0.0, 0.0)
    # Walk and Run each play their gait's blend space at MoveDirection.
    for gait in LOCOMOTION_GAITS:
        player = graph.add_blend_space_player(path, gait, blend_spaces[gait].get_path_name().split(".")[0], 0.0, 0.0)
        result = graph.get_output_pose_node_id(path, gait)
        direction = unreal.BlueprintService.add_get_variable_node(path, gait, DIRECTION_AXIS_NAME, -300.0, 60.0)
        if not (player and result and direction
                and graph.connect_anim_nodes(path, gait, player, "Pose", result, "Result")
                and unreal.BlueprintService.connect_nodes(path, gait, direction, DIRECTION_AXIS_NAME, player, "X")):
            record_error(f"{gait} state blend space wiring failed")
    # VibeUE reports the node's full title, whose first line is the machine name.
    machines = [m for m in graph.list_state_machines(path) if m.machine_name.splitlines()[0] == "Locomotion"]
    # Montages play through the default slot, placed after the locomotion state machine.
    slot_id = graph.add_slot_node(path, "AnimGraph", "DefaultSlot", 300.0, 0.0)
    if not machines or not slot_id:
        record_error("locomotion state machine or slot node missing")
    elif not graph.connect_anim_nodes(path, "AnimGraph", machines[0].node_id, "Pose", slot_id, "Source"):
        record_error("state machine to slot connection failed")
    elif not graph.connect_to_output_pose(path, "AnimGraph", slot_id, "Pose"):
        record_error("slot to output pose connection failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    report["state_machine_validation"] = str(graph.validate_state_machine(path, "Locomotion"))
    return blueprint


def find_or_create_blueprint(name, parent_class):
    """The existing Blueprint, to update in place, or a new one."""
    path = f"{BLUEPRINT_DIR}/{name}"
    if asset_library.does_asset_exist(path):
        return unreal.load_asset(path)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    return asset_tools.create_asset(name, BLUEPRINT_DIR, unreal.Blueprint, factory)


def create_thrown_shield_blueprint(shield_mesh):
    blueprint = find_or_create_blueprint(THROWN_SHIELD_BLUEPRINT, unreal.SwordShieldThrownShield)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    defaults = unreal.get_default_object(blueprint.generated_class())
    defaults.get_editor_property("shield_mesh").set_static_mesh(shield_mesh)
    blueprint.modify()
    return blueprint


def create_dummy_blueprint(dummy_mesh):
    """The training dummy: its mesh, and its lock-on point at its arms."""
    dummy_mesh.get_editor_property("body_setup").set_editor_property(
        "collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    blueprint = find_or_create_blueprint(DUMMY_BLUEPRINT, unreal.SwordShieldTrainingDummy)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    defaults = unreal.get_default_object(blueprint.generated_class())
    defaults.get_editor_property("dummy_mesh").set_static_mesh(dummy_mesh)
    defaults.get_editor_property("lock_on_target").set_editor_property(
        "relative_location", unreal.Vector(0.0, 0.0, DUMMY_LOCK_ON_HEIGHT))
    blueprint.modify()
    report["dummy_mesh_extent_cm"] = vector_list(dummy_mesh.get_bounds().box_extent)
    return blueprint


def create_figure_blueprint(mesh, anim_blueprint, mesh_yaw, montages, timings, dash_speed_curve, thrown_shield_blueprint):
    blueprint = find_or_create_blueprint(FIGURE_BLUEPRINT, unreal.SwordShieldCharacter)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    defaults = unreal.get_default_object(blueprint.generated_class())

    for property_name, action_name in CHARACTER_INPUT_PROPERTIES.items():
        defaults.set_editor_property(property_name, unreal.load_asset(f"{INPUT_DIR}/{action_name}"))
    defaults.set_editor_property("max_turn_lean_angle", MAX_TURN_LEAN_ANGLE)
    defaults.set_editor_property("turn_lean_per_yaw_speed", TURN_LEAN_PER_YAW_SPEED)
    defaults.set_editor_property("turn_lean_interp_speed", TURN_LEAN_INTERP_SPEED)
    defaults.set_editor_property("light_attack_montages", [montages[a] for a in LIGHT_ATTACKS])
    defaults.set_editor_property("charge_montage", montages["Charge"])
    defaults.set_editor_property("charging_section_name", "Charging")
    defaults.set_editor_property("charged_section_name", "Charged")
    defaults.set_editor_property("spin_attack_montage", montages["SpinAttack"])
    defaults.set_editor_property("whirlwind_montage", montages["Whirlwind"])
    defaults.set_editor_property("whirlwind_loop_section_name", WHIRLWIND_LOOP_SECTION)
    defaults.set_editor_property("shield_throw_montage", montages["ShieldThrow"])
    defaults.set_editor_property("shield_recall_montage", montages["ShieldRecall"])
    defaults.set_editor_property("shield_catch_section_name", SHIELD_CATCH_SECTION)
    defaults.set_editor_property("dash_montage", montages["Dash"])
    defaults.set_editor_property("dash_backward_montage", montages["DashBackward"])
    defaults.set_editor_property("dash_left_montage", montages["DashLeft"])
    defaults.set_editor_property("dash_right_montage", montages["DashRight"])
    defaults.set_editor_property("dash_speed_curve", dash_speed_curve)
    defaults.set_editor_property("thrown_shield_class", thrown_shield_blueprint.generated_class())
    defaults.set_editor_property("plunge_montage", montages["Plunge"])
    defaults.set_editor_property("plunge_land_section_name", PLUNGE_LAND_SECTION)
    # The character hangs while the montage plays its start section.
    defaults.set_editor_property("plunge_hang_time", timings["plunge"]["sections"][PLUNGE_FALLING_SECTION])
    defaults.set_editor_property("plunge_strike_time", timings["plunge"]["strike_time"])

    defaults.get_editor_property("capsule_component").set_capsule_size(CAPSULE_RADIUS, CAPSULE_HALF_HEIGHT)
    mesh_component = defaults.get_editor_property("mesh")
    mesh_component.set_skeletal_mesh_asset(mesh)
    mesh_component.set_editor_property("anim_class", anim_blueprint.generated_class())
    mesh_component.set_editor_property("relative_location", unreal.Vector(0.0, 0.0, -CAPSULE_HALF_HEIGHT))
    mesh_component.set_editor_property("relative_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=mesh_yaw))
    blueprint.modify()
    return blueprint


def configure_game_mode(figure_blueprint):
    game_mode = unreal.load_asset(GAME_MODE_PATH)
    game_mode_defaults = unreal.get_default_object(game_mode.generated_class())
    game_mode_defaults.set_editor_property("default_pawn_class", figure_blueprint.generated_class())
    game_mode_defaults.set_editor_property("hud_class", unreal.SwordShieldHUD.static_class())
    game_mode.modify()
    return game_mode


def main():
    if asset_library.does_directory_exist(FIGURE_DIR) and asset_library.list_assets(FIGURE_DIR, recursive=True):
        unreal.log_error(f"[WoodenFigure] {FIGURE_DIR} already contains assets; nothing was imported.")
        return
    mesh = import_fbx()
    if mesh is None:
        record_error("skeletal mesh import failed")
    else:
        sequences = collect_animations()
        apply_bone_compression(sequences)
        material = create_material()
        assign_material(mesh, material)
        shield_mesh = import_shield_mesh(material)
        dummy_mesh = import_static_mesh(DUMMY_FBX_PATH, "SM_WoodenDummy", material)
        mesh_yaw = inspect_skeleton(mesh)
        with open(TIMINGS_PATH, encoding="utf-8") as stream:
            timings = json.load(stream)
        montages = create_montages(sequences, timings)
        dash_speed_curve = import_dash_speed_curve()
        blend_spaces = {gait: create_direction_blend_space(gait, mesh, sequences) for gait in LOCOMOTION_GAITS}
        anim_blueprint = create_animation_blueprint(mesh, sequences, blend_spaces)
        thrown_shield = create_thrown_shield_blueprint(shield_mesh)
        dummy = create_dummy_blueprint(dummy_mesh)
        figure = create_figure_blueprint(mesh, anim_blueprint, mesh_yaw, montages, timings, dash_speed_curve, thrown_shield)
        game_mode = configure_game_mode(figure)
        for asset in (thrown_shield, dummy, figure, game_mode):
            asset_library.save_loaded_asset(asset, only_if_is_dirty=False)
        asset_library.save_directory(FIGURE_DIR, only_if_is_dirty=False, recursive=True)

    with open(REPORT_PATH, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2, default=str)
    unreal.log(f"[WoodenFigure] Import finished with {len(report['errors'])} error(s); report: {REPORT_PATH}")


main()
