"""Run the material functions on the GPU and compare them with cloud_reference.py, for every weather. Needs the full editor:
UnrealEditor.exe <project> -ExecutePythonScript=<this file> -unattended -RenderOffscreen

Temporary unlit materials evaluate one position per draw into a 1 x 1 float target. The script writes the parameter collection itself, as
the weather controller would; check_controller.py covers the controller. The cloud shadow map's three materials are drawn into their
render targets the way the controller draws them, and texels are read back. Nothing is saved.
"""
import math
import random
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import cloud_graph as names
import cloud_reference as ref
import sun_orbit
import weather_table as table
from check_rules import game_point, read_blue_noise

mel = unreal.MaterialEditingLibrary
CAMERA, TO_SUN, OFFSET = ref.FRAME[0][:3], ref.FRAME[70][:3], 1.0       # the offset tells real results from the fallback material
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
target = unreal.RenderingLibrary.create_render_target2d(world, 1, 1, unreal.TextureRenderTargetFormat.RTF_RGBA32F)
COLLECTION = unreal.load_asset(names.COLLECTION)
NAMES, COLUMNS, CURVES = table.load()
PROFILES = [ref.load_profile(column) for column in COLUMNS]
NOISE, REGION, CIRRUS = ref.load_bc("fog2dnoise512.dds", alpha=True), ref.load_bc("cloudregionmask.dds", alpha=True), ref.load_bc("clouds_high.dds", 2048)
generator = random.Random(7)


