"""Weather parameters of the 22 RDR2 weathers: what the game stores per hour and how it mixes two weathers.

The game keeps 13 half-float keys per day, at whole hours, and interpolates linearly. Mixing two weathers is linear too, wind direction
included, as plain degrees. check_reference.py compares these rules with values read from the running game.
"""
import csv
import functools
import struct
import xml.etree.ElementTree as ElementTree
from pathlib import Path

STUDY = Path("C:/Users/Dz/Documents/Codex/2026-12-19/rdr2-clouds-01a2905e-0e41-7e50-9df8-032d69fd39ca/outputs")
KEY_HOURS = (0, 4, 5, 6, 7, 9, 12, 16, 18, 19, 20, 21, 22)
RECORDED_WEATHER = 4                                    # CLOUDS, the weather of the recorded frame
RECORDED_HOUR = 7.696                                   # fitted: every parameter of the recorded frame lies on the curves at this hour

# Every parameter of a weather preset: name, the game's field as field_name() names it, meaning. The same names are used by
# the preset assets, the parameter collection and the materials. Noise channels are texture channels; the game calls B, R, G its r, g, b.
PARAMETERS = (
    ("FirstCoverageStart", "cloud_horizontal_shape_0_y", "第一层云的噪声从这个值开始有云。"),
    ("FirstCoverageFull", "cloud_horizontal_shape_0_z", "第一层云的噪声到这个值完全有云。"),
    ("SecondCoverageStart", "cloud_horizontal_shape_1_y", "第二层云的噪声从这个值开始有云。"),
    ("SecondCoverageFull", "cloud_horizontal_shape_1_z", "第二层云的噪声到这个值完全有云。"),
    ("FirstNoiseWeightB", "cloud_horizontal_shape_octave_0_x", "第一层云里噪声 B 通道的权重。"),
    ("FirstNoiseWeightR", "cloud_horizontal_shape_octave_0_y", "第一层云里噪声 R 通道的权重。"),
    ("FirstNoiseWeightG", "cloud_horizontal_shape_octave_0_z", "第一层云里噪声 G 通道的权重。"),
    ("SecondNoiseWeightB", "cloud_horizontal_shape_octave_1_x", "第二层云里噪声 B 通道的权重。"),
    ("SecondNoiseWeightR", "cloud_horizontal_shape_octave_1_y", "第二层云里噪声 R 通道的权重。"),
    ("SecondNoiseWeightG", "cloud_horizontal_shape_octave_1_z", "第二层云里噪声 G 通道的权重。"),
    ("FirstNoiseLowB", "cloud_horizontal_shape_noise_bounds_0_r_x", "第一层云里噪声 B 通道重映射的下界。"),
    ("FirstNoiseHighB", "cloud_horizontal_shape_noise_bounds_0_r_y", "第一层云里噪声 B 通道重映射的上界。"),
    ("FirstNoiseLowG", "cloud_horizontal_shape_noise_bounds_0_b_x", "第一层云里噪声 G 通道重映射的下界。"),
    ("FirstNoiseHighG", "cloud_horizontal_shape_noise_bounds_0_b_y", "第一层云里噪声 G 通道重映射的上界。"),
    ("SecondNoiseLowB", "cloud_horizontal_shape_noise_bounds_1_r_x", "第二层云里噪声 B 通道重映射的下界。"),
    ("SecondNoiseHighB", "cloud_horizontal_shape_noise_bounds_1_r_y", "第二层云里噪声 B 通道重映射的上界。"),
    ("SecondNoiseLowG", "cloud_horizontal_shape_noise_bounds_1_b_x", "第二层云里噪声 G 通道重映射的下界。"),
    ("SecondNoiseHighG", "cloud_horizontal_shape_noise_bounds_1_b_y", "第二层云里噪声 G 通道重映射的上界。"),
    ("ClearCenterStart", "cloud_map_erosion_0_x#2", "第二层云在地图中心留空，离中心这么远开始出现。单位是半张地图，负数表示不留空。"),
    ("ClearCenterEnd", "cloud_map_erosion_0_y#2", "第二层云在地图中心留空，离中心这么远完全出现。"),
    ("FirstRegionR", "cloud_region_mask_0_x", "第一层云加上区域遮罩 R 的份量。"),
    ("SecondRegionR", "cloud_region_mask_1_x", "第二层云加上区域遮罩 R 的份量。"),
    ("SecondRegionG", "cloud_region_mask_1_y", "第二层云加上区域遮罩 G 的份量。"),
    ("SecondRegionB", "cloud_region_mask_1_z", "第二层云加上区域遮罩 B 的份量。"),
    ("SecondRegionA", "cloud_region_mask_1_w", "第二层云加上区域遮罩 A 的份量。"),
    ("CloudTop", "cloud_height_top", "云顶高度，米。以上没有云也没有雨幕。"),
    ("WindShear", "cloud_wind_shear", "云顶比云底顺风偏出的水平距离，米。"),
    ("BaseNoiseLow", "cloud_large_noise_low_y", "云底处大尺度噪声重映射的下界。越高云越少。"),
    ("BaseNoiseHigh", "cloud_large_noise_low_z", "云底处大尺度噪声重映射的上界。"),
    ("TopNoiseLow", "cloud_large_noise_high_y", "云顶处大尺度噪声重映射的下界。越高云越少。"),
    ("TopNoiseHigh", "cloud_large_noise_high_z", "云顶处大尺度噪声重映射的上界。"),
    ("FirstSoftStart", "cloud_type_smooth_0_x", "第一层云边缘过渡的起点。"),
    ("FirstSoftEnd", "cloud_type_smooth_0_y", "第一层云边缘过渡的终点。和起点隔得越开，云边越软。"),
    ("SecondSoftStart", "cloud_type_smooth_x", "第二层云边缘过渡的起点。"),
    ("SecondSoftEnd", "cloud_type_smooth_y", "第二层云边缘过渡的终点。"),
    ("ErosionTopLow", "cloud_detail_noise_low_x", "细节类型为 0 处侵蚀重映射的上界。越大密度越低。"),
    ("ErosionTopHigh", "cloud_detail_noise_high_x", "细节类型为 1 处侵蚀重映射的上界。"),
    ("WarpLow", "cloud_detail_noise_low_y", "细节类型为 0 处的扰动强度，单位是小尺度噪声周期。"),
    ("WarpHigh", "cloud_detail_noise_high_y", "细节类型为 1 处的扰动强度。"),
    ("RainScale", "localized_fog_density_mult_raymarch", "雨幕密度的倍率，和 RainDensity 相乘。"),
    ("RainLightExtinction", "local_absorption", "只有雨幕没有云的地方，光按雨幕密度衰减的速度。"),
    ("RainDensity", "rain_density_falloff", "云下雨幕的密度，每米。"),
    ("RainThreshold", "rain_threshold", "第二层云的覆盖超过它的地方才有雨幕。"),
    ("SkyExtinction", "ambient_absorption", "天空光衰减。越大云底和云内越暗。"),
    ("SkyOwnDensityRelief", "ambient_absorption_local", "天空光衰减里保留当前点自身密度的比例。"),
    ("SunExtinction", "direct_light_absorption", "云内阳光衰减。越大背光面越黑。"),
    ("ThinDarkening", "powder_exponent", "稀薄处变暗的速度。越小云边越暗。"),
    ("LightStepLength", "direct_light_absorption_dist", "受光采样的基准距离，米。"),
    ("SunDirectionWeight", "direct_light_absorption_zenith_bias", "受光采样方向里太阳所占的比例。0 是正上方。"),
    ("PhaseForward", "anisotropy_high_density", "阳光前向散射的程度。越大，太阳附近的亮边越集中。"),
    ("WideLobeGain", "anisotropy_low_mult", "宽瓣散射的倍率。"),
    ("WideLobeThinGain", "secondary_phase_density_mult", "宽瓣散射在稀薄处的倍率。"),
    ("BackLightFloor", "backscatter_intensity", "浓密处的相位下限。越大背着太阳看的云越亮。"),
    ("BackLightDensity", "density_backscatter_ratio", "相位下限达到最大时的密度。"),
    ("HeightShadowAmount", "local_atmosphere_fog_shadow_amount", "低处压暗的强度。0 不压暗，1 在基准高度以下全黑。"),
    ("HeightShadowBase", "fog_shadow_base_height", "低处压暗最强的高度，米。再往下都一样暗。"),
    ("HeightShadowFalloff", "fog_shadow_falloff", "从基准高度往上多少米压暗减到 0。"),
    ("CloudShadowExponent", "cloud_shadow_exponent", "云影图的压暗速度：深度按 e^(它 ÷ 318000 × 深度) 编码。越大，挡光处下面越快变暗。"),
    ("CloudShadowBase", "cloud_shadow_base", "云影图以外的阳光可见度。图的外圈 10% 渐变到它。"),
    ("CloudShadowDarkening", "cloud_shadow_darkening_fog", "云影加深：可见度乘 1 + 它再减去它。越大阴影越黑、边越硬。"),
    ("CloudShadowStrength", "cloud_shadow_alpha_scattering", "云影最多挡掉多少阳光。云影可见度不低于 1 − 它。"),
    ("HighHazeDensity", "cloud_cirrostratus_density", "高空薄幕在地平线处的不透明度。"),
    ("HighHazeFalloff", "cloud_cirrostratus_falloff", "高空薄幕从地平线往上变淡的速度。"),
    ("CirrusAmountR", "cloud_cirrus_density_x", "卷云贴图 R 那种云的份量。"),
    ("CirrusAmountG", "cloud_cirrus_density_y", "卷云贴图 G 那种云的份量。"),
    ("CirrusForward", "anisotropy_cirrus", "高空云的前向散射程度。"),
    ("CirrusPhaseFloor", "phase_min_cirrus", "卷云的相位下限。"),
    ("HazeHeight", "fog_height", "低空薄雾在这个高度以下最浓，米。"),
    ("HazeFalloff", "fog_falloff", "低空薄雾从 HazeHeight 往上多少米减到 0。"),
    ("HazeDensity", "fog_density", "低空薄雾最浓处的密度，每米，还要乘 RainScale。"),
    ("GradeTop", "postfx_grad_top_col_mult", "调色前画面顶端的亮度倍率。"),
    ("GradeMiddle", "postfx_grad_middle_col_mult", "调色前画面中间的亮度倍率。"),
    ("GradeBottom", "postfx_grad_bottom_col_mult", "调色前画面底端的亮度倍率。"),
    ("GradeMidpoint", "postfx_grad_midpoint", "GradeMiddle 在画面多高的位置，从顶端往下，0 到 1。"),
    ("VignetteKept", "postfx_vignette_intensity", "暗角最深处保留的亮度。"),
    ("Temperature", "temperature", "气温，摄氏度。和湿度一起选调色表。"),
    ("Humidity", "humidity", "湿度。和气温一起选调色表。"),
    ("ExposureOffset", "postfx_exposure", "自动曝光加多少档。"),
    ("ExposureFloor", "postfx_exposure_min", "曝光的下限，2 的幂：亮度（尼特）乘 2 的这个次方后进色调曲线。明亮的白天停在下限。"),
    ("LocalExposure", "postfx_exposure_perpixel_amount", "曝光里按每个像素自己的亮度定的那一份，0 到 1。"))
