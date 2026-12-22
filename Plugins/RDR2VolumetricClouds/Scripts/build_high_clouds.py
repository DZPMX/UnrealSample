"""Build M_RDR2Weather_HighClouds for the sky dome: UE's sky, the sun disk, RDR2's cirrus and the uniform high haze on top.
Run in a commandlet after build_functions.py. The volumetric cloud is drawn over it.
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *

g = CloudGraph("M_RDR2Weather_HighClouds", function=False)
g.material.set_editor_properties(dict(shading_model=unreal.MaterialShadingModel.MSM_UNLIT, is_sky=True, two_sided=True))
g.open("[01] 视线、太阳、相机", "都换成游戏坐标。", 0, 0)
axes = g.constant3(1, -1, 1)
view = -g.node("CameraVectorWS") * axes
sun = g.node("AtmosphericLightVector") * axes
camera = g.game_position(g.node("CameraPositionWS"))
g.open("[02] 高空云的形状", "天气控制器写进参数集合的数值，和体积云共用一份。", 0, 1)
high = g.run("MF_RDR2Weather_HighClouds", ViewDirection=view, SunDirection=sun, CameraPosition=camera)
for name in ("CirrusOpacity", "CirrusPhase", "HazeOpacity", "HazePhase"):
    g.publish(name, high(name))
g.open("[03] 高空云的颜色", "天气控制器按这个天气的空气算好的阳光和天空光。", 1, 1)
g.publish("SunLight", g.weather("CirrusSunLight", "rgb"))
g.publish("SkyLight", g.weather("CloudSkyLight", "rgb"))
g.open("[00] 叠加", "天空和太阳在最后面，往前依次是卷云、薄幕。", 2, 0)
cover = g.use("CirrusOpacity") * g.use("CirrusOpacity")
behind = g.node("SkyAtmosphereViewLuminance") + g.node("SkyAtmosphereLightDiskLuminance")
sky = g.lerp(behind, g.use("SunLight") * g.use("CirrusPhase") + g.use("SkyLight"), cover)
sky = g.lerp(sky, g.use("SunLight") * g.use("HazePhase") + g.use("SkyLight"), g.use("HazeOpacity"))
if not mel.connect_material_property(sky.node, sky.pin, unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError("cannot connect the emissive colour")
create_instance("MI_RDR2Weather_HighClouds", g.finish())