class Probe:
    def __init__(self, name):
        self.material = unreal.new_object(unreal.Material, name=name)
        self.material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)

    def node(self, kind, **properties):
        made = mel.create_material_expression(self.material, getattr(unreal, "MaterialExpression" + kind))
        for key, value in properties.items():
            made.set_editor_property(key, value)
        return made

    def call(self, function, **pins):
        made = self.node("MaterialFunctionCall")
        made.set_material_function(unreal.load_asset(f"{names.FOLDER}/MF_RDR2Weather_{function}"))
        for pin, (source, output) in pins.items():
            self.link(source, output, made, pin)
        return made

    def link(self, source, output, node, pin):
        if not mel.connect_material_expressions(source, output, node, pin):
            raise RuntimeError(f"cannot connect {output} to {pin}")

    def vector(self, name): return self.node("VectorParameter", parameter_name=name), ""
    def scalar(self, name): return self.node("ScalarParameter", parameter_name=name), ""
    def join(self, *values):
        for value in values[1:]:
            both = self.node("AppendVector")
            self.link(*values[0], both, "A")
            self.link(*value, both, "B")
            values = ((both, ""),)
        return values[0]

    def math(self, kind, a, b=None, **constants):
        made = self.node(kind, **constants)
        self.link(*a, made, "A")
        if b:
            self.link(*b, made, "B")
        return made, ""

    def finish(self, result):
        mel.connect_material_property(*self.math("Add", result, const_b=OFFSET), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        mel.recompile_material(self.material)
        self.instance = unreal.MaterialLibrary.create_dynamic_material_instance(world, self.material)
        return self

    def evaluate(self, **values):
        for name, value in values.items():
            if isinstance(value, tuple):
                self.instance.set_vector_parameter_value(name, unreal.LinearColor(*value, 0))
            else:
                self.instance.set_scalar_parameter_value(name, value)
        unreal.RenderingLibrary.draw_material_to_render_target(world, target, self.instance)
        c = unreal.RenderingLibrary.read_render_target_raw_pixel(world, target, 0, 0, False)
        return c.r - OFFSET, c.g - OFFSET, c.b - OFFSET


def summarize(label, errors):
    ordered = sorted(errors)
    print(f"RDR2CLOUD GPU {label:34s} n={len(errors):4d} mean={sum(errors) / len(errors):.2e} p95={ordered[int(len(errors) * 0.95)]:.2e} max={ordered[-1]:.2e}")


def set_weather(a, b, blend, hour, windy, seconds):
    """Write the collection for one moment; return the same moment for the CPU: parameters and wind drift."""
    state = {**table.CONSTANT, **table.mix(table.sample(CURVES, a, hour), table.sample(CURVES, b, hour), blend)}
    drift = ref.wind_drift(table.sample(CURVES, windy, hour), seconds)
    for name, field, _ in table.PARAMETERS:
        unreal.MaterialLibrary.set_scalar_parameter_value(world, COLLECTION, name, state[field])
    state["travelled"] = table.sample(CURVES, windy, hour)["wind_speed"] * seconds
    for name, value in dict(ProfileRows=(a, b, blend), MapDrift=drift["map"], LargeNoiseDrift=drift["large"], DetailNoiseDrift=drift["detail"],
                            CirrusDrift=(state["travelled"], 0), Upwind=drift["upwind"]).items():
        unreal.MaterialLibrary.set_vector_parameter_value(world, COLLECTION, name, unreal.LinearColor(*value, *[0] * (4 - len(value))))
    state["cloud_region_mask_0_x"] += 1.0                                # MountainClouds, at its default here
    return state, drift


# ---------------------------------------------------------------- density and light
cloud = Probe("M_RDR2WeatherCloudProbe")
density = cloud.call("Density", Position=cloud.vector("Position"))
light = cloud.call("LightVisibility", ShearedPosition=(density, "ShearedPosition"), Density=(density, "Density"), LightOffset=cloud.vector("LightOffset"))
cloud.finish(cloud.join((density, "Density"), (light, "SunVisibility"), (light, "SkyVisibility")))
cover = Probe("M_RDR2WeatherCoverProbe")
found = cover.call("Coverage", WeatherPosition=cover.vector("Place"))
cover.finish(cover.join((found, "Coverage"), (cover.node("Constant"), "")))
sky = Probe("M_RDR2WeatherSkyProbe")
high = sky.call("HighClouds", ViewDirection=sky.vector("View"), SunDirection=sky.vector("Sun"), CameraPosition=sky.vector("Camera"))
sky.finish(sky.join((high, "CirrusOpacity"), (high, "CirrusPhase"), (high, "HazeOpacity")))
shade = Probe("M_RDR2WeatherShadowProbe")
shade.finish(shade.join((shade.call("CloudShadow", ShearedPosition=shade.vector("Position")), "Visibility"), (shade.node("Constant"), ""), (shade.node("Constant"), "")))
# Kismet reads back only RGBA targets: one texel of the R32F and RG16F maps is drawn into the 1 x 1 RGBA target, sampled at its centre.
reader = Probe("M_RDR2WeatherTexelProbe")
picked = reader.node("TextureSampleParameter2D", parameter_name="Map", texture=unreal.load_asset(f"{names.TEX}/RT_RDR2Weather_ShadowRays"),
                     sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, mip_value_mode=unreal.TextureMipValueMode.TMVM_MIP_LEVEL, const_mip_value=0)
place = reader.node("ComponentMask", r=True, g=True)
reader.link(*reader.vector("Texel"), place, "")
reader.link(place, "", picked, "UVs")
reader.finish((picked, "RGB"))

unreal.AutomationLibrary.finish_loading_before_screenshot()
for label, whole in (("whole hours, one weather", True), ("any hour, two weathers", False)):
    results, places = [], []
    for case in range(44 if whole else 60):
        a, b = case % 22, generator.randrange(22)
        blend, hour = (0.0, float(generator.randrange(24))) if whole else (generator.random(), generator.uniform(0, 24))
        windy, seconds = generator.randrange(22), generator.uniform(0, 7200)
        state, drift = set_weather(a, b, blend, hour, windy, seconds)
        exact = lambda x, y: ref.coverage(x / ref.MAP_SIZE + 0.5, 0.5 - y / ref.MAP_SIZE, state, NOISE, REGION, drift["map"])
        reference = ref.Reference(state, ref.mix_profiles(PROFILES[a], PROFILES[b], blend), exact, drift)
        for _ in range(10):
            spot = generator.uniform(-15900, 15900), generator.uniform(-15900, 15900)
            got = cover.evaluate(Place=spot + (0.0,))
            places.append(max(abs(x - y) for x, y in zip(got, exact(*spot))))
        inside = tries = 0
        while inside < 10 and tries < 300:
            tries += 1
            p = tuple(c + generator.uniform(-9000, 9000) for c in CAMERA[:2]) + (generator.uniform(150, 1600),)
            value = reference.cloud(p, CAMERA)[0]
            if value > 0 or tries < 5:
                inside += 1
                got = cloud.evaluate(Position=p, LightOffset=reference.light_step(TO_SUN))
                results.append((abs(got[0] - value), [abs(x - y) for x, y in zip(got[1:], reference.light(p, CAMERA, value))] if value > 0 else None,
                                (NAMES[a], NAMES[b], round(blend, 2), round(hour, 2), [round(c) for c in p], value, got[0])))
    print("RDR2CLOUD GPU", label)
    summarize("coverage", places)
    summarize("density", [r[0] for r in results])
    print("RDR2CLOUD GPU   largest", max(results)[2])
    for i, name in enumerate(("sun visibility", "sky visibility")):
        summarize(name, [r[1][i] for r in results if r[1]])

results = []
for case in range(330):
    a, hour = case % 22, float(generator.randrange(24))
    view = ref.scale((x := generator.gauss(0, 1), y := generator.gauss(0, 1), z := abs(generator.gauss(0, 1)) + 0.3), 1 / (x * x + y * y + z * z) ** 0.5)
    state, _ = set_weather(a, a, 0.0, hour, a, generator.uniform(0, 7200))
    want = ref.high_clouds(state, CIRRUS, CAMERA, view, TO_SUN, state["travelled"])
    got = sky.evaluate(View=view, Sun=TO_SUN, Camera=CAMERA)
    results.append([abs(x - y) for x, y in zip(got, want)] + [view[2]])
print("RDR2CLOUD GPU high clouds; below 0.2 the material reads a blurred level, so only views above that count for the cirrus")
for i, name in enumerate(("cirrus opacity", "cirrus phase", "high haze opacity")):
    summarize(name, [r[i] for r in results if i == 2 or r[3] > 0.2])


# ---------------------------------------------------------------- cloud shadow map
# The view and frame are written the way the controller writes them; check_rays.py compares the controller's own frame with the CPU's.
VIEW = (0.0, 0.0, 6601.67)                                              # UE cm: the level's start
VIEWER = game_point(VIEW)
MAPS = [(unreal.load_asset(f"{names.TEX}/RT_RDR2Weather_{target_name}"), unreal.load_asset(f"{names.FOLDER}/M_RDR2Weather_{material_name}"))
        for target_name, material_name in (("CoverageMap", "CoverageMap"), ("ShadowRays", "ShadowRays"), ("CloudShadow", "ShadowFilter"))]
BLUE_NOISE = max(abs(g - w) for got, want in zip(read_blue_noise(world), ref.load_blue_noise()) for g, w in zip(got, want))
print(f"RDR2CLOUD GPU blue noise as the shadow rays read it, against layer 0 of the game's texture: max {BLUE_NOISE:.2e} (one 16-bit step is 1.5e-05)")


def texel(target_map, x, y):
    reader.instance.set_texture_parameter_value("Map", target_map)
    return reader.evaluate(Texel=((x + 0.5) / target_map.size_x, (y + 0.5) / target_map.size_y, 0.0))


depth_gap = lambda got, want, exponent: abs(math.log(got) - math.log(want)) / exponent if got > 0 and want > 0 else float(got != want) * 1e9
rows = {key: [] for key in ("coverage map", "shadow rays, depth in m", "cloud shadow map, depth in m", "cloud shadow visibility")}
for a, b, blend, hour in ((8, 8, 0.0, 12.0), (10, 10, 0.0, 12.0), (5, 5, 0.0, 12.0), (4, 4, 0.0, 7.7), (4, 4, 0.0, 19.5), (1, 8, 0.5, 17.5),
                          (17, 17, 0.0, 9.0), (11, 11, 0.0, 16.0)):
    state, drift = set_weather(a, b, blend, hour, a, generator.uniform(0, 7200))
    to_light = sun_orbit.direction(hour)
    frame = ref.ShadowProjection(VIEWER, to_light, state["cloud_height_top"])
    for name, value in dict(CloudShadowView=VIEW, CloudShadowCenter=ref.add(frame.center, (-VIEWER[0], -VIEWER[1], 0.0)), CloudShadowAcross=frame.across,
                            CloudShadowAlong=frame.along, CloudShadowDown=frame.down).items():
        unreal.MaterialLibrary.set_vector_parameter_value(world, COLLECTION, name, unreal.LinearColor(*value, 0))
    for target_map, material in MAPS:
        unreal.RenderingLibrary.draw_material_to_render_target(world, target_map, material)
    baked = ref.bake_coverage(state, NOISE, REGION, drift["map"])
    reference = ref.Reference(state, ref.mix_profiles(PROFILES[a], PROFILES[b], blend),
                              lambda x, y: ref.sample_2d(baked, x / ref.MAP_SIZE + 0.5, y / ref.MAP_SIZE + 0.5), drift)
    shadow = ref.CloudShadow(reference, VIEWER, to_light, 1024, 1024)
    exponent = state["cloud_shadow_exponent"] / ref.SHADOW_EXPONENT_SCALE
    for _ in range(20):
        x, y = generator.randrange(512), generator.randrange(512)
        got = texel(MAPS[0][0], x, y)
        rows["coverage map"].append(max(abs(g - w) for g, w in zip(got[:2], ref.coverage((x + 0.5) / 512, (y + 0.5) / 512, state, NOISE, REGION, drift["map"]))))
    for _ in range(20):
        x, y = generator.randrange(1024), generator.randrange(1024)
        rows["shadow rays, depth in m"].append(depth_gap(texel(MAPS[1][0], x, y)[0], shadow.ray(x, y), exponent))
    for _ in range(6):
        x, y = generator.randrange(1024), generator.randrange(1024)
        rows["cloud shadow map, depth in m"].append(depth_gap(texel(MAPS[2][0], x, y)[0], shadow.texel(x, y), exponent))
    seen = []
    for _ in range(12):
        p = (VIEWER[0] + generator.uniform(-6000, 6000), VIEWER[1] + generator.uniform(-6000, 6000), generator.uniform(0, 1500))
        want = shadow.visibility(p)
        seen.append(want)
        rows["cloud shadow visibility"].append(abs(shade.evaluate(Position=p)[0] - want))
    print(f"RDR2CLOUD GPU shadow case {NAMES[a]} to {NAMES[b]} {blend:g}, {hour:g} h, sun {math.degrees(math.asin(to_light[2])):.1f} deg; "
          f"CPU visibility of the points {min(seen):.3f} to {max(seen):.3f}; cloud base {state['cloud_height']:g} m")
print("RDR2CLOUD GPU cloud shadow map, against the CPU")
for name, errors in rows.items():
    summarize(name, errors)