# The part of a preset the controller turns into the sky's air and the light the clouds get through it. The materials only get the light.
AIR_PARAMETERS = (
    ("SunOutput", "sky_scattering_sun_intensity_multiplier", "太阳在大气层外的强度倍率。夜里是 0。"),
    ("GasDivisor", "sky_scattering_molecule_desnity_scaler", "空气散射系数要除以它。越大空气越稀。"),
    ("GasWavelengthR", "sky_scattering_red_wavelength", "红色通道的波长，纳米。空气散射和波长的四次方成反比：越短，天空里的红色越多。"),
    ("GasWavelengthG", "sky_scattering_green_wavelength", "绿色通道的波长，纳米。"),
    ("GasWavelengthB", "sky_scattering_blue_wavelength", "蓝色通道的波长，纳米。"),
    ("GasTintR", "sky_scattering_sky_col_r", "空气散射光的染色 R。"),
    ("GasTintG", "sky_scattering_sky_col_g", "空气散射光的染色 G。"),
    ("GasTintB", "sky_scattering_sky_col_b", "空气散射光的染色 B。"),
    ("Ozone", "sky_scattering_ozone_concentration", "臭氧浓度倍率。"),
    ("ParticleDensity", "sky_scattering_aerosol_density_scale", "霾的浓度倍率。"),
    ("ParticleGain", "sky_scattering_aerosol_absorption_scale", "霾的浓度再乘 1 加它。"),
    ("ParticleTintR", "sky_scattering_sun_col_r", "霾散射光的染色 R。"),
    ("ParticleTintG", "sky_scattering_sun_col_g", "霾散射光的染色 G。"),
    ("ParticleTintB", "sky_scattering_sun_col_b", "霾散射光的染色 B。"),
    ("ParticleHeight", "sky_scattering_aerosol_height", "霾往上变稀到 1/e 的高度，千米。"),
    ("ParticleForward", "sky_scattering_mie_scatter", "霾的前向散射程度。"),
    ("AirDistanceScale", "sky_scattering_far_clip_multiplier", "空气看起来有多厚：视线上的距离乘它。"),
    ("AirKeptInShadow", "sky_scattering_shadow_filter", "云影里的空气保留多少自己的光。"),
    ("SunColorR", "direct_light_color_r", "阳光染色 R。"),
    ("SunColorG", "direct_light_color_g", "阳光染色 G。"),
    ("SunColorB", "direct_light_color_b", "阳光染色 B。"),
    ("SunStrength", "direct_light_intensity", "阳光倍率。"),
    ("SunTintKept", "dir_transmittance_col_mult", "云上的阳光保留多少大气颜色。0 是白光。"),
    ("SunDimmingKept", "dir_transmittance_intensity_mult", "云上的阳光保留多少大气衰减。0 是不衰减。"),
    ("SkyColorR", "sky_col_r", "天空光染色 R。"),
    ("SkyColorG", "sky_col_g", "天空光染色 G。"),
    ("SkyColorB", "sky_col_b", "天空光染色 B。"),
    ("SkyStrength", "sky_intensity", "天空光倍率。"),
    ("SkyDarkening", "fog_isotropic_phase", "天空光要除以它。"),
    ("CirrusDimming", "cirrus_dir_transmittance_intensity_mult", "高空云上的阳光保留多少大气衰减。"),
    ("FillStrength", "dir_light_scattering_strength", "天顶附近的天空给云补光的倍率。"))
