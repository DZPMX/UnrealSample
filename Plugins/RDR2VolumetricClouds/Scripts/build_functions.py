"""Build the parameter collection and the material functions of the RDR2 clouds from stock nodes. Run in a commandlet; existing assets stop it.

Formulas match cloud_reference.py. Positions are in game axes and metres. Nothing here knows about weathers: every value comes from the
collection that BP_RDR2WeatherController writes. Its defaults are the recorded frame, so the clouds also show in a level without controller.
"""
import math
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *
import cloud_reference as ref

# ------------------------------------------------------------------------------------------------ parameter collection
if assets.does_asset_exist(COLLECTION):
    raise RuntimeError(f"{COLLECTION} exists, remove it first")
collection = tools.create_asset(COLLECTION.rsplit("/", 1)[1], ROOT, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
recorded = table.sample(table.load()[2], table.RECORDED_WEATHER, table.RECORDED_HOUR)
angle = math.radians(recorded["wind_from"])
frame = ref.ShadowProjection((0.0, 0.0, 0.0), ref.FRAME[70][:3], recorded["cloud_height_top"])     # the recorded sun over the world origin
still = dict(ProfileRows=(table.RECORDED_WEATHER, table.RECORDED_WEATHER, 0), Upwind=(math.sin(angle), math.cos(angle), 0),
             CloudShadowCenter=frame.center, CloudShadowAcross=frame.across, CloudShadowAlong=frame.along, CloudShadowDown=frame.down,
             **ref.AirLight({**table.CONSTANT, **recorded}, ref.FRAME[70][:3]).colors())


def entry(kind, name, default):
    made = kind()
    made.set_editor_properties(dict(parameter_name=name, default_value=default))
    return made


collection.set_editor_property("scalar_parameters", [entry(unreal.CollectionScalarParameter, name, recorded[field]) for name, field, _ in table.PARAMETERS])
collection.set_editor_property("vector_parameters", [entry(unreal.CollectionVectorParameter, name, unreal.LinearColor(*still.get(name, (0, 0, 0)), 0)) for name in DRIVEN])
print("RDR2CLOUD", collection.get_path_name(), assets.save_loaded_asset(collection, False))


def noise(g, group, position, period, offset, displacement=None):
    """Cloud noise, 32 texels cubed and tiling, at a world period in metres."""
    uvw = (position + offset) / period
    if displacement is not None:
        uvw = uvw + displacement
    return g.texture(group, "CloudNoise", f"{TEX}/VT_RDR2Cloud_Noise", uvw, "云噪声，32 立方，四方连续，线性，只读 R。大尺度形状和小尺度侵蚀共用。", volume=True).R


def detail_offset(g):
    return g.channels(g.vector(EROSION, "DetailNoiseOffset", (523.46985, 1271.86243, -1912.17822), START,
                               "小尺度噪声在起始时刻的位移，米，游戏坐标。"), "rgb")


def erosion_top(g, detail_type): return g.lerp(g.weather("ErosionTopLow"), g.weather("ErosionTopHigh"), detail_type)


def erode(g, base, threshold, top):
    """Density left after erosion. The guard only acts where threshold and top meet, where the game divides by zero."""
    return g.saturate((base - threshold) / g.maximum(top - threshold, 0.00001))


# ------------------------------------------------------------------------------------------------ layer height
g = CloudGraph("MF_RDR2Weather_LayerHeight")
g.open("[01] 云层内高度", "球面半径减去星球半径和云底。0 是云底，1 是云底往上 1300 米。球心和原作一样跟着相机，走到哪里头顶的云都一样高。", 0, 0)
position = g.input("Position", FLOAT3, "游戏坐标，米。")
center = g.game_position(g.node("CameraPositionWS"))
planet, base, thickness = (g.shared(name) for name in ("PlanetRadius", "CloudBase", "CloudThickness"))
from_center = g.join(g.channels(position, "rg") - g.channels(center, "rg"), g.channels(position, "b") + planet)
altitude = g.length(from_center) - planet
g.output("LayerHeight", g.saturate((altitude - base) / thickness), "云层内高度，0 到 1。")
g.output("Altitude", altitude, "沿球面的海拔，米。")
g.finish()

# ------------------------------------------------------------------------------------------------ horizontal coverage
g = CloudGraph("MF_RDR2Weather_Coverage")
g.open("[01] 地图坐标", "原作的覆盖图往南为正，所以 Y 取反。风的位移两层相同。", 0, 0)
position = g.input("WeatherPosition", FLOAT2, "读水平覆盖的位置，已加风切变，游戏坐标，米。")
map_size = g.shared("WeatherMapSize")
south = g.node("Constant2Vector", r=1, g=-1) / map_size
offset = g.channels(g.vector(SHAPE, "CoverageOffset", (-0.26622453, 0.22739191), START, "水平覆盖的噪声在起始时刻的位移，单位是一个周期。"), "rg")
g.publish("MapPlace", position * south + 0.5)
g.publish("NoiseOffset", offset + g.weather("MapDrift", "rg") * south)
for index, (layer, title, sign) in enumerate((("First", "[02] 第一层", 1.0), ("Second", "[03] 第二层", -1.0))):
    g.open(title, "噪声三个通道重映射、加权求和，再过门限。" + ("第二层把同一张噪声反着读，所以两层的图案不同。" if index else ""), 1, index)
    sampled = g.texture(SHAPE, "CoverageNoise", f"{TEX}/T_RDR2Weather_CoverageNoise", g.use("MapPlace") * sign + g.use("NoiseOffset"),
                        "水平覆盖用的噪声，线性半精度，RGB 是三种尺度。")
    octaves = g.join(g.join(g.remap(sampled.B, g.weather(f"{layer}NoiseLowB"), g.weather(f"{layer}NoiseHighB")), sampled.R),
                     g.remap(sampled.G, g.weather(f"{layer}NoiseLowG"), g.weather(f"{layer}NoiseHighG")))
    amount = g.saturate(g.dot(octaves, g.weathers(*(f"{layer}NoiseWeight{c}" for c in "BRG"))))
    g.publish(f"{layer}Shape", g.smoothstep(g.weather(f"{layer}CoverageStart"), g.weather(f"{layer}CoverageFull"), amount))
g.open("[04] 地图中心与区域", "第二层可以在地图中心留空。区域遮罩固定在地图上，不随风动。", 2, 0)
region = g.texture(SHAPE, "RegionMask", f"{TEX}/T_RDR2Weather_RegionMask", g.use("MapPlace"), "地图上四个区域的遮罩，线性半精度。R 是山区。")
mountains = g.scalar(SHAPE, "MountainClouds", 1, -1, 1, "原作山区云修饰项的值，三次运行时记录里都是 1", "山区上空额外的固定云。0 关闭。")
from_middle = g.length(g.unary("Frac", g.use("MapPlace")) * 2.0 - 1.0)
first = g.saturate(g.use("FirstShape") + region.R * (g.weather("FirstRegionR") + mountains))
second = g.saturate(g.use("SecondShape") * g.smoothstep(g.weather("ClearCenterStart"), g.weather("ClearCenterEnd"), from_middle)
                    + g.dot(region.RGBA, g.weathers(*(f"SecondRegion{c}" for c in "RGBA"))))
g.output("Coverage", g.join(first, second), "两层的水平覆盖，0 到 1。R 是第一层，G 是第二层。")
g.finish()

# ------------------------------------------------------------------------------------------------ uneroded shape
PROFILES = len(table.load()[0])                        # rows of the height profile texture
g = CloudGraph("MF_RDR2Weather_Shape")
g.open("[00] 输入", "都是游戏坐标。", 0, 0)
g.publish("Position", g.input("Position", FLOAT3, "读大尺度噪声的位置，游戏坐标，米。"))
g.publish("WeatherPosition", g.input("WeatherPosition", FLOAT2, "读水平覆盖的位置，已加风切变，游戏坐标，米。"))
g.publish("LayerHeight", g.input("LayerHeight", FLOAT1, "云层内高度，0 到 1。"))
g.open("[01] 水平覆盖与高度剖面", "两层覆盖各自和剖面的 R、G 比较，再按剖面 B 合成。过渡时混合两条完整剖面。", 1, 0)
covered = g.run("MF_RDR2Weather_Coverage", WeatherPosition=g.use("WeatherPosition"))("Coverage")
rows = g.weather("ProfileRows", "rgb")
profile = g.lerp(*(g.texture(SHAPE, "HeightProfiles", f"{TEX}/T_RDR2Weather_Profiles", g.join(g.use("LayerHeight"), (g.channels(rows, c) + 0.5) / PROFILES),
                             "22 种天气的高度剖面，线性，每行一种，横轴从云底到云顶。R、G 两层覆盖门限，B 第二层权重，A 细节类型。").RGBA for c in "rg"), g.channels(rows, "b"))
first_gate, second_gate = g.one_minus(g.channels(profile, "r")), g.one_minus(g.channels(profile, "g"))
first = g.smoothstep(first_gate + g.weather("FirstSoftStart"), first_gate + g.weather("FirstSoftEnd"), g.channels(covered, "r"))
second = g.smoothstep(second_gate + g.weather("SecondSoftStart"), second_gate + g.weather("SecondSoftEnd"), g.channels(covered, "g"))
g.publish("WideShape", g.minimum(first + g.channels(profile, "b") * second, 1.0))
g.output("DetailType", g.channels(profile, "a"), "剖面 A，0 到 1。控制小尺度侵蚀的强弱。")
g.output("SecondCoverage", g.channels(covered, "g"), "第二层的水平覆盖，0 到 1。雨幕用它。")
g.open("[02] 大尺度噪声", "噪声按高度变化的上下界重映射后，乘到大轮廓上。", 1, 1)
offset, period = g.large_noise_offset(), g.shared("LargeNoisePeriod")
bounds = g.lerp(g.weathers("BaseNoiseLow", "BaseNoiseHigh"), g.weathers("TopNoiseLow", "TopNoiseHigh"), g.use("LayerHeight"))
large = noise(g, SHAPE, g.use("Position"), period, offset - g.weather("LargeNoiseDrift", "rgb"))
g.output("BaseDensity", g.use("WideShape") * g.remap(large, *g.split(bounds, "rg")), "侵蚀前的密度，0 到 1。")
g.finish()

# ------------------------------------------------------------------------------------------------ erosion
g = CloudGraph("MF_RDR2Weather_Erode")
g.open("[01] 小尺度侵蚀", "用小尺度噪声当门限重映射密度。细节类型越大，保留得越实。", 0, 0)
base = g.input("BaseDensity", FLOAT1, "侵蚀前的密度。")
detail_type = g.input("DetailType", FLOAT1, "剖面 A，0 到 1。")
position = g.input("Position", FLOAT3, "游戏坐标，米。")
displacement = g.input("Displacement", FLOAT3, "噪声坐标的扰动，单位是噪声周期。受光采样点用 0。")
displacement.node.set_editor_property("use_preview_value_as_default", True)
period = g.scalar(EROSION, "DetailNoisePeriod", 500, 50, 5000, STORED, "小尺度噪声的重复周期，米。越小边缘越碎。")
threshold = g.one_minus(noise(g, EROSION, position, period, (detail_offset(g) - g.weather("DetailNoiseDrift", "rgb")) * 1.5, displacement))
g.output("Density", erode(g, base, threshold, erosion_top(g, detail_type)), "侵蚀后的密度，每米。")
g.finish()

# ------------------------------------------------------------------------------------------------ view sample density
g = CloudGraph("MF_RDR2Weather_Density")
g.open("[01] 风切变与大轮廓", "云越高，读水平覆盖的位置越往来风方向偏，云顶因此顺风倾斜。", 0, 0)
position = g.input("Position", FLOAT3, "游戏坐标，米。")
g.publish("Position", position)
place = g.run("MF_RDR2Weather_LayerHeight", Position=position)
height = place("LayerHeight")
sheared = g.channels(position, "rg") + g.weather("Upwind", "rg") * g.weather("WindShear") * height
shaped = g.run("MF_RDR2Weather_Shape", Position=position, WeatherPosition=sheared, LayerHeight=height)
g.publish("DetailType", shaped("DetailType"))
g.publish("BaseAboveCloudBase", shaped("BaseDensity") * g.step(0.0000001, height))
g.output("ShearedPosition", g.join(sheared, g.channels(position, "b")), "加过风切变的位置，供受光采样使用。")
g.output("LayerHeight", height, "云层内高度，0 到 1。")
g.output("Altitude", place("Altitude"), "沿球面的海拔，米。")
g.output("SecondCoverage", shaped("SecondCoverage"), "第二层的水平覆盖，0 到 1。")
g.open("[02] 两个平面的扰动与侵蚀", "扰动贴图在水平面和竖直面各读一次，推歪小尺度噪声的坐标。", 1, 0)
period = g.scalar(EROSION, "WarpPeriod", 2000, 100, 10000, STORED, "扰动贴图的重复周期，米。")
across = (g.use("Position") + detail_offset(g) - g.weather("DetailNoiseDrift", "rgb")) / period
top_view, side_view = (g.texture(EROSION, "WarpNoise", f"{TEX}/T_RDR2Cloud_Warp", g.channels(across, plane),
                                 "扰动贴图，线性，RGB 是三个方向的位移，0.5 为零。").RGB for plane in ("rg", "rb"))
warp = ((top_view + side_view) * 2.0 - 2.0) * g.lerp(g.weather("WarpLow"), g.weather("WarpHigh"), g.use("DetailType"))
eroded = g.run("MF_RDR2Weather_Erode", BaseDensity=g.use("BaseAboveCloudBase"), DetailType=g.use("DetailType"), Position=g.use("Position"), Displacement=warp)
g.output("Density", eroded("Density"), "云的密度，每米。")
g.finish()

# ------------------------------------------------------------------------------------------------ light visibility
g = CloudGraph("MF_RDR2Weather_LightVisibility")
g.open("[00] 输入", "位置已加过一次风切变，受光采样点不再重复加。", 0, 0)
g.publish("Sheared", g.input("ShearedPosition", FLOAT3, "加过风切变的位置，游戏坐标，米。"))
g.publish("Density", g.input("Density", FLOAT1, "当前点的云密度。"))
g.publish("LightOffset", g.input("LightOffset", FLOAT3, "受光采样的基准位移，米，游戏坐标。五个点在它的 0.25、0.5、1、2、4 倍处。"))


def shape_at(q):
    return g.run("MF_RDR2Weather_Shape", Position=q, WeatherPosition=g.channels(q, "rg"),
                 LayerHeight=g.run("MF_RDR2Weather_LayerHeight", Position=q)("LayerHeight"))


for row, (k, weight) in enumerate(((0.25, 0.1), (0.5, 0.2), (1, 0.4), (2, 0.8), (4, 1.6)), 1):
    g.open(f"[{row:02d}] 受光采样点 {k:g} 倍", f"大轮廓密度加侵蚀后密度，权重 {weight:g}。这里不做坐标扰动。", 1 + (row - 1) % 2, (row - 1) // 2)
    q = g.use("Sheared") + g.use("LightOffset") * k
    shaped = shape_at(q)
    eroded = g.run("MF_RDR2Weather_Erode", BaseDensity=shaped("BaseDensity"), DetailType=shaped("DetailType"), Position=q)
    blocked = shaped("BaseDensity") + eroded("Density")
    g.publish(f"Weighted{row}", blocked * weight)
    if k == 1:
        g.publish("NearDensity", blocked + g.use("Density"))
g.open("[06] 天空方向采样点", "正上方一个点，侵蚀门限固定，不读小尺度噪声。", 2, 2)
rise = g.scalar(LIGHT, "SkySampleHeight", 100, 10, 1000, STORED, "判断天空遮挡的采样点高出多少，米。")
shaped = shape_at(g.use("Sheared") + g.constant3(0, 0, 1) * rise)
g.publish("DensityAbove", erode(g, shaped("BaseDensity"), 0.15, erosion_top(g, shaped("DetailType"))))
g.open("[07] 合成可见度", "阳光按五点加权衰减，再乘薄处变暗的一项。天空光看近点和上方点。", 3, 0)
weighted = [g.use(f"Weighted{i}") for i in range(1, 6)]
total = weighted[0] + weighted[1] + weighted[2] + weighted[3] + weighted[4]
sun = g.exp(-(total * g.weather("SunExtinction"))) * g.one_minus(g.exp(-(g.use("NearDensity") * g.weather("ThinDarkening"))))
above = g.use("NearDensity") - g.use("Density") * g.one_minus(g.weather("SkyOwnDensityRelief")) + g.use("DensityAbove") * 3.0
g.output("SunVisibility", sun, "阳光可见度，0 到 1。")
g.output("SkyVisibility", g.exp(-(above * g.weather("SkyExtinction"))), "天空光可见度，0 到 1。")
g.finish()

# ------------------------------------------------------------------------------------------------ cloud shadow map
g = CloudGraph("MF_RDR2Weather_CloudShadow")
g.open("[01] 云影图上的位置", "云影图横跨阳光，宽 10 公里，中心在视点正下方那束阳光进入云顶的地方。深度从图面沿阳光往下量。", 0, 0)
center, across, along, down = g.shadow_frame(g.shadow_view())
offset = g.input("ShearedPosition", FLOAT3, "加过风切变的位置，游戏坐标，米。") - center
place = g.join(g.dot(across, offset), g.dot(along, offset)) / ref.SHADOW_WIDTH + 0.5
g.publish("Place", place)
g.publish("Depth", g.dot(down, offset))
g.publish("Edge", g.maximum(*g.split(g.unary("Abs", place * 2.0 - 1.0), "rg")))
g.open("[02] 读图", "图里存的是 e^(系数 × 光被挡掉处的深度)，除以 e^(系数 × 自己的深度)：在挡光处下面越深越暗。再按天气加深。", 1, 0)
stored = g.texture(LIGHT, "CloudShadowMap", f"{TEX}/RT_RDR2Weather_CloudShadow", g.use("Place"),
                   "云影图，天气控制器每帧画。R 是编码后的深度，正指数，不截到 0 到 1。").R
lit = g.saturate(stored / g.exp(g.weather("CloudShadowExponent") / ref.SHADOW_EXPONENT_SCALE * g.use("Depth")))
darkening = g.weather("CloudShadowDarkening")
g.publish("Lit", g.saturate(lit * (darkening + 1.0) - darkening))
g.open("[03] 图边与下限", "外圈 10% 渐变到天气给的图外值，图外就是它。平方后不低于天气允许的最暗值。", 2, 0)
faded = g.lerp(g.use("Lit"), g.weather("CloudShadowBase"), g.saturate((g.use("Edge") - ref.SHADOW_EDGE) * 10.0))
g.output("Visibility", g.maximum(faded * faded, g.one_minus(g.weather("CloudShadowStrength"))), "云影给阳光的可见度，0 到 1。")
g.finish()

# ------------------------------------------------------------------------------------------------ height visibility
g = CloudGraph("MF_RDR2Weather_HeightVisibility")
g.open("[01] 低处压暗", "低于基准高度最暗，往上衰减距离后不再压暗。", 0, 0)
height = g.input("Height", FLOAT1, "游戏高度，米。")
shadow = g.unary("SquareRoot", g.saturate(g.one_minus((height - g.weather("HeightShadowBase")) / g.weather("HeightShadowFalloff"))))
unshadowed = g.one_minus(shadow * g.weather("HeightShadowAmount"))
g.output("Visibility", unshadowed * unshadowed, "这个高度的光还剩多少，0 到 1。")
g.finish()

# ------------------------------------------------------------------------------------------------ air in front of the clouds
AIR_SAMPLES = 4
g = CloudGraph("MF_RDR2Weather_LitAir")
g.open("[01] 视点到采样点", "这一段路上被阳光照到的比例，按云影图和低处压暗在路上均匀取几点平均。", 0, 0)
position = g.input("Position", FLOAT3, "采样点，游戏坐标，米。")
g.publish("Camera", g.game_position(g.node("CameraPositionWS")))
g.publish("Reach", position - g.use("Camera"))
for index in range(AIR_SAMPLES):
    part = (index + 0.5) / AIR_SAMPLES
    g.open(f"[{index + 2:02d}] 路上 {part:g} 处", "云影乘低处压暗。", 1, index)
    spot = g.use("Camera") + g.use("Reach") * part
    g.publish(f"Lit{index}", g.run("MF_RDR2Weather_CloudShadow", ShearedPosition=spot)("Visibility")
              * g.run("MF_RDR2Weather_HeightVisibility", Height=g.channels(spot, "b"))("Visibility"))
g.open(f"[{AIR_SAMPLES + 2:02d}] 空气剩下的光", "照不到的部分按天气保留一点，偏天空光的颜色。", 2, 0)
total = g.use("Lit0")
for index in range(1, AIR_SAMPLES):
    total = total + g.use(f"Lit{index}")
g.output("Kept", g.lerp(g.weather("AirInShadow", "rgb"), g.constant3(1, 1, 1), total / AIR_SAMPLES), "空气自己的光乘它，RGB。")
g.finish()

# ------------------------------------------------------------------------------------------------ high clouds
g = CloudGraph("MF_RDR2Weather_HighClouds")
g.open("[01] 视线与高空球面的交点", "卷云在一层球面上。地平线以下的视线按地平线算。", 0, 0)
view = g.input("ViewDirection", FLOAT3, "视线方向，单位向量，游戏坐标。")
sun_direction = g.input("SunDirection", FLOAT3, "指向太阳的单位向量，游戏坐标。")
camera = g.input("CameraPosition", FLOAT3, "相机位置，游戏坐标，米。")
planet = g.shared("PlanetRadius")
shell = g.scalar(HIGH, "CirrusAltitude", 8000, 2000, 20000, STORED, "卷云的高度，米。")
period = g.scalar(HIGH, "CirrusPeriod", 1 / 1.2000000424450263e-05, 10000, 400000, STORED, "卷云贴图一个周期的边长，米。")
offset = g.channels(g.vector(HIGH, "CirrusOffset", (-0.14453408, 0), START, "卷云贴图在起始时刻的位移，单位是一个周期。"), "rg")
up = g.channels(view, "b")
from_center = g.channels(camera, "b") + planet
along = from_center * up
outer = planet + shell
distance = g.unary("SquareRoot", along * along - (from_center - outer) * (from_center + outer)) - along
hit = g.channels(camera, "rg") + g.channels(view, "rg") * distance - g.weather("CirrusDrift", "rg")
g.publish("Place", hit / period + offset)
g.publish("Up", up)
g.publish("Cosine", g.dot(view, sun_direction))
g.open("[02] 卷云", "两种云按贴图 B 混合。靠近地平线用更模糊的贴图层级。", 1, 0)
blur = g.maximum((0.2 - g.use("Up")) * 5.0, 0.0) * 4.0
desc = "高空卷云，线性。R 是薄云，G 是另一种云，B 决定两者各占多少。"
share = g.texture(HIGH, "CirrusMap", f"{TEX}/T_RDR2Weather_Cirrus", g.use("Place"), desc, mip=blur).B
kinds = g.texture(HIGH, "CirrusMap", f"{TEX}/T_RDR2Weather_Cirrus", g.use("Place") * 2.0, desc, mip=blur)
opacity = g.saturate(g.lerp(kinds.G * g.weather("CirrusAmountG"), kinds.R * g.weather("CirrusAmountR"), share)) * g.step(0.0000001, g.use("Up"))
forward = g.weather("CirrusForward")
narrow = g.henyey_greenstein(forward, g.use("Cosine"))
wide = g.henyey_greenstein(forward * (2 / 3), g.use("Cosine"))
g.output("CirrusOpacity", opacity, "卷云的不透明度，0 到 1。遮挡和亮度都用它的平方。")
g.output("CirrusPhase", g.maximum(narrow + wide * opacity * opacity, g.weather("CirrusPhaseFloor")), "卷云上阳光的相位。")
g.publish("Narrow", narrow)
g.open("[03] 高空薄幕", "没有纹理的均匀一层，地平线处最浓，地平线以下和地平线处一样。", 1, 1)
g.output("HazeOpacity", g.power(g.one_minus(g.maximum(g.use("Up"), 0.0)), g.weather("HighHazeFalloff")) * g.weather("HighHazeDensity"), "薄幕的不透明度，0 到 1。")
g.output("HazePhase", g.maximum(g.use("Narrow"), 0.1), "薄幕上阳光的相位。")
g.finish()
