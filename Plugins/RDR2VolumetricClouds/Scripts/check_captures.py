"""Photograph the level the way three captured frames of the game saw their sky: same weather, hour, camera and wind, with nothing else
changed, for a side by side look at the finished picture.
Needs the full editor: UnrealEditor.exe <project> -ExecutePythonScript=<this file> -unattended -RenderOffscreen

The captures and their constants are in the git-ignored tmp folder (rdr2cloud_review/capture); the pictures go next to them. The wind is
the one thing the controller cannot be asked for: how far the clouds had drifted is taken from the captured constants and written to
the collection, then the cloud shadow map is drawn again for it. Nothing is saved.
"""
import json
import math
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import cloud_reference as ref
import weather_table as table
from check_rules import game_point, type_weight

ROOT, DATA = "/RDR2VolumetricClouds", Path(__file__).resolve().parents[3] / "tmp/rdr2cloud_review/capture"
OUTPUT, SIZE = DATA / "level", (1920, 1080)
FRAMES = (("10484", "MISTY", 7.44), ("16716", "SHOWER", 8.16), ("18264", "SHOWER", 8.34))       # the hours follow from the sun
ANCHOR, CIRRUS_PERIOD = ref.FRAME[0][:2], 1 / 1.2000000424450263e-05                              # of the materials' offsets
OUTPUT.mkdir(parents=True, exist_ok=True)

unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(f"{ROOT}/L_RDR2Cloud_Weather")
actors, library = unreal.get_editor_subsystem(unreal.EditorActorSubsystem), unreal.MaterialLibrary
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
controller = next(a for a in actors.get_all_level_actors() if isinstance(a, unreal.RDR2WeatherController))
controller.set_actor_tick_enabled(False)
COLLECTION = unreal.load_asset(f"{ROOT}/MPC_RDR2Weather")
MAPS = (("CoverageMap", "CoverageMap"), ("ShadowRays", "ShadowRays"), ("CloudShadow", "ShadowFilter"))
unreal.ViewportService.set_realtime(True)
unreal.ViewportService.set_game_view(True)
for command in ("Scalability 3", "r.HighResScreenshotDelay 40", "r.Editor.Viewport.ScreenPercentageMode.RealTime 0", "r.Editor.Viewport.ScreenPercentage 100"):
    unreal.SystemLibrary.execute_console_command(world, command)


def write(name, value): library.set_vector_parameter_value(world, COLLECTION, name, unreal.LinearColor(*value, *[0] * (4 - len(value))))


def read(frame):
    """Camera, field of view and drifts of a captured frame."""
    constants = json.loads((DATA / f"state_{frame}.json").read_text())["C"]
    row = lambda i: constants[4 * i:4 * i + 4]
    forward = [row(i)[2] for i in (24, 25, 26)]
    length, right = (math.sqrt(sum(v * v for v in axis)) for axis in (forward, [row(i)[0] for i in (24, 25, 26)]))
    x, y, z = row(0)[:3]
    drift = dict(MapDrift=((row(53)[0] - ref.FRAME[53][0]) * ref.MAP_SIZE, (ref.FRAME[53][1] - row(53)[1]) * ref.MAP_SIZE),
                 LargeNoiseDrift=[a - b for a, b in zip(ref.FRAME[60][:3], row(60))], DetailNoiseDrift=[a - b for a, b in zip(ref.FRAME[59][:3], row(59))],
                 CirrusDrift=((ref.FRAME[83][0] - row(83)[0]) * CIRRUS_PERIOD, 0))
    shear = math.hypot(*row(44)[:2])
    if shear > 1:
        drift["Upwind"] = [v / shear for v in row(44)[:2]]
    return dict(place=unreal.Vector((x - ANCHOR[0]) * 100, (ANCHOR[1] - y) * 100, z * 100), drift=drift, fov=2 * math.degrees(math.atan(right / length)),
                turn=unreal.Rotator(pitch=math.degrees(math.asin(forward[2] / length)), yaw=math.degrees(math.atan2(-forward[1], forward[0])), roll=0))


def draw_shadow(place):
    """The controller's own steps for the camera's place, at the captured drift."""
    down = library.get_vector_parameter_value(world, COLLECTION, "CloudShadowDown")
    view = (place.x, place.y, place.z)
    viewer = game_point(view)
    frame = ref.ShadowProjection(viewer, (-down.r, -down.g, -down.b), library.get_scalar_parameter_value(world, COLLECTION, "CloudTop"))
    for name, value in dict(CloudShadowView=view, CloudShadowCenter=ref.add(frame.center, (-viewer[0], -viewer[1], 0.0)), CloudShadowAcross=frame.across,
                            CloudShadowAlong=frame.along, CloudShadowDown=frame.down).items():
        write(name, value)
    for target, material in MAPS:
        unreal.RenderingLibrary.draw_material_to_render_target(world, unreal.load_asset(f"{ROOT}/Textures/RT_RDR2Weather_{target}"),
                                                               unreal.load_asset(f"{ROOT}/Materials/M_RDR2Weather_{material}"))


state = dict(index=0, ticks=0, shot=None, camera=None)


def tick(_):
    state["ticks"] += 1
    if state["index"] == len(FRAMES):
        unreal.unregister_slate_post_tick_callback(handle)
        unreal.EditorPythonScripting.set_keep_python_script_alive(False)
        unreal.SystemLibrary.quit_editor()
        return
    frame, weather, hour = FRAMES[state["index"]]
    seen, path = read(frame), OUTPUT / f"{frame}_{weather}.png"
    if state["ticks"] == 1:
        controller.set_editor_properties(dict(time_of_day=hour, transition_seconds=0.0))
        type_weight(controller, unreal.load_asset(f"{ROOT}/Presets/CT_RDR2Weather_{weather}"), transition_seconds=0.0)
        controller.advance_weather(0.001)
        state["camera"] = actors.spawn_actor_from_class(unreal.CameraActor, seen["place"], seen["turn"], transient=True)
        state["camera"].camera_component.set_editor_properties(dict(field_of_view=seen["fov"], aspect_ratio=16 / 9, constrain_aspect_ratio=False))
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).pilot_level_actor(state["camera"])
        path.unlink(missing_ok=True)
    elif state["ticks"] == 6 and state["index"] == 0:
        unreal.AutomationLibrary.finish_loading_before_screenshot()
    elif state["ticks"] == 12:
        for name, value in seen["drift"].items():
            write(name, value)
        draw_shadow(seen["place"])
        light = {name: library.get_vector_parameter_value(world, COLLECTION, name) for name in ("CloudSunLight", "CloudSunFill", "CloudSkyLight")}
        print(f"RDR2CLOUD CAPTURE {frame} {weather} {hour} h", {name: [round(v * 10000) for v in (c.r, c.g, c.b)] for name, c in light.items()}, "nits")
    elif state["ticks"] == 14:
        state["shot"] = unreal.AutomationLibrary.take_high_res_screenshot(*SIZE, str(path), camera=state["camera"])
    elif state["shot"] and state["shot"].is_task_done() and path.exists():
        actors.destroy_actor(state["camera"])
        state.update(index=state["index"] + 1, ticks=0, shot=None)


unreal.EditorPythonScripting.set_keep_python_script_alive(True)
handle = unreal.register_slate_post_tick_callback(tick)
