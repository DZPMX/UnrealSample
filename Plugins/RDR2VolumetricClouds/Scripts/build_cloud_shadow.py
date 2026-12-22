"""Build the three materials the weather controller draws every frame for the game's cloud shadow map. Run in a commandlet after
build_functions.py; existing assets stop it.

M_RDR2Weather_CoverageMap -> RT_RDR2Weather_CoverageMap: the game's 512 x 512 coverage map, one 32 km period of the coverage the clouds
    compute per sample, fixed to the world. The shadow rays read it, as the game's do.
M_RDR2Weather_ShadowRays -> RT_RDR2Weather_ShadowRays: one shadow ray per texel (the game's shadow pass). Material graphs have no loops,
    so the ray is one custom HLSL node; its density is the wide shape times the large noise, the uneroded density of
    MF_RDR2Weather_Shape, and check_gpu.py compares both with cloud_reference.py.
M_RDR2Weather_ShadowFilter -> RT_RDR2Weather_CloudShadow: the mean of 5 x 5 rays, what the game's two filter passes make of its
    2048 x 2048 rays at the 1024 x 1024 level the clouds read (here one ray per texel of that level).
Formulas match cloud_reference.py (CloudShadow). The frame of the map comes from the controller through MPC_RDR2Weather.
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *
import cloud_reference as ref

UNLIT = dict(shading_model=unreal.MaterialShadingModel.MSM_UNLIT)
PROFILES = len(table.load()[0])                        # rows of the height profile texture


def emit(g, value):
    if not mel.connect_material_property(value.node, value.pin, unreal.MaterialProperty.MP_EMISSIVE_COLOR):
        raise RuntimeError("cannot connect emissive")


def texture_object(g, group, name, path, desc):
    return g.node("TextureObjectParameter", parameter_name=name, group=group, desc=desc, texture=unreal.load_asset(path),
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)


# ------------------------------------------------------------------------------------------------ coverage map
g = CloudGraph("M_RDR2Weather_CoverageMap", function=False)
g.material.set_editor_properties(UNLIT)
g.open("[01] 覆盖图", "每个纹素是地图上一处：512 格一个 32 公里的周期，固定在世界上，随风变的只有噪声。两层的覆盖写进 R、G。", 0, 0)
place = g.node("TextureCoordinate")
covered = g.run("MF_RDR2Weather_Coverage", WeatherPosition=(place - 0.5) * g.shared("WeatherMapSize") * g.node("Constant2Vector", r=1, g=-1))("Coverage")
emit(g, g.join(covered, g.node("Constant", r=0)))
g.finish()

# ------------------------------------------------------------------------------------------------ shadow rays
RAY = f"""// One ray of the game's cloud shadow map: from where the light enters the cloud top, down along the light in steps of about
// {ref.SHADOW_STEP:g} m (at least two) until the cloud base, the ground or {ref.SHADOW_REACH:g} m, stopping once less than {ref.SHADOW_STOP:g}
// of the light is left. Returns e^(ExponentPerMetre x depth): the depth below the map plane where the light has mostly gone, each
// step weighted by transmittance^4, with the light that gets through counted at the ground.
struct FCloudShadowSphere
{{
	float3 Center;
	float Radius;

	// Distances along a unit direction to where a line enters (x) and leaves (y) the sphere; false when it misses. The difference of
	// squares is written (|o| - r)(|o| + r): both squares are near 1e11 m^2 and would cancel in single precision.
	bool Hits(float3 Origin, float3 Direction, out float2 Distances)
	{{
		float3 Offset = Origin - Center;
		float HalfB = dot(Offset, Direction);
		float FromCenter = length(Offset);
		float Discriminant = HalfB * HalfB - (FromCenter - Radius) * (FromCenter + Radius);
		Distances = -HalfB + float2(-1.0, 1.0) * sqrt(max(Discriminant, 0.0));
		return Discriminant >= 0.0;
	}}
}};

const float StepLength = {ref.SHADOW_STEP!r};
const float JitterLength = {ref.SHADOW_JITTER!r};
const float GroundHeight = {ref.SHADOW_GROUND!r};
const float MaxDistance = {ref.SHADOW_REACH!r};
const float LightLeftToStop = {ref.SHADOW_STOP!r};

