"""Let the editor run L_RDR2Cloud_Weather without Play, as when it is in the foreground, and check that the weather controller moves on by itself every frame: the
transition after a weight is set to 1, a second request during that transition, the wind drift and the weights it shows. Each frame
is compared with the rules of check_controller.py, replayed with the editor's own frame times. The cloud shadow map must follow the
viewport, which is moved away from the level's start first.
Needs the full editor: UnrealEditor.exe <project> -ExecutePythonScript=<this file> -unattended -RenderOffscreen. Nothing is saved.
"""
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import weather_table as table
from check_rules import Expected, type_weight

ROOT, FRAMES, TRANSITION = "/RDR2VolumetricClouds", 240, 1.5
ASK_AT = {20: "RAIN", 60: "SNOW"}                             # frame: weather typed to 1; SNOW arrives while SUNNY -> RAIN runs
NAMES, _, CURVES = table.load()
COLLECTION = unreal.load_asset(f"{ROOT}/MPC_RDR2Weather")
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
levels.load_level(f"{ROOT}/L_RDR2Cloud_Weather")
levels.editor_set_viewport_realtime(True)
# The editor stops realtime viewports, and with them actor ticks, while it is in the background (Editor Preferences, Use Less CPU
# when in Background). This offscreen editor never has focus; turn that off for this run only, nothing is saved.
unreal.find_object(None, "/Script/UnrealEd.Default__EditorPerformanceSettings").set_editor_property("bThrottleCPUWhenNotForeground", False)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
# The drawn viewport is moved by piloting a camera; set_level_viewport_camera_info moves the first perspective viewport, which the
# offscreen editor does not draw.
VIEWPORT = unreal.Vector(123456.0, -65432.0, 6601.67)
levels.pilot_level_actor(unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(unreal.CameraActor, VIEWPORT, transient=True))
controller = next(a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
                  if isinstance(a, unreal.RDR2WeatherController))
controller.set_editor_property("transition_seconds", TRANSITION)
hour = controller.get_editor_property("time_of_day")
frames = []


def ask(name): type_weight(controller, unreal.load_asset(f"{ROOT}/Presets/CT_RDR2Weather_{name}"))


def record(_):
    read = lambda name: unreal.MaterialLibrary.get_vector_parameter_value(world, COLLECTION, name)
    rows, drift, view = read("ProfileRows"), read("MapDrift"), read("CloudShadowView")
    weights = {k.get_name().removeprefix("CT_RDR2Weather_"): v for k, v in controller.get_editor_property("weather_weights").items() if v}
    frames.append(dict(seconds=unreal.GameplayStatics.get_world_delta_seconds(world), rows=(rows.r, rows.g, rows.b), drift=(drift.r, drift.g),
                       weights=weights, asked=ASK_AT.get(len(frames)), view=(view.r, view.g, view.b)))
    if frames[-1]["asked"]:
        ask(frames[-1]["asked"])
    if len(frames) == FRAMES:
        unreal.unregister_slate_post_tick_callback(handle)
        report()
        unreal.EditorPythonScripting.set_keep_python_script_alive(False)
        unreal.SystemLibrary.quit_editor()


def report():
    """Replay the frames with the rules. A request typed after frame n's tick is taken before frame n+1 moves on."""
    sunny = NAMES.index("SUNNY")
    expected, worst, start = Expected(sunny, CURVES), {}, frames[0]
    # The first recorded frame already holds some drift from the frames before the callback started.
    origin = start["drift"]
    for i, frame in enumerate(frames[1:], 1):
        expected.advance(frame["seconds"], hour, TRANSITION)
        got_rows, want_rows = frame["rows"], (expected.start, expected.end, expected.blend)
        worst["profile rows and blend"] = max(worst.get("profile rows and blend", 0), max(abs(a - b) for a, b in zip(got_rows, want_rows)))
        moved = [d - o for d, o in zip(frame["drift"], origin)]
        want_moved = expected.drift["map"]
        worst["map drift since the first frame, metres"] = max(worst.get("map drift since the first frame, metres", 0),
                                                              max(abs(a - b) for a, b in zip(moved, want_moved)))
        shown = {NAMES[i]: w for i, w in enumerate(expected.weights()) if w}
        worst["weights shown"] = max(worst.get("weights shown", 0), max(abs(frame["weights"].get(n, 0) - shown.get(n, 0)) for n in set(shown) | set(frame["weights"])))
        if frame["asked"]:
            expected.ask(NAMES.index(frame["asked"]))
            expected.advance(0.0, hour, TRANSITION)
    # The viewport is piloted before the first frame; the view list lags the move, so the map follows from a few frames in.
    apart = [max(abs(a - b) for a, b in zip(f["view"], (VIEWPORT.x, VIEWPORT.y, VIEWPORT.z))) for f in frames]
    following = next(i for i, gap in enumerate(apart) if gap < 1.0)
    worst["cloud shadow view against the viewport from then on, cm"] = max(apart[following:])
    print(f"RDR2CLOUD EDITOR TICK the cloud shadow map follows the viewport from frame {following}")
    seconds = sum(f["seconds"] for f in frames[1:])
    print(f"RDR2CLOUD EDITOR TICK {len(frames)} frames, {seconds:.2f} s of editor time, ticked frames {sum(f['seconds'] > 0 for f in frames[1:])}")
    for i in (0, 20, 21, 40, 60, 61, 100, 140, 180, len(frames) - 1):
        f = frames[i]
        print(f"RDR2CLOUD EDITOR TICK frame {i}: rows {tuple(round(v, 3) for v in f['rows'])}, map drift {tuple(round(v, 2) for v in f['drift'])}, weights",
              {k: round(v, 3) for k, v in f["weights"].items()}, "asked " + f["asked"] if f["asked"] else "")
    for name, error in worst.items():
        print(f"RDR2CLOUD EDITOR TICK largest difference, {name}: {error:.2e}")


unreal.EditorPythonScripting.set_keep_python_script_alive(True)
handle = unreal.register_slate_post_tick_callback(record)