# The part of a preset that moves the clouds. The controller integrates it; the materials only get the distance.
WIND_PARAMETERS = (
    ("WindSpeed", "wind_speed", "风速，米每秒。取原作最小和最大风速的中间值。"),
    ("WindFromDirection", "wind_from", "风的来向，度，从正北顺时针量。"),
    ("LargeWindScale", "large_scale_wind_velocity_scale", "大尺度噪声的移动倍率。"),
    ("LargeRiseSpeed", "large_scale_wind_vertical_speed", "大尺度噪声的上升速度，米每秒。"),
    ("DetailWindScale", "cloud_detail_wind_velocity_scale", "小尺度噪声的移动倍率。"),
    ("DetailRiseSpeed", "cloud_detail_wind_vertical_speed", "小尺度噪声的上升速度，米每秒。"))
PROFILE_ROW = "ProfileRow"                              # a preset also names its row in T_RDR2Weather_Profiles
# Fields the formulas need but the table leaves out, because every weather and hour holds the same value.
CONSTANT = {"cloud_density": 1.0, "cloud_height": 200.0, "cloud_map_erosion_0_x": -1.0, "cloud_map_erosion_0_y": -0.5,
            "cloud_horizontal_shape_noise_bounds_0_g_x": 0.0, "cloud_horizontal_shape_noise_bounds_0_g_y": 1.0,
            "cloud_horizontal_shape_noise_bounds_1_g_x": 0.0, "cloud_horizontal_shape_noise_bounds_1_g_y": 1.0,
            "cloud_region_mask_0_y": 0.0, "cloud_region_mask_0_z": 0.0, "cloud_region_mask_0_w": 0.0,
            "cirrus_dir_transmittance_col_mult": 1.0, "cloud_wind_velocity_scale_0": 1.0, "cloud_wind_velocity_scale_1": 1.0}


