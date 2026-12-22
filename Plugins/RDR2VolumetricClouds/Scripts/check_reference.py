"""Compare weather_table.py and cloud_reference.py with values read from the running game and with the study's tables."""
import csv
import json
import math
import random
from pathlib import Path
import cloud_reference as ref
import sun_orbit
import weather_table as table

FRAME = ref.FRAME
CAMERA, GAME = FRAME[0][:3], table.STUDY.parent / "work"
NAMES, COLUMNS, CURVES = table.load()


def rows(name):
    with open(ref.GUIDE / name, encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file))


def report(label, errors): print(f"{label:38s} n={len(errors):4d}  mean={sum(errors) / len(errors):.3e}  max={max(errors):.3e}")


# Weather curves: at some hour every parameter the game held must lie on the table's curves. The hour itself was not recorded.
# region_mask_0_x is left out: the game had a regional modifier on it (1 instead of 0) in all three records.
def game_block(name):
    with open(GAME / name, encoding="utf-8-sig") as file:
        record = json.load(file)
    names = table.offsets()
    return record, {names[int(k, 16)]: v for k, v in record["atmosphereData"].items() if int(k, 16) in names and isinstance(v, float)}


def fitted_hour(weather, game):
    """The hour at which the table's curves come closest to the values the game held, and the relative errors there."""
    used = [f for _, f, _ in table.PARAMETERS + table.AIR_PARAMETERS + table.WIND_PARAMETERS if f in game and f != "cloud_region_mask_0_x"]
    size = {f: max(map(abs, CURVES[weather][f] + [game[f], 0.001])) for f in used}
    errors = lambda hour: [abs(v - game[f]) / size[f] for v_all in [table.sample(CURVES, weather, hour)] for f in used for v in [v_all[f]]]
    hour = min((h / 1000 for h in range(24000)), key=lambda h: max(errors(h)))
    return hour, errors(hour)


rain_record, rain_game = game_block("RDR2-CloudState.json")
for label, weather, game in (("CLOUDS, recorded frame", 4, table.recorded()), ("CLOUDS, second record", 4, game_block("RDR2-CloudsOnly.json")[1]),
                             ("RAIN", 8, rain_game)):
    hour, errors = fitted_hour(weather, game)
    report(f"weather table, {label}, {hour:.3f} h", errors)

# Formulas against the study's numbers for the recorded frame.
noise, region = ref.load_bc("fog2dnoise512.dds", alpha=True), ref.load_bc("cloudregionmask.dds", alpha=True)
state = table.recorded()
errors = []
for t in rows("WeatherTexels64.csv"):
    got = ref.coverage((int(t["ix"]) + 0.5) / 512, (int(t["iy"]) + 0.5) / 512, state, noise, region)
    errors += [abs(got[i] - float(t[c])) for i, c in enumerate("rg")]
report("coverage, CLOUDS", errors)
offsets = [rain_record["scatteringDataCPU"][str(c)] for c in (53, 54)]
bytes_only = lambda image: [[tuple(round(v * 255) / 255 for v in texel) for texel in row] for row in image]      # the study decoded to 8 bits here
got = ref.coverage(300.5 / 512, 200.5 / 512, {**table.CONSTANT, **table.sample(CURVES, 8, 12), **rain_game}, bytes_only(noise), bytes_only(region), offsets=offsets)
report("coverage, RAIN, the study's pixel", [abs(a - b) for a, b in zip(got, (0.509582, 0.214912))])
baked = ref.bake_coverage(state, noise, region)
from_map = lambda x, y: ref.sample_2d(baked, x / ref.MAP_SIZE + 0.5, y / ref.MAP_SIZE + 0.5)
exact = lambda x, y: ref.coverage(x / ref.MAP_SIZE + 0.5, 0.5 - y / ref.MAP_SIZE, state, noise, region)
profile = ref.mix_profiles(ref.load_profile(COLUMNS[4]), ref.load_profile(COLUMNS[4]), 0)
reference = ref.Reference(state, profile, from_map)
points = rows("CloudSamples96.csv")
position = {t["point"]: tuple(float(t[c]) for c in "xyz") for t in points}
report("cloud density, unquantised", [abs(reference.cloud(position[t["point"]], CAMERA)[0] - float(t["unquantized"])) for t in points])
light = [t for t in rows("HQAux84.csv") if t["Lup"]]
density = {t["point"]: float(t["unquantized"]) for t in points}
result = {t["point"]: reference.light(position[t["point"]], CAMERA, density[t["point"]]) for t in light}
report("sun visibility", [abs(result[t["point"]][0] - float(t["Lforward"])) for t in light])
report("sky visibility", [abs(result[t["point"]][1] - float(t["Lup"])) for t in light])
report("phase", [abs(reference.phase(ref.dot(ref.scale(v, 1 / math.hypot(*v)), FRAME[70][:3]), float(t["rho"])) - float(t["phi"]))
                 for t in rows("Trace432.csv") if t["phi"] for v in [ref.view_ray(int(t["ix"]), int(t["iy"]))]])

