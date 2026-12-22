"""Build M_RDR2Weather_Clouds, the volumetric cloud. Run in a commandlet after build_functions.py.

It draws whatever the weather controller has written into MPC_RDR2Weather and knows nothing about weathers, hours or wind.

UE's cloud pass only marches and integrates here. Albedo is 0, so its own lighting is skipped; the material computes RDR2's
light per sample and returns density x light as emissive, which UE integrates with the same formula as the game:
(S - S e^(-density x step)) / density x transmittance.
Of the game's three visibilities the height one and the cloud shadow map are applied, the way the game applies them: the height
visibility to the sun, the sun fill and the sky light; the cloud shadow map to the sun with phase, and to the sun fill only where there
is rain or haze but no cloud. The weather controller draws the map and works out the light colours every frame.
The air between the eye and the cloud is most of the light of a cloud's dark side. The game adds it once, at the cloud's own distance.
UE's cloud pass can do that too, but takes for that distance an average that even an invisibly thin rain veil in front pulls close, so
each sample brings its own air here and the level's cloud component switches UE's off (create_level.py).
Not included: valley fog (game map), the terrain visibility, rainbow, lightning.
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *

g = CloudGraph("M_RDR2Weather_Clouds", function=False)
g.material.set_editor_properties(dict(material_domain=unreal.MaterialDomain.MD_VOLUME, blend_mode=unreal.BlendMode.BLEND_ADDITIVE,
                                      used_with_volumetric_cloud=True))
g.open("[01] 世界坐标", "UE 厘米转米，Y 取反变成游戏的右手坐标，再加锚点。", 0, 0)
g.publish("Position", g.game_position(g.node("WorldPosition")))
g.open("[02] 云的密度", "云顶以上什么都没有，和原作的视线终点一致。", 0, 1)
cloud = g.run("MF_RDR2Weather_Density", Position=g.use("Position"))
g.publish("BelowTop", g.not_above(cloud("Altitude"), g.weather("CloudTop")))
g.publish("CloudDensity", cloud("Density") * g.use("BelowTop"))
for name in ("ShearedPosition", "LayerHeight", "SecondCoverage"):
    g.publish(name, cloud(name))
g.open("[03] 雨幕和低空薄雾", "雨幕挂在第二层云的下面，从地面到云底往上 130 米为止。薄雾从地面往上变淡，控制器可以关掉它。", 0, 2)
rain = g.saturate(g.use("SecondCoverage") - g.weather("RainThreshold")) * g.weather("RainDensity") * g.one_minus(g.saturate(g.use("LayerHeight") * 10.0))
clear = g.one_minus(g.saturate((g.channels(g.use("Position"), "b") - g.weather("HazeHeight")) / g.weather("HazeFalloff")))
haze = clear * clear * clear * g.weather("HazeDensity")
g.publish("TotalDensity", g.use("CloudDensity") + (rain + haze) * g.weather("RainScale") * g.use("BelowTop"))
g.open("[04] 受光方向与可见度", "受光采样方向是太阳方向往正上方抬。没有云只有雨幕的点用简化的衰减。"
       "高度可见度按采样点的游戏高度压暗低处：低于基准高度最暗，往上衰减距离后不再压暗。云影在切变后的位置查图。", 1, 0)
sun = g.node("AtmosphericLightVector")
g.publish("SunDirection", sun)
tilted = g.normalize(g.lerp(g.constant3(0, 0, 1), sun * g.constant3(1, -1, 1), g.weather("SunDirectionWeight")))
lit = g.run("MF_RDR2Weather_LightVisibility", ShearedPosition=g.use("ShearedPosition"), Density=g.use("CloudDensity"), LightOffset=tilted * g.weather("LightStepLength"))
rain_light = g.exp(-(g.use("TotalDensity") * g.weather("RainLightExtinction")))
in_cloud = g.one_minus(g.call("Step", {"Y": g.use("CloudDensity")}, const_x=0.0))   # 1 where the cloud density is above 0
g.publish("InCloud", in_cloud)
g.publish("CloudShadow", g.run("MF_RDR2Weather_CloudShadow", ShearedPosition=g.use("ShearedPosition"))("Visibility"))
g.publish("SunVisibility", g.lerp(rain_light, lit("SunVisibility"), in_cloud))
g.publish("SkyVisibility", g.lerp(rain_light, lit("SkyVisibility"), in_cloud))
g.publish("HeightVisibility", g.run("MF_RDR2Weather_HeightVisibility", Height=g.channels(g.use("Position"), "b"))("Visibility"))
g.open("[05] 相位", "两瓣前向散射。宽瓣在稀薄处变弱，窄瓣有一个随密度升高的下限，让背光面不全黑。", 1, 1)
cosine = g.dot(g.use("SunDirection"), -g.node("CameraVectorWS"))
forward = g.minimum(g.weather("PhaseForward"), 0.99)
wide = g.henyey_greenstein(forward * (2 / 3), cosine) * g.weather("WideLobeGain") * g.lerp(g.weather("WideLobeThinGain"), 1.0, g.use("TotalDensity"))
floor = g.saturate(g.use("TotalDensity") / g.maximum(g.weather("BackLightDensity"), 0.0001)) * g.weather("BackLightFloor")
g.publish("Phase", wide + g.maximum(g.henyey_greenstein(forward, cosine), floor))
g.open("[06] 光源颜色与合成", "三种光的颜色由天气控制器算好。阳光、补光、天空光都乘高度可见度；"
       "原作天空光那一项的倍率 fog_shadow_ambient_mult 在 22 种天气里全是 1，这里不单列。"
       "云影乘阳光；补光只在没有云、只有雨幕的点乘云影。", 1, 2)
upward = (g.channels(-g.node("CameraVectorWS"), "b") * 0.5 + 1.0) * (2 / 3)
cloud_shadow = g.use("CloudShadow")
sunlight = (g.weather("CloudSunLight", "rgb") * (g.use("Phase") * cloud_shadow)
            + g.weather("CloudSunFill", "rgb") * g.lerp(cloud_shadow, 1.0, g.use("InCloud"))) * g.use("SunVisibility")
g.publish("Light", (sunlight + g.weather("CloudSkyLight", "rgb") * (g.use("SkyVisibility") * upward)) * g.use("HeightVisibility"))
g.open("[07] 视点和云之间的空气", "UE 天空大气的空气透视：A 是采样点的光透过来多少，RGB 是空气自己的光，再乘这段路被照亮的比例。", 2, 1)
air = g.node("SkyAtmosphereAerialPerspective")
g.link(g.node("WorldPosition"), air.node, "WorldPosition")
kept = g.run("MF_RDR2Weather_LitAir", Position=g.use("Position"))("Kept")
g.publish("SeenLight", g.use("Light") * g.channels(air, "a") + g.channels(air, "rgb") * kept)
g.open("[00] 最终输出", "Albedo 为 0，跳过引擎自己的云光照。Extinction 接密度，Emissive 接密度乘光照。", 2, 0)
for value, target in ((g.node("Constant", r=0), unreal.MaterialProperty.MP_BASE_COLOR),
                      (g.use("TotalDensity"), unreal.MaterialProperty.MP_SUBSURFACE_COLOR),
                      (g.use("SeenLight") * g.use("TotalDensity"), unreal.MaterialProperty.MP_EMISSIVE_COLOR)):
    if not mel.connect_material_property(value.node, value.pin, target):
        raise RuntimeError(f"cannot connect {target}")
create_instance("MI_RDR2Weather_Clouds", g.finish())