# The look tables follow temperature and humidity, which the game takes from the region as well. The captured frames lie in the first of
# these regions; a weather that never comes there takes the next one that knows it.
REGIONS = "scarlettMeadows5", "westGrizzlies", "newaustin_west"
GROUND = 80.0                                           # m, the height the captured frames were taken at; it is colder further up


def half(value): return struct.unpack("<e", struct.pack("<e", float(value)))[0]


def _read(name):
    with open(STUDY / name, encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file))


@functools.cache
def _game_fields():
    """Every field name of the game's atmosphere block, as the game spells it."""
    return frozenset(row["名称"] for row in _read("UE-Cloud-Guide/AtmosphereBindings.csv"))


def field_name(game_name, occurrence):
    """The name used here for one of the game's fields. The "local_atmosphere_" prefix is dropped, except where the shorter name is
    itself a game field: local_atmosphere_fog_shadow_amount (the height visibility's strength) and fog_shadow_amount are different
    parameters. "#2" marks the second entry of a field the game repeats."""
    short = game_name.removeprefix("local_atmosphere_")
    name = game_name if short != game_name and short in _game_fields() else short
    return name + ("#2" if occurrence == "2" else "")


def _climate():
    """{weather: (temperature at every KEY_HOURS, humidity)}. The game keeps 24 temperatures a day; the 13 keys miss them by at most 0.8 degrees."""
    data = STUDY / "Original"
    config = ElementTree.parse(data / "common_0.rpf/data/weatherTemperatureConfig.xml").getroot()
    hourly = [float(value) for value in config.findtext("TemperatureSamples").split()]
    height = {entry.tag: float(entry.get("value")) for entry in config.find("AltitudeRange")}
    towards = lambda a, b, share: a + (b - a) * share
    up = ((GROUND - height["RangeStart"]) / (height["RangeEnd"] - height["RangeStart"])) ** height["PowerCurve"]
    target, flatten = (towards(height[f"{name}AtStart"], height[f"{name}AtEnd"], up) for name in ("Target", "Flatten"))
    places = {item.findtext("regionName"): item for item in ElementTree.parse(data / "common_0.rpf/data/regionTemperatureInfo.xml").findall("regionInfo/Item")}
    settings = {place: {item.findtext("weatherName").upper(): {entry.tag: float(entry.get("value")) for entry in item.find("temperatureSettings")}
                        for item in places[place].findall("temperatureModifiers/Item")} for place in REGIONS}
    found = {}
    for item in ElementTree.parse(data / "update_1.rpf/common/data/levels/rdr3/weather.xml").findall("WeatherTypes/Item"):
        name = item.findtext("Name").upper()
        place = next((place for place in REGIONS if name in settings[place]), None)
        if place:
            own = settings[place][name]
            found[name] = ([towards(towards(hourly[hour], target, flatten), own["TemperatureTarget"], own["TemperatureFlatten"]) for hour in KEY_HOURS],
                           float(places[place].find("regionHumidity").get("value")) + float(item.find("Humidity").get("value")))
    return found