# What the material gives up by computing coverage per sample instead of reading the game's 512 x 512 map.
generator = random.Random(5)
spots = [(generator.uniform(-16000, 16000), generator.uniform(-16000, 16000)) for _ in range(2000)]
for i, label in enumerate(("layer 0", "layer 1")):
    report(f"coverage per sample against map, {label}", [abs(from_map(*spot)[i] - exact(*spot)[i]) for spot in spots])

# Wind: the game's own accumulated offsets at several moments. Its clock is read from the noise, which rises 1 m per second.
with open(GAME / "CloudStudy/ScatteringObservations.json", encoding="utf-8-sig") as file:
    moments = [m for m in json.load(file) if m["sameBoth"] and m["sameSlot"] and len(m["matchStage"]) == 113]
first, errors = moments[0], []
for m in moments[1:]:
    moved = {c: [b - a for a, b in zip(first["C"][c], m["C"][c])] for c in (53, 59, 60)}
    wind = dict(table.sample(CURVES, 4, 12), wind_speed=(first["wind"][0] + m["wind"][0]) / 2, wind_from=m["wind"][1])
    drift = ref.wind_drift(wind, -moved[59][2])
    errors += [abs(moved[c][i] + drift[k][i]) for c, k in ((59, "detail"), (60, "large")) for i in range(3)]
    errors += [abs(moved[53][0] * ref.MAP_SIZE - drift["map"][0]), abs(moved[53][1] * ref.MAP_SIZE + drift["map"][1])]
report("wind offsets, metres", errors)

# Sun: sun_orbit.py against four runtime records, at the hours their weather values give (see above).
# The recorded frame and the first wind moment hold the sun direction itself (C70). The two afternoon records hold only the
# light step (C43), which leans from straight up towards the sun: its horizontal part points along the sun's, and together
# with the orbit plane that fixes the angle along the orbit. The recorded frame holds both, as a check of that reading.
names = table.offsets()
cosine_tilt = math.cos(math.radians(sun_orbit.TILT))
along_sun = lambda v: math.degrees(math.atan2(math.hypot(v[1], v[2]), v[0]))
along_step = lambda v: math.degrees(math.atan2(v[1] / cosine_tilt, v[0]))
moment_hour = fitted_hour(4, {names[int(k, 16)]: v for k, v in first["V"].items() if int(k, 16) in names and isinstance(v, float)})[0]
clouds_record = game_block("RDR2-CloudsOnly.json")
suns = [("first wind moment", moment_hour, along_sun(first["C"][70][:3])), ("recorded frame", table.RECORDED_HOUR, along_sun(FRAME[70][:3])),
        ("recorded frame, light step", table.RECORDED_HOUR, along_step(FRAME[43][:3])),
        ("RAIN record, light step", fitted_hour(8, rain_game)[0], along_step(rain_record["scatteringDataCPU"]["43"])),
        ("CLOUDS second record, light step", fitted_hour(4, clouds_record[1])[0], along_step(clouds_record[0]["scatteringDataCPU"]["43"]))]
