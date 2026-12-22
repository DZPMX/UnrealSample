"""Build M_RDR2Weather_ColorGrade, the game's last step from light to picture, as a post process material in place of UE's tonemapper.
Run in a commandlet after build_functions.py; create_level.py puts it into the level's post process volume.

Read from the pixel shader of captured frames: a brightness gradient from top to bottom, a vignette, the exposure, one filmic curve, the
display's encoding and a 16 cubed look table. The game has nine tables, three temperatures by three humidities, and mixes the four next
to the weather's own. Pixels of the captured frames come back within 1 of 255 (the median of 250 in each frame).
The exposure is the game's own curve over the scene's average brightness, which ends at the weather's lower limit on a bright day. The
average comes from UE's eye adaptation, set in the level to measure the same part of the picture as the game and to leave out the same
darkest 30% and brightest 20% (create_level.py). A share of the exposure follows the brightness at the pixel itself; the game blurs that
brightness first. Not included: the share the game gives to the brightness of its surroundings, and its bloom, lens and night vision.
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *

GRADE = "07 调色"
NITS = 10000.0                                           # nits per unit of scene colour: the sun gives 10 outside the air here, 100000 lux in the game
GREY = 0.18                                              # UE's exposure turns the average brightness into this
DARKEST = 0.01                                           # nits; keeps the logarithm of a black pixel finite
EXPOSURE_SLOPE, EXPOSURE_START = -1.15, 6.9 - 10.0       # powers of 2 over the natural logarithm of the average in nits (visualsettings.dat, Exposure.curve)
VIGNETTE_START, VIGNETTE_END = 0.2 ** 2, 2.0 ** 2        # squared distance from the middle of the picture, 1 at its sides
A, B, C, D, F, WHITE_GAIN = 0.22, 0.3, 0.1, 0.2, 0.3, 1.12425           # the game's filmic curve
E = 0.01 / 3                                             # its toe; the game takes 0.01 towards 0 by 2/3 + 2^exposure / 9, and 2^exposure is below 0.001
CODE_POWER, CODE_GAIN, CODE_OFFSET, CODE_TOE, CODE_SLOPE = 1 / 2.2, 1.04714, 0.04714, 0.0031, 9.265     # its display encoding: not sRGB
KNEE, KNEE_SLOPE, KNEE_OFFSET = 0.95, 0.0101, 0.94041    # what is brighter than the first is pressed together before the look table
TABLE, TILE = 256, 16                                    # texels: one look table's width, its height and one tile
TEXTURE = f"{TEX}/T_RDR2Weather_LookTables"

g = CloudGraph("MF_RDR2Weather_Look")
g.open("[01] 表里的位置", "一张表是 16 立方：红在一格里从左到右，绿从上到下，蓝选第几格。九张表横着是湿度低、中、高，竖着是气温低、中、高。", 0, 0)
color = g.input("Color", FLOAT3, "显示颜色，0 到 1。")
table_place = g.input("Table", FLOAT2, "第几列、第几行的表，从 0 数。")
red, green, blue = g.split(color * (TILE - 1.0), "rgb")
tile = g.minimum(g.unary("Floor", blue), TILE - 2.0)
column, row = g.split(table_place, "rg")
g.publish("Between", blue - tile)
g.publish("Place", g.join((column * float(TABLE) + tile * float(TILE) + red + 0.5) / (3.0 * TABLE), (row * float(TILE) + green + 0.5) / (3.0 * TILE)))
g.open("[02] 两格之间插值", "蓝落在两格之间，各取一次再混合。", 1, 0)
desc = "原作的九张调色表拼成一张，半精度，线性。"
near = g.texture(GRADE, "LookTables", TEXTURE, g.use("Place"), desc).RGB
next_tile = g.use("Place") + g.join(g.node("Constant", r=TILE / (3.0 * TABLE)), g.node("Constant", r=0))
g.output("Color", g.lerp(near, g.texture(GRADE, "LookTables", TEXTURE, next_tile, desc).RGB, g.use("Between")), "调色后的颜色，0 到 1。")
g.finish()

g = CloudGraph("M_RDR2Weather_ColorGrade", function=False)
g.material.set_editor_properties(dict(material_domain=unreal.MaterialDomain.MD_POST_PROCESS, blendable_location=unreal.BlendableLocation.BL_REPLACING_TONEMAPPER))
g.open("[01] 上下渐变和暗角", "从上到下三段亮度倍率，再乘暗角。", 0, 0)
place = Value(g, g.add("ScreenPosition"), "ViewportUV")
down, middle = g.channels(place, "g"), g.weather("GradeMidpoint")
upper = g.lerp(g.weather("GradeTop"), g.weather("GradeMiddle"), g.saturate(down / middle))
lower = g.lerp(g.weather("GradeMiddle"), g.weather("GradeBottom"), g.saturate((down - middle) / g.one_minus(middle)))
from_middle = place * 2.0 - 1.0
outward = g.saturate((g.dot(from_middle, from_middle) - VIGNETTE_START) / (VIGNETTE_END - VIGNETTE_START))
dark = g.one_minus(g.power(g.node("Constant", r=2), outward * -10.0))
g.publish("ScreenGain", g.lerp(upper, lower, down) * g.lerp(1.0, g.weather("VignetteKept"), dark))
g.open("[02] 曝光", "UE 自动曝光测到的平均亮度，换成尼特后按原作的曲线定曝光。画面越暗提得越亮，明亮的白天停在天气给的下限。再按 LocalExposure 混进用像素自己的亮度算的曝光。", 0, 1)
average = GREY * NITS / g.node("EyeAdaptation")
scene = Value(g, g.add("SceneTexture", scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0), "Color")
g.publish("Scene", g.maximum(g.channels(scene, "rgb"), 0.0))
own = g.maximum(g.dot(g.use("Scene"), g.constant3(0.3, 0.59, 0.11)) * NITS, DARKEST)


def stops(brightness):
    curve = g.unary("Logarithm2", brightness) * (EXPOSURE_SLOPE * math.log(2)) + EXPOSURE_START + g.weather("ExposureOffset")
    return g.maximum(curve, g.weather("ExposureFloor"))


g.publish("Exposure", g.power(g.node("Constant", r=2), g.lerp(stops(average), stops(own), g.weather("LocalExposure"))) * NITS)
g.open("[03] 色调曲线", "原作的胶片曲线，再编码成显示颜色。", 1, 0)
light = g.use("Scene") * (g.use("ScreenGain") * g.use("Exposure"))
curve = (light * (light * A + B * C) + D * E) / (light * (light * A + B) + D * F) - E / F
linear = g.saturate(curve * WHITE_GAIN)
shown = g.lerp(linear * CODE_SLOPE, g.power(linear, CODE_POWER) * CODE_GAIN - CODE_OFFSET, g.step(CODE_TOE, linear))
brightest = g.maximum(g.maximum(*g.split(shown, "rg")), g.maximum(g.channels(shown, "b"), 0.0001))
pressed = g.lerp(1.0, (brightest * KNEE_SLOPE + KNEE_OFFSET) / brightest, g.step(KNEE, brightest))
g.publish("Shown", shown * pressed)
g.open("[04] 选调色表", "气温三档：-10、14 到 16、35 度。湿度三档：0、0.49 到 0.51、1。落在两档之间就混相邻的表。", 1, 1)


def steps(value, low, low_end, high_start, high):
    """0 at the low table, 1 at the middle one, 2 at the high one; the number of the table below and the share of the one above."""
    along = g.remap(value, low, low_end) + g.remap(value, high_start, high)
    below = g.step(1.0, along)
    return below, along - below


warm_row, warm = steps(g.weather("Temperature"), -10.0, 14.0, 16.0, 35.0)
damp_column, damp = steps(g.weather("Humidity"), 0.0, 0.49, 0.51, 1.0)
for name, value in (("WarmRow", warm_row), ("Warm", warm), ("DampColumn", damp_column), ("Damp", damp)):
    g.publish(name, value)
g.open("[05] 相邻四张表", "四张表各查一次，按气温和湿度混合。", 2, 0)
looked = [[g.run("MF_RDR2Weather_Look", Color=g.use("Shown"), Table=g.join(g.use("DampColumn") + float(right), g.use("WarmRow") + float(low)))("Color")
           for right in (0, 1)] for low in (0, 1)]
g.publish("Graded", g.lerp(g.lerp(*looked[0], g.use("Damp")), g.lerp(*looked[1], g.use("Damp")), g.use("Warm")))
g.open("[00] 输出", "替换 UE 的色调映射，直接输出显示颜色。", 3, 0)
graded = g.use("Graded")
if not mel.connect_material_property(graded.node, graded.pin, unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError("cannot connect the emissive colour")
g.finish()