def load():
    """(weather names, atlas columns, curves[weather][field] = 13 values at KEY_HOURS), weathers in the game's index order."""
    atlas = _read("Parameters/WeatherAtlas22.csv")
    names, columns = [row["Weather"] for row in atlas], [int(row["AtlasX_0based"]) for row in atlas]
    index = {row["MainCycle"].lower(): i for i, row in enumerate(atlas)}
    curves = [{} for _ in names]
    for row in _read("Parameters/Atmosphere.csv") + _read("UE-Cloud-Guide/AdjacentCurves.csv"):
        if row["Archive"] == "update_1.rpf" and row["Region"] == "GLOBAL" and row["XML"].lower() in index:
            curves[index[row["XML"].lower()]][field_name(row["Field"], row["Occurrence"])] = [half(row[f"S{k:02d}"]) for k in range(13)]
    for row in _read("Parameters/Weather.csv"):
        if row["Archive"] == "update_1.rpf":
            own = curves[names.index(row["Name"])]
            own["wind_speed"] = [(float(row["WindMin"]) + float(row["WindMax"])) / 2] * 13
            own["wind_from"] = [float(row["WindAngle"])] * 13
    cycles = STUDY / "Original/update_1.rpf/common/data/timecycle"
    for cycle, i in index.items():                       # the sky's air and the picture's grading are only in the original files
        everywhere = next(r for r in ElementTree.parse(cycles / cycle).getroot().iter("region") if r.get("name") == "GLOBAL")
        curves[i].update({entry.tag: [half(value) for value in entry.text.split()] for entry in everywhere if entry.tag.startswith(("sky_scattering_", "postfx_"))})
    climate = _climate()
    for name, own in zip(names, curves):
        own["temperature"], humidity = climate[name.upper()]
        own["humidity"] = [humidity] * 13
    return names, columns, curves


def sample(curves, weather, hour):
    """Parameters of one weather at any hour, 0 to 24."""
    last = max(i for i, key in enumerate(KEY_HOURS) if key <= hour % 24)
    start, end = KEY_HOURS[last], KEY_HOURS[last + 1] if last < 12 else 24
    share = (hour % 24 - start) / (end - start)
    return {field: keys[last] + (keys[(last + 1) % 13] - keys[last]) * share for field, keys in curves[weather].items()}


def mix(a, b, blend): return {field: a[field] + (b[field] - a[field]) * blend for field in a}


def recorded():
    """Parameters of the recorded frame as the running game held them, V values of record A."""
    values = {}
    for row in _read("UE-Cloud-Guide/AtmosphereBindings.csv"):
        if row["样本A原值"]:
            values[field_name(row["名称"], row["同名次序"])] = float(row["样本A原值"])
    return values


def offsets():
    """Runtime offset of each field in the game's atmosphere block."""
    return {int(row["V候选偏移"], 16): field_name(row["名称"], row["同名次序"]) for row in _read("UE-Cloud-Guide/AtmosphereBindings.csv")}