report("sun off its orbit plane, degrees", [abs(math.degrees(math.atan2(v[2], v[1])) - sun_orbit.TILT) for v in (first["C"][70][:3], FRAME[70][:3])])
for label, hour, measured in suns:
    print(f"sun {label}: {hour:.3f} h, {measured:.3f} deg along the orbit, model {sun_orbit.angle(hour):.3f}")
report("sun along its orbit against the model, degrees", [abs(measured - sun_orbit.angle(hour)) for _, hour, measured in suns])

print("\nray          original T / sky / sun / fill          even steps, coverage per sample")
reference.cover = exact
# The study traced these rays with every visibility at 1, so the height visibility is off here. The record has no base and falloff;
# they come from the curves at the recorded hour and do not matter at zero strength.
recorded_curves = table.sample(CURVES, table.RECORDED_WEATHER, table.RECORDED_HOUR)
reference.state = {**reference.state, "local_atmosphere_fog_shadow_amount": 0.0,
                   **{field: recorded_curves[field] for field in ("fog_shadow_base_height", "fog_shadow_falloff")}}
for t in rows("Trace6.csv"):
    direction = ref.view_ray(int(t["ix"]), int(t["iy"]))
    original = " ".join(f"{float(t[c]):.3f}" for c in ("T", "Yx", "Yy", "Yz"))
    even = "   ".join("{:4d}: {:.3f} {}".format(c, T, " ".join(f"{v:.3f}" for v in Y))
                      for c, T, Y in (reference.march(CAMERA, direction, s) for s in (192, 768)))
    print(f"{t['ix']:>4s},{t['iy']:<5s} {original}   |  {even}")

# Air and light: three captured frames (check_captures.py). The game's constants hold the sun's direction and the air per metre; its
# light buffer holds the colours the clouds and the high clouds got.
captures = Path(__file__).resolve().parents[3] / "tmp/rdr2cloud_review/capture"
air_errors, light_ratios, climate = [], [], []
for frame, weather, hour, temperature, humidity in (("10484", "MISTY", 7.443, 21.787, 0.35), ("16716", "SHOWER", 8.156, 18.083, 0.45), ("18264", "SHOWER", 8.343, 18.222, 0.45)):
    held = json.loads((captures / f"state_{frame}.json").read_text())
    c, a, p, outside = held["C"], held["A"], held["P"], 100000.0
    row = lambda i: c[4 * i:4 * i + 4]
    values = {**table.CONSTANT, **table.sample(CURVES, table.load()[0].index(weather), hour)}
    air = ref.AirLight(values, tuple(row(70)[:3]))
    pairs = list(zip(air.gas, p[347:350])) + [(air.particles, p[350]), (air.particle_height, p[344]), (values["sky_scattering_sun_intensity_multiplier"] * outside, p[345])]
    air_errors += [abs(got / want - 1) for got, want in pairs]
    sunlight = lambda at, height: [(a[at + i] * height + a[at + 4 + i]) * row(66)[i] for i in range(3)]
    game = dict(CloudSunLight=sunlight(52, ref.SUNLIGHT_HEIGHT), CirrusSunLight=sunlight(80, ref.CIRRUS_LIGHT_HEIGHT),
                CloudSunFill=[a[48 + i] * row(67)[i] for i in range(3)], CloudSkyLight=[(a[24 + i] + row(68)[i]) * row(37)[3] for i in range(3)])
    mine = air.colors(outside)
    for name, want in game.items():
        ratios = [got / goal for got, goal in zip(mine[name], want)]
        light_ratios += [abs(ratio - 1) for ratio in ratios]
        print(f"light {frame} {weather} {name}: here / game", " ".join(f"{ratio:.3f}" for ratio in ratios))
    climate += [abs(values["temperature"] - temperature), abs(values["humidity"] - humidity)]
report("air against captured frames, relative", air_errors)
report("light colours against captured frames, relative", light_ratios)
report("temperature and humidity against the look table weights", climate)