FCloudShadowSphere CloudTopSphere;
CloudTopSphere.Center = SphereCenter;
CloudTopSphere.Radius = PlanetRadius + CloudTop;
FCloudShadowSphere CloudBaseSphere;
CloudBaseSphere.Center = SphereCenter;
CloudBaseSphere.Radius = PlanetRadius + CloudBase;

float2 TopHits;
if (!CloudTopSphere.Hits(Start, Down, TopHits))
{{
	return 0.0;                                            // the game writes 0 where a ray misses the cloud top
}}
float3 Position = Start + Down * (TopHits.x - JitterLength * Jitter);
if (Position.z < GroundHeight)
{{
	return exp(TopHits.x * ExponentPerMetre);
}}
float2 BaseHits;
float Length = CloudBaseSphere.Hits(Position, Down, BaseHits) ? BaseHits.x : TopHits.y;   // a ray that misses the base ends where it leaves the top
float GroundDistance = MaxDistance;
if (Down.z < 0.0)
{{
	float Fall = max(-Down.z, 1e-6);
	Length = min(Length, (Position.z - GroundHeight) / Fall);
	GroundDistance = min((Start.z - GroundHeight) / Fall, MaxDistance);
}}
Length = min(Length, MaxDistance);
int StepCount = max(int(Length * (1.0 / StepLength)), 2);
float StepSize = Length / StepCount;

