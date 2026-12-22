"""What build_functions.py, build_cloud_shadow.py, build_clouds.py and build_high_clouds.py share: the graph layer and the parameter collection."""
import math
import sys
from pathlib import Path
import unreal
sys.dont_write_bytecode = True
for folder in (Path(__file__).resolve().parent, Path(__file__).resolve().parents[3] / "SourceArt/HPCloudA0/DualLayer"):
    if str(folder) not in sys.path:
        sys.path.insert(0, str(folder))
from material_graph import Graph, HEIGHTS, Value, mel
import weather_table as table

ROOT = "/RDR2VolumetricClouds"
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT])      # a commandlet does not look into plugins by itself
TEX, FOLDER = f"{ROOT}/Textures", f"{ROOT}/Materials"
assets, tools = unreal.EditorAssetLibrary, unreal.AssetToolsHelpers.get_asset_tools()
SPACE, SHAPE, EROSION, LIGHT, HIGH = "01 空间", "02 云形", "03 侵蚀", "04 光照", "05 高空云"
STORED = "原作固定值，不随天气变化"
START = "原作那一帧的数值"
FLOAT1, FLOAT2, FLOAT3 = (getattr(unreal.FunctionInputType, f"FUNCTION_INPUT_{k}") for k in ("SCALAR", "VECTOR2", "VECTOR3"))
ISOTROPIC = 1 / (4 * math.pi)
HEIGHTS["MaterialFunctionCall"] = 480

# Everything the weather controller writes goes through one collection, read by the clouds and the sky dome. Its scalars are the preset
# parameters under their own names; its vectors are what the controller works out itself.
COLLECTION = f"{ROOT}/MPC_RDR2Weather"
MEANING = {name: text for name, _, text in table.PARAMETERS}
DRIVEN = dict(
    ProfileRows="高度剖面贴图里的行号，从 0 数。R 是正在离开的天气，G 是正在变成的天气，B 是过渡进度，0 到 1。",
    MapDrift="风把水平覆盖带走的位移，米，游戏坐标。只用 R、G。",
    LargeNoiseDrift="风把大尺度噪声带走的位移，米，游戏坐标。",
    DetailNoiseDrift="风把小尺度噪声带走的位移，米，游戏坐标。",
    CirrusDrift="风把卷云带走的位移，米，游戏坐标。只用 R、G。",
    Upwind="指向来风方向的单位向量，游戏坐标。只用 R、G。",
    CloudShadowView="云影图跟随的视点，UE 世界坐标，厘米。取上一帧渲染的第一个视图。",
    CloudShadowCenter="云影图中心，相对视点正下方游戏高度 0 的点，米，游戏坐标。",
    CloudShadowAcross="云影图横轴，单位向量，游戏坐标。",
    CloudShadowAlong="云影图纵轴，单位向量，游戏坐标。",
    CloudShadowDown="阳光前进的方向，单位向量，游戏坐标。云影深度沿它量。",
    CloudSunLight="照到云上的阳光颜色，还要乘相位和可见度。",
    CloudSunFill="天顶附近的天空给云的补光颜色，还要乘可见度。",
    CloudSkyLight="上半边天空给云的天空光颜色，还要乘可见度。",
    CirrusSunLight="照到高空云上的阳光颜色，还要乘相位。",
    AirInShadow="云影里的空气保留多少自己的光，RGB，偏天空光的颜色。")


# Material parameters that several graphs read, defined once so that every graph gets the same name, group, default and text.
SHARED = dict(
    PlanetRadius=(SPACE, 318000, 50000, 6360000, STORED, "云层弯曲的半径，米。比 UE 天空大气的地球半径小得多，远处的云因此很快沉到地平线下。"),
    CloudBase=(SPACE, 200, 0, 5000, STORED, "云底高度，米。"),
    CloudThickness=(SPACE, 1300, 100, 8000, STORED, "高度剖面从头到尾对应的厚度，米。云底加它不能高过体积云组件的层顶。"),
    WeatherMapSize=(SPACE, 32000, 4000, 200000, STORED, "水平覆盖一个周期的边长，米。"),
    LargeNoisePeriod=(SHAPE, 4000, 500, 20000, STORED, "大尺度噪声的重复周期，米。越大云团越大。"))


