"""Drive BP_RDR2WeatherController step by step and compare what it writes with the controller's rules in Python: the collection
MPC_RDR2Weather, the weights it shows and the sun. Run in a commandlet. Works on a temporary actor in an empty level; nothing is saved.

Weights are changed the way the details panel changes them (a change notification, which reruns construction), frames are stepped
with AdvanceWeather, the function Tick calls.
"""
import math
import random
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import cloud_reference as ref
from check_rules import Expected, type_weight
import sun_orbit
import weather_table as table

ROOT = "/RDR2VolumetricClouds"
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT])      # a commandlet does not look into plugins by itself
NAMES, _, CURVES = table.load()
PRESETS = [unreal.load_asset(f"{ROOT}/Presets/CT_RDR2Weather_{name}") for name in NAMES]
COLLECTION = unreal.load_asset(f"{ROOT}/MPC_RDR2Weather")
DEFAULT_WEATHER = NAMES.index("SUNNY")
world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
controller = actors.spawn_actor_from_class(unreal.EditorAssetLibrary.load_blueprint_class(f"{ROOT}/BP_RDR2WeatherController"), unreal.Vector())
controller.set_actor_tick_enabled(False)
sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector())
sun.get_component_by_class(unreal.DirectionalLightComponent).set_mobility(unreal.ComponentMobility.MOVABLE)
sky = actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector())
air = sky.get_component_by_class(unreal.SkyAtmosphereComponent)
OUTSIDE = 10.0                                            # SunOutsideAir, the controller's default
generator, worst = random.Random(3), {}


def ask(weather): type_weight(controller, PRESETS[weather])


def compare(kind, expected, hour, light=True):
    """`light` also checks the light colours and the sky's air, which take the CPU a while."""
    def note(name, got, want, size):
        error = abs(got - want) / size
        worst[kind] = max(worst.get(kind, (0,)), (error, name, got, want))
    state = expected.state(hour)
    for name, field, _ in table.PARAMETERS:
        size = max(max(map(abs, CURVES[i][field])) for i in (expected.start, expected.end))
        note(name, unreal.MaterialLibrary.get_scalar_parameter_value(world, COLLECTION, name), state[field], max(size, 0.001))
    wanted = dict(ProfileRows=(expected.start, expected.end, expected.blend), MapDrift=expected.drift["map"], LargeNoiseDrift=expected.drift["large"],
                  DetailNoiseDrift=expected.drift["detail"], CirrusDrift=(expected.drift["cirrus"], 0), Upwind=ref.wind_drift(state, 0)["upwind"])
    for name, want in wanted.items():
        got = unreal.MaterialLibrary.get_vector_parameter_value(world, COLLECTION, name)
        for value, goal in zip((got.r, got.g, got.b), want):
            note(name, value, goal, max(abs(goal), 1.0))
    shown = controller.get_editor_property("weather_weights")
    for index, want in enumerate(expected.weights()):
        note(f"weight of {NAMES[index]}", shown[PRESETS[index]], want, 1.0)
    shining = sun.get_actor_forward_vector()
    towards = (-shining.x, shining.y, -shining.z)                        # game axes
    note("sun direction, degrees", math.degrees(math.acos(min(1.0, sum(a * b for a, b in zip(towards, sun_orbit.direction(hour)))))), 0.0, 1.0)
    if not light:
        return
    through = ref.AirLight({**table.CONSTANT, **state}, sun_orbit.direction(hour))
    for name, want in through.colors(OUTSIDE).items():
        got = unreal.MaterialLibrary.get_vector_parameter_value(world, COLLECTION, name)
        for value, goal in zip((got.r, got.g, got.b), want):
            note(name, value, goal, max(max(want), 0.001))
    outside = OUTSIDE * state["sky_scattering_sun_intensity_multiplier"]
    note("sun intensity", sun.get_component_by_class(unreal.DirectionalLightComponent).get_editor_property("intensity"), outside, OUTSIDE)
    held = lambda scale, color: [air.get_editor_property(scale) * getattr(air.get_editor_property(color), c) / 1000 for c in "rgb"]
    lost = 1 + ref.PARTICLE_ABSORPTION
    for label, got, want in (("gas", held("rayleigh_scattering_scale", "rayleigh_scattering"), [g * t for g, t in zip(through.gas, through.gas_tint)]),
                             ("gas and ozone lost", [a + b for a, b in zip(held("rayleigh_scattering_scale", "rayleigh_scattering"), held("other_absorption_scale", "other_absorption"))],
                              ref.add(through.gas, through.ozone)),
                             ("particles", held("mie_scattering_scale", "mie_scattering"), [through.particles * t for t in through.particle_tint]),
                             ("particles lost", [a + b for a, b in zip(held("mie_scattering_scale", "mie_scattering"), held("mie_absorption_scale", "mie_absorption"))], [through.particles * lost] * 3),
                             ("particle height", [air.get_editor_property("mie_exponential_distribution")], [through.particle_height / 1000]),
                             ("particle forward", [air.get_editor_property("mie_anisotropy")], [through.forward]),
                             ("air distance scale", [air.get_editor_property("aerial_pespective_view_distance_scale")], [state["sky_scattering_far_clip_multiplier"]])):
        for value, goal in zip(got, want):
            note("sky: " + label, value, goal, max(max(want), 1e-9))


# A new controller starts at its heaviest weight, SUNNY, without a transition.
expected, hour = Expected(DEFAULT_WEATHER, CURVES), table.RECORDED_HOUR
controller.set_editor_properties(dict(sun=sun, sky=sky))
compare("placed in the level", expected, hour)

# Every preset at several hours, switched in the editor with no transition time.
controller.set_editor_property("transition_seconds", 0.0)
for index in range(len(NAMES)):
    for hour in (0.0, table.RECORDED_HOUR, generator.uniform(0, 24), generator.uniform(22, 24)):
        controller.set_editor_property("time_of_day", hour)
        expected.advance(0.0, hour, 0.0)
        ask(index)
        expected.ask(index)
        expected.advance(0.0, hour, 0.0)
        controller.advance_weather(0.001)
        expected.advance(0.001, hour, 0.0)
        compare("each preset in the editor", expected, hour)

# Frames of random length. Weathers are asked for at random moments, often while a transition is still running.
finished, interrupted, waited = 0, 0, 0
controller.set_editor_property("transition_seconds", 20.0)
for frame in range(2500):
    seconds, hour = generator.uniform(0.005, 0.2), (hour + 0.01) % 24
    controller.set_editor_property("time_of_day", hour)
    expected.advance(0.0, hour, 20.0)
    if generator.random() < 0.01:
        wanted = generator.randrange(len(NAMES))
        interrupted += expected.start != expected.end
        ask(wanted)
        expected.ask(wanted)
        expected.advance(0.0, hour, 20.0)
    waited += expected.next is not None
    controller.advance_weather(seconds)
    before = expected.start
    expected.advance(seconds, hour, 20.0)
    finished += expected.start != before
    compare("running, transitions and wind", expected, hour, light=frame % 50 == 0)
for kind, (error, *what) in worst.items():
    print(f"RDR2CLOUD CONTROLLER {kind}: largest relative error {error:.2e}", what)
print("RDR2CLOUD CONTROLLER frames 2500, transitions finished", finished, "weathers asked for during a transition", interrupted,
      "frames with a weather waiting", waited)