float Transmittance = 1.0;
float Front = GroundDistance;
[loop]
for (int StepIndex = 0; StepIndex < StepCount && Transmittance > LightLeftToStop; ++StepIndex)
{{
	float LayerHeight = saturate((length(Position - SphereCenter) - PlanetRadius - CloudBase) / CloudThickness);
	float2 Coverage = CoverageMap.SampleLevel(CoverageMapSampler, Position.xy * float2(1.0, -1.0) / WeatherMapSize + 0.5, 0.0).rg;
	float4 Profile = lerp(HeightProfiles.SampleLevel(HeightProfilesSampler, float2(LayerHeight, (ProfileRows.x + 0.5) / {PROFILES}.0), 0.0),
	                      HeightProfiles.SampleLevel(HeightProfilesSampler, float2(LayerHeight, (ProfileRows.y + 0.5) / {PROFILES}.0), 0.0), ProfileRows.z);
	float FirstLayer = smoothstep(1.0 - Profile.r + FirstSoftness.x, 1.0 - Profile.r + FirstSoftness.y, Coverage.r);
	float SecondLayer = smoothstep(1.0 - Profile.g + SecondSoftness.x, 1.0 - Profile.g + SecondSoftness.y, Coverage.g);
	float WideShape = min(FirstLayer + Profile.b * SecondLayer, 1.0);
	float LargeNoise = CloudNoise.SampleLevel(CloudNoiseSampler, (Position + LargeNoiseOffset) / LargeNoisePeriod, 0.0).r;
	float2 NoiseBounds = lerp(BaseNoiseBounds, TopNoiseBounds, LayerHeight);
	float BaseDensity = WideShape * saturate((LargeNoise - NoiseBounds.x) / (NoiseBounds.y - NoiseBounds.x));
	float Density = saturate((BaseDensity - 0.15) / (ErosionTop - 0.15));     // 0.15 is empty, the weather's erosion threshold full

	Transmittance *= exp(-StepSize * Density);
	float Weight = Transmittance * Transmittance;
	Front += Weight * Weight * (StepSize * StepIndex - Front);
	Position += Down * StepSize;
}}
Front = min(TopHits.x + Front, GroundDistance);
return exp(ExponentPerMetre * (Front + Transmittance * (GroundDistance - Front)));
"""

g = CloudGraph("M_RDR2Weather_ShadowRays", function=False)
g.material.set_editor_properties(UNLIT)
g.open("[01] 光线起点", "纹素在云影图面上的位置。起点沿阳光往回退 37.5 米 × 抖动；抖动是原作蓝噪声 blue_noise_64 第 0 层在纹素 & 63 处的值取小数部分。原作这里读的是 g_BlueNoise，名称和格式吻合，实际绑定没有记录。", 0, 0)
view = g.shadow_view()
center, across, along, down = g.shadow_frame(view)
place = g.node("TextureCoordinate") - 0.5
g.publish("Start", center + across * (g.channels(place, "r") * ref.SHADOW_WIDTH) + along * (g.channels(place, "g") * ref.SHADOW_WIDTH))
g.publish("Down", down)
g.publish("SphereCenter", g.join(g.channels(view, "rg"), -g.shared("PlanetRadius")))
jitter = g.node("TextureSample", texture=unreal.load_asset(f"{TEX}/T_RDR2Weather_BlueNoise"),
                sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE, mip_value_mode=unreal.TextureMipValueMode.TMVM_MIP_LEVEL, const_mip_value=0)
g.link(Value(g, g.add("ScreenPosition"), "PixelPosition") / 64.0, jitter.node, "UVs")
g.publish("Jitter", g.unary("Frac", jitter.R))
g.open("[02] 沿阳光积分", "自定义节点里是一条光线的循环：步数随路径长短变，光剩得很少就停。读覆盖图、高度剖面和大尺度噪声，不做侵蚀。", 1, 0)
inputs = dict(
    Start=g.use("Start"), Down=g.use("Down"), SphereCenter=g.use("SphereCenter"), Jitter=g.use("Jitter"),
    PlanetRadius=g.shared("PlanetRadius"), CloudBase=g.shared("CloudBase"), CloudThickness=g.shared("CloudThickness"), CloudTop=g.weather("CloudTop"),
    ExponentPerMetre=g.weather("CloudShadowExponent") / ref.SHADOW_EXPONENT_SCALE,
    CoverageMap=texture_object(g, SHAPE, "CoverageMap", f"{TEX}/RT_RDR2Weather_CoverageMap", "覆盖图，天气控制器每帧画。R、G 是两层的覆盖。"),
    WeatherMapSize=g.shared("WeatherMapSize"),
    HeightProfiles=texture_object(g, SHAPE, "HeightProfiles", f"{TEX}/T_RDR2Weather_Profiles",
                                  "22 种天气的高度剖面，线性，每行一种，横轴从云底到云顶。R、G 两层覆盖门限，B 第二层权重，A 细节类型。"),
    ProfileRows=g.weather("ProfileRows", "rgb"),
    FirstSoftness=g.weathers("FirstSoftStart", "FirstSoftEnd"), SecondSoftness=g.weathers("SecondSoftStart", "SecondSoftEnd"),
    CloudNoise=texture_object(g, SHAPE, "CloudNoise", f"{TEX}/VT_RDR2Cloud_Noise", "云噪声，32 立方，四方连续，线性，只读 R。"),
    LargeNoiseOffset=g.large_noise_offset() - g.weather("LargeNoiseDrift", "rgb"), LargeNoisePeriod=g.shared("LargeNoisePeriod"),
    BaseNoiseBounds=g.weathers("BaseNoiseLow", "BaseNoiseHigh"), TopNoiseBounds=g.weathers("TopNoiseLow", "TopNoiseHigh"),
    ErosionTop=g.weather("ErosionTopLow"))
ray = g.add("Custom", code=RAY, description="CloudShadowRay", output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1)
custom_inputs = []
for name in inputs:
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", name)
    custom_inputs.append(pin)
ray.set_editor_property("inputs", custom_inputs)
for name, value in inputs.items():
    g.link(value, ray, name)
emit(g, Value(g, ray))
g.finish()

# ------------------------------------------------------------------------------------------------ filter
g = CloudGraph("M_RDR2Weather_ShadowFilter", function=False)
g.material.set_editor_properties(UNLIT)
g.open("[01] 5 x 5 均值", "原作先竖着取五行的均值，行出界取边上那行；再横着取五列，列出界按 0 计。这里每个纹素一条光线，两步合成一次。", 0, 0)
DESC = "云影原图，天气控制器每帧画。R 是编码后的深度。"
step = 1.0 / g.texture_size(LIGHT, "ShadowRays", f"{TEX}/RT_RDR2Weather_ShadowRays", DESC)
here = g.node("TextureCoordinate")
total = None
for across_step in range(-2, 3):
    column = None
    for down_step in range(-2, 3):
        tap = g.texture(LIGHT, "ShadowRays", f"{TEX}/RT_RDR2Weather_ShadowRays", here + g.node("Constant2Vector", r=float(across_step), g=float(down_step)) * step, DESC).R
        column = tap if column is None else column + tap
    if across_step:
        x = g.channels(here, "r") + g.channels(step, "r") * float(across_step)
        column = column * (g.step(0.0, x) if across_step < 0 else g.one_minus(g.step(1.0, x)))   # texel centres never sit on 0 or 1
    total = column if total is None else total + column
emit(g, total / 25.0)
g.finish()
