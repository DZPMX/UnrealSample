"""Render single view rays with the real cloud pass, driven by the placed weather controller, and compare them with the CPU march
at the cloud drift the controller wrote, with the cloud shadow map the controller drew for the editor viewport, which is put at the rays'
start first; the frame the controller worked out for that map is compared with the CPU's.
Needs the full editor: UnrealEditor.exe <project> -ExecutePythonScript=<this file> -unattended -RenderOffscreen

Transmittance = sky behind an unlit cloud / sky without cloud. The three light integrals come from setting one of the collection's
light colours to 1 and the others to 0, with the Sky Atmosphere's air in front of the clouds switched off, and are compared in absolute
units. check_controller.py checks the light colours themselves, check_captures.py the air. Nothing is saved.
"""
import math
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import cloud_reference as ref
import weather_table as table
from check_rules import game_point, type_weight

ROOT, SIZE, CAMERA = "/RDR2VolumetricClouds", 32, ref.FRAME[0][:3]
LIGHTS = "CloudSkyLight", "CloudSunLight", "CloudSunFill"
NAMES, COLUMNS, CURVES = table.load()
NOISE, REGION = ref.load_bc("fog2dnoise512.dds", alpha=True), ref.load_bc("cloudregionmask.dds", alpha=True)
CASES = ((4, 4, 0.0, 7.7), (5, 5, 0.0, 12.0), (8, 8, 0.0, 16.0), (10, 10, 0.0, 12.0), (16, 16, 0.0, 9.0), (1, 8, 0.5, 17.5))   # A, B, blend, hour
RAYS = [ref.view_ray(*pixel) for pixel in ((480, 270), (960, 540), (960, 0), (960, 716), (0, 540), (1500, 100))] + [(0.3, 0.5, 0.8), (-0.9, 0.2, 0.25)]
rendering = unreal.RenderingLibrary

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
levels.load_level(f"{ROOT}/L_RDR2Cloud_Weather")
# The controller draws the cloud shadow map for the view rendered last: a realtime viewport at the rays' start. The offscreen editor
# never has focus, so its background throttling is turned off for this run; nothing is saved.
levels.editor_set_viewport_realtime(True)
unreal.find_object(None, "/Script/UnrealEd.Default__EditorPerformanceSettings").set_editor_property("bThrottleCPUWhenNotForeground", False)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
# The drawn viewport is moved by piloting a camera; set_level_viewport_camera_info moves the first perspective viewport, which the
# offscreen editor does not draw.
VIEW = unreal.Vector(0, 0, CAMERA[2] * 100)
levels.pilot_level_actor(unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(unreal.CameraActor, VIEW, transient=True))
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
unreal.SystemLibrary.execute_console_command(world, "r.VolumetricRenderTarget 0")
cloud = next(a for a in actors.get_all_level_actors() if isinstance(a, unreal.VolumetricCloud)).get_component_by_class(unreal.VolumetricCloudComponent)
air = next(a for a in actors.get_all_level_actors() if isinstance(a, unreal.SkyAtmosphere)).get_component_by_class(unreal.SkyAtmosphereComponent)
sun_light = next(a for a in actors.get_all_level_actors() if isinstance(a, unreal.DirectionalLight))
# The high clouds on the dome take the same sky light, and the ground would end the rays that go down: with both hidden only the volumetric
# cloud answers. The sky itself is still drawn.
for mesh in (a for a in actors.get_all_level_actors() if isinstance(a, unreal.StaticMeshActor)):
    mesh.static_mesh_component.set_visibility(False)
controller = next(a for a in actors.get_all_level_actors() if a.get_class().get_name().startswith("BP_RDR2WeatherController"))
controller.set_actor_tick_enabled(False)                      # the mix below is set by hand; the clouds move only by the steps taken
COLLECTION = unreal.load_asset(f"{ROOT}/MPC_RDR2Weather")
preset = lambda index: unreal.load_asset(f"{ROOT}/Presets/CT_RDR2Weather_{NAMES[index]}")


def ask(index, transition): type_weight(controller, preset(index), transition_seconds=transition)


def mix(a, b, blend, hour):
    """Bring the controller to weather a, then partway into b. The steps are short, so the wind carries the clouds only a little;
    the march below uses the drift the controller wrote."""
    controller.set_editor_property("time_of_day", hour)
    controller.set_editor_property("transition_seconds", 0.0)
    controller.advance_weather(0.001)                         # ends a transition left from the case before
    ask(a, 0.0)
    controller.advance_weather(0.001)
    if b != a:
        ask(b, 1.0)
        controller.advance_weather(blend)
    read = lambda name: unreal.MaterialLibrary.get_vector_parameter_value(world, COLLECTION, name)
    rows = read("ProfileRows")
    assert (round(rows.r), round(rows.g), abs(rows.b - (blend if b != a else 0.0)) < 1e-6) == (a, b, True), rows
    (mx, my, _), large, detail = ((v.r, v.g, v.b) for v in map(read, ("MapDrift", "LargeNoiseDrift", "DetailNoiseDrift")))
    return dict(map=(mx, my), large=large, detail=detail)

capture = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, CAMERA[2] * 100)).capture_component2d
target = rendering.create_render_target2d(world, SIZE, SIZE, unreal.TextureRenderTargetFormat.RTF_RGBA32F)
capture.set_editor_properties(dict(texture_target=target, fov_angle=0.1, capture_every_frame=False, capture_on_movement=False,
                                   capture_source=unreal.SceneCaptureSource.SCS_SCENE_COLOR_HDR))
unreal.AutomationLibrary.finish_loading_before_screenshot()