class CloudGraph(Graph):
    """The shared graph layer, extended to material functions. Helper objects get names that are unique per asset."""
    def __init__(self, name, function=True):
        if assets.does_asset_exist(f"{FOLDER}/{name}"):
            raise RuntimeError(f"{FOLDER}/{name} exists, remove it first")
        kind, factory = (unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew()) if function else (unreal.Material, unreal.MaterialFactoryNew())
        super().__init__(tools.create_asset(name, FOLDER, kind, factory))
        self.name, self.function, self.ports = name, function, 0

    def add(self, kind, **properties):
        if not self.function:
            return super().add(kind, **properties)
        node = mel.create_material_expression_in_function(self.material, getattr(unreal, "MaterialExpression" + kind), 0, 0)
        for key, value in properties.items():
            node.set_editor_property(key, value)
        self.block["nodes"].append(node)
        self.owner[node], self.inputs[node] = self.block, []
        return node

    def node(self, kind, **properties): return Value(self, self.add(kind, **properties))

    def input(self, name, kind, description):
        self.ports += 1
        return self.node("FunctionInput", input_name=name, input_type=kind, description=description, sort_priority=self.ports)

    def output(self, name, value, description):
        self.ports += 1
        self.link(value, self.add("FunctionOutput", output_name=name, description=description, sort_priority=self.ports))

    def run(self, function, **pins):
        if isinstance(function, str):
            function = unreal.load_asset(f"{FOLDER}/{function}")
        node = self.add("MaterialFunctionCall")
        if not node.set_material_function(function):
            raise RuntimeError(f"cannot use {function.get_name()}")
        for pin, value in pins.items():
            self.link(value, node, pin)
        return lambda output: Value(self, node, output)

    def weather(self, name, channels=None):
        """One value the weather controller writes: a preset parameter, or channels of a vector it works out."""
        node = self.node("CollectionParameter", collection=unreal.load_asset(COLLECTION), desc=MEANING[name] if channels is None else DRIVEN[name])
        node.node.set_editor_property("parameter_name", name)
        return node if channels is None else self.channels(node, channels)

    def weathers(self, *names):
        """Several scalar parameters joined into one vector."""
        joined = self.weather(names[0])
        for name in names[1:]:
            joined = self.join(joined, self.weather(name))
        return joined

    def normalize(self, value): return self.unary("Normalize", value)
    def length(self, value): return self.unary("Length", value)
    def dot(self, a, b): return self.call("DotProduct", {"A": a, "B": b})
    def exp(self, value): return self.unary("Exponential", value)
    def constant3(self, *xyz): return self.node("Constant3Vector", constant=unreal.LinearColor(*xyz, 0))
    def split(self, value, names): return [self.channels(value, c) for c in names]
    def not_above(self, value, limit): return self.call("Step", {"X": limit, "Y": value})
    def remap(self, value, low, high): return self.saturate((value - low) / (high - low))

    def henyey_greenstein(self, anisotropy, cosine):
        square = anisotropy * anisotropy
        return self.one_minus(square) / self.power(square + 1.0 - anisotropy * cosine * 2.0, 1.5) * ISOTROPIC

    def game_position(self, centimetres):
        """UE centimetres to game metres: Y is mirrored, the anchor is added."""
        anchor = self.channels(self.vector(SPACE, "WorldAnchor", (1113.02649, -1290.67725, 0), "取自原作那一帧的相机水平位置",
                                           "UE 世界原点对应的游戏坐标，米。改它等于把关卡搬到云图的另一处。"), "rgb")
        return self.unary("TruncateLWC", centimetres * 0.01) * self.constant3(1, -1, 1) + anchor

    def shared(self, name):
        group, default, low, high, source, desc = SHARED[name]
        return self.scalar(group, name, default, low, high, source, desc)

    def large_noise_offset(self):
        return self.channels(self.vector(SHAPE, "LargeNoiseOffset", (519.10669, 3276.54688, -1912.7378), START, "大尺度噪声在起始时刻的位移，米，游戏坐标。"), "rgb")

    def shadow_view(self):
        """The view the weather controller last drew the cloud shadow map for, game metres."""
        return self.game_position(self.weather("CloudShadowView", "rgb"))

    def shadow_frame(self, view):
        """The cloud shadow map's centre and axes and the light's direction of travel, game axes and metres."""
        ground = self.join(self.channels(view, "rg"), self.node("Constant", r=0))
        return (ground + self.weather("CloudShadowCenter", "rgb"),
                *(self.weather(name, "rgb") for name in ("CloudShadowAcross", "CloudShadowAlong", "CloudShadowDown")))

    def finish(self):
        super().finish()
        for index in range(len(self.blocks)):
            comment = unreal.find_object(None, f"{self.material.get_path_name()}:HPDualLayerArea{index:02d}")
            comment.rename(f"{self.name}_Area{index:02d}")
        for index, node in enumerate(self.usages.values()):
            node.rename(f"{self.name}_Use{index:03d}")
        if self.function:
            mel.update_material_function(self.material)
        else:
            mel.recompile_material(self.material)
        print("RDR2CLOUD", self.name, "parameters", len(self.parameters), "saved", assets.save_loaded_asset(self.material, False))
        return self.material


def create_instance(name, material):
    instance = tools.create_asset(name, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(instance, material)
    mel.update_material_instance(instance)
    print("RDR2CLOUD", instance.get_path_name(), assets.save_loaded_asset(instance, False))
