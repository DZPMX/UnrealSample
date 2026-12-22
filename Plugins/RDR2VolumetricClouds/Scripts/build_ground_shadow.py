"""Build M_RDR2Weather_GroundShadow, the light function that puts the clouds' shadow on what the sun lights: the ground of the level. Run in
a commandlet after build_functions.py; an existing asset stops it.

It reads the cloud shadow map the weather controller already draws for the clouds (build_cloud_shadow.py), the way the clouds read it. The
map covers 10 km around the view; beyond it the game's weathers leave the sun unshadowed.
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cloud_graph import *

g = CloudGraph("M_RDR2Weather_GroundShadow", function=False)
g.material.set_editor_property("material_domain", unreal.MaterialDomain.MD_LIGHT_FUNCTION)
g.open("[01] 云影", "被照的点换成游戏坐标查云影图，结果是阳光剩下的比例。地面上没有风切变。", 0, 0)
lit = g.run("MF_RDR2Weather_CloudShadow", ShearedPosition=g.game_position(g.node("WorldPosition")))("Visibility")
if not mel.connect_material_property(lit.node, lit.pin, unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError("cannot connect the light function")
g.finish()