def shoot(light=None):
    """Mean colour of every ray over a 0.1 degree patch, which averages the per-pixel jitter of the march."""
    for name in LIGHTS:
        unreal.MaterialLibrary.set_vector_parameter_value(world, COLLECTION, name, unreal.LinearColor(*[float(name == light)] * 3, 0))
    values = []
    for x, y, z in RAYS:
        length = math.hypot(x, y, z)
        rotation = unreal.Rotator(pitch=math.degrees(math.asin(z / length)), yaw=math.degrees(math.atan2(-y, x)), roll=0)
        capture.get_owner().set_actor_rotation(rotation, False)
        for _ in range(2):
            capture.capture_scene()
        pixels = rendering.read_render_target_raw(world, target, False)
        values.append([sum(getattr(p, c) for p in pixels) / len(pixels) for c in "rgb"])
    return values


total = lambda rows: [sum(column) for column in zip(*rows)]
SHADOW_FRAME = ("CloudShadowCenter", "CloudShadowAcross", "CloudShadowAlong", "CloudShadowDown")


def run():
    largest = [0.0] * 4
    for a, b, blend, hour in CASES:
        state = {**table.CONSTANT, **table.mix(table.sample(CURVES, a, hour), table.sample(CURVES, b, hour), blend)}
        state["cloud_region_mask_0_x"] += 1.0
        moved = mix(a, b, blend, hour)
        air.set_editor_property("aerial_pespective_view_distance_scale", 0.0)
        shining = sun_light.get_actor_forward_vector()
        to_sun = (-shining.x, shining.y, -shining.z)                     # game axes
        cloud.set_visibility(True)
        dark = shoot()
        sky, sun, fill = ([[v - d for v, d in zip(*pair)] for pair in zip(shoot(name), dark)] for name in LIGHTS)
        cloud.set_visibility(False)
        clear = shoot()
        wind = table.mix(table.sample(CURVES, a, hour), table.sample(CURVES, b, hour), blend)
        drift = {**moved, "upwind": ref.wind_drift(wind, 0)["upwind"]}
        cover = lambda x, y: ref.coverage(x / ref.MAP_SIZE + 0.5, 0.5 - y / ref.MAP_SIZE, state, NOISE, REGION, drift["map"])
        profile = ref.mix_profiles(ref.load_profile(COLUMNS[a]), ref.load_profile(COLUMNS[b]), blend)
        reference = ref.Reference(state, profile, cover, drift)
        # The cloud shadow map: the frame the controller wrote against the CPU's for the same view and sun, then the CPU's map for it.
        # Its rays read the 512 x 512 coverage map, the clouds the coverage per sample.
        read = lambda name: unreal.MaterialLibrary.get_vector_parameter_value(world, COLLECTION, name)
        view = read("CloudShadowView")
        viewer = game_point((view.r, view.g, view.b))
        frame = ref.ShadowProjection(viewer, to_sun, state["cloud_height_top"])
        wanted = (ref.add(frame.center, (-viewer[0], -viewer[1], 0.0)), frame.across, frame.along, frame.down)
        gaps = [max(abs(c - w) for c, w in zip((v.r, v.g, v.b), goal)) for v, goal in zip(map(read, SHADOW_FRAME), wanted)]
        print(f"RDR2CLOUD RAY cloud shadow map drawn for the view at {[round(v) for v in (view.r, view.g, view.b)]} cm (the rays start at "
              f"{[round(v) for v in (VIEW.x, VIEW.y, VIEW.z)]}); the controller's frame against the CPU's: centre {gaps[0]:.2e} m, axes {max(gaps[1:]):.2e}")
        baked = ref.bake_coverage(state, NOISE, REGION, drift["map"])
        mapped = ref.Reference(state, profile, lambda x, y: ref.sample_2d(baked, x / ref.MAP_SIZE + 0.5, y / ref.MAP_SIZE + 0.5), drift)
        reference.shadow = ref.CloudShadow(mapped, viewer, to_sun, 1024, 1024)
        marched = [reference.march(CAMERA, ray, 768, to_sun) for ray in RAYS]
        want = [(T if T >= 0.05 else 0.0, *light) for _, T, light in marched]
        upward = [(ray[2] / math.hypot(*ray) * 0.5 + 1) * 2 / 3 for ray in RAYS]
        print(f"RDR2CLOUD RAY {NAMES[a]} to {NAMES[b]} {blend:g}, {hour:g} h, sun {math.degrees(math.asin(to_sun[2])):.1f} deg high")
        for i, ray in enumerate(RAYS):
            got = dark[i][1] / clear[i][1], sky[i][1] / upward[i], sun[i][1], fill[i][1]
            largest[:] = [max(m, abs(g - w)) for m, g, w in zip(largest, got, want[i])]
            print(f"RDR2CLOUD RAY   {i} CPU T / sky / sun / fill", " ".join(f"{v:.3f}" for v in want[i]), " | UE", " ".join(f"{v:.3f}" for v in got))
    print("RDR2CLOUD RAY largest difference, T / sky / sun / fill", " ".join(f"{v:.3f}" for v in largest))


def wait_for_viewport(_):
    """Let the realtime viewport render a few frames at the rays' start, then run everything in one callback."""
    waited["frames"] += 1
    if waited["frames"] < 10:
        return
    unreal.unregister_slate_post_tick_callback(handle)
    try:
        run()
    finally:
        unreal.EditorPythonScripting.set_keep_python_script_alive(False)
        unreal.SystemLibrary.quit_editor()


waited = dict(frames=0)
unreal.EditorPythonScripting.set_keep_python_script_alive(True)
handle = unreal.register_slate_post_tick_callback(wait_for_viewport)
