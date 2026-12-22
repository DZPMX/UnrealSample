"""Make the plain ground of L_RDR2Cloud_Weather, grassy hills and valleys between 0 and 100 m, and write it as FBX for import_assets.py.
Run with Blender: blender.exe -b --factory-startup -P make_terrain.py

It is a stand-in, not the game's map: it gives the clouds a horizon and the exposure a ground to measure. The level's start stands at the
centre, its camera at 66.02 m and the ground 2 m below. PLACE picks a part of the endless waves where the land has that height, is nearly
level and looks down into a valley, with land in sight up to some 5 km away.
The ground is a disc of rings that grow with the distance, so near ground is fine and far ground is coarse. It bends down with the Earth
like the level's atmosphere. It comes in two meshes, SM_RDR2Weather_Ground up to NEAR and SM_RDR2Weather_GroundFar from there on: Nanite
rounds a mesh to steps that grow with its width, 4 cm at 64 km, and near the start those show as dark patches under a low sun.
The material is the ground of L_WindTrace, M_ValleyLoam, as it is: its surfaces need three UV sets of fixed size and angle, a fourth for
its displacement and vertex colours for their mixture.
Lengths are metres here, X east and Y north; UE mirrors Y on import.
"""
import math
from pathlib import Path
import bpy
import numpy as np

OUTPUT = Path(__file__).resolve().parents[3] / "tmp/rdr2cloud_20261220"
EARTH = 6360000.0
INNER, OUTER, SIDES = 8.0, 32000.0, 384                  # the horizon seen from the eye's height is 29 km away
NEAR = 1200.0                                            # up to 1310 m Nanite's steps are 1/8 cm
TOP = 100.0                                              # the land lies between 0 and this height
HILLS = ((950.0, 40.0), (420.0, 18.0), (160.0, 3.5), (60.0, 0.1))       # (wavelength, height) of its waves, all in metres
REACH = 42.0                                             # where the waves' sum reaches -REACH the land is at 0, at +REACH it is at TOP
PLACE = (-97198.9, -80275.0)                             # the start's place in the waves; to be chosen anew when they change
SURFACES = ((2.72, 0.0), (3.47, 33.0), (2.91, -54.0))    # metres a cycle and degrees of the material's UV sets 0, 1, 2
RELIEF, LEVEL = 0.15, 0.5                                # UV set 3: strength of the material's displacement, and its neutral height


def waves(x, y, length, seed):
    """Smooth random waves, about -1 to 1: gradient noise on a square lattice."""
    turn = np.random.default_rng(seed).random((256, 256)) * 2 * math.pi
    u, v = x / length, y / length
    column, row = np.floor(u).astype(int), np.floor(v).astype(int)
    u, v = u - column, v - row
    ease = lambda t: t * t * t * (t * (t * 6 - 15) + 10)

    def corner(i, j):
        angle = turn[(row + j) % 256, (column + i) % 256]
        return np.cos(angle) * (u - i) + np.sin(angle) * (v - j)

    low, high = (corner(0, j) + (corner(1, j) - corner(0, j)) * ease(u) for j in (0, 1))
    return (low + (high - low) * ease(v)) * 1.5


def stack(x, y, layers, seed): return sum(height * waves(x, y, length, seed + i) for i, (length, height) in enumerate(layers))
def smooth(value, low, high): t = np.clip((value - low) / (high - low), 0, 1); return t * t * (3 - 2 * t)


def ground(x, y): return TOP * smooth(stack(x + PLACE[0], y + PLACE[1], HILLS, 10), -REACH, REACH)


growth = 1 + 2 * math.pi / SIDES
rings = INNER * growth ** np.arange(math.ceil(math.log(OUTER / INNER) / math.log(growth)) + 1)
angle = np.arange(SIDES) * 2 * math.pi / SIDES
x = np.r_[0.0, np.outer(rings, np.cos(angle)).ravel()]
y = np.r_[0.0, np.outer(rings, np.sin(angle)).ravel()]
z = ground(x, y)
z -= (x * x + y * y) / (2 * EARTH)

count = len(rings)
index = lambda ring, side: 1 + ring * SIDES + side % SIDES
side = np.arange(SIDES)
fan = np.c_[np.zeros(SIDES, int), index(0, side), index(0, side + 1)]
ring = np.repeat(np.arange(count - 1), SIDES)
side = np.tile(side, count - 1)
a, b, c, d = index(ring, side), index(ring + 1, side), index(ring + 1, side + 1), index(ring, side + 1)
near = rings[ring] < NEAR

# Red: dry grass and yellow leaves. Green: maple litter, none here. Blue: grass over soil. Alpha: brightness. The patches run over
# hundreds of metres, so the ground does not turn into one flat colour where the textures blur in the distance.
patches, spots = (0.5 + 0.5 * np.clip(waves(x, y, length, seed), -1, 1) for length, seed in ((700.0, 70), (110.0, 71)))
colour = np.c_[0.25 + 0.35 * patches + 0.1 * spots, np.zeros(len(x)), 0.8 + 0.2 * spots, 0.7 + 0.25 * patches]


def write(name, faces):
    """One FBX file with these faces and the points they use."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    used, corners = np.unique(faces, return_inverse=True)
    corners = corners.ravel()
    east, north, up = x[used], y[used], z[used]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(np.c_[east, north, up], [], corners.reshape(-1, 3).tolist())
    mesh.shade_smooth()
    for number, (cycle, degrees) in enumerate(SURFACES):
        c, s = math.cos(math.radians(degrees)) / cycle, math.sin(math.radians(degrees)) / cycle
        mesh.uv_layers.new(name=f"Surface{number}").data.foreach_set("uv", np.c_[s * east - c * north, c * east + s * north][corners].ravel())
    mesh.uv_layers.new(name="Relief").data.foreach_set("uv", np.tile((RELIEF, LEVEL), len(corners)))
    mesh.color_attributes.new("Mixture", "BYTE_COLOR", "CORNER").data.foreach_set("color_srgb", colour[used][corners].ravel())
    mesh.materials.append(bpy.data.materials.new("Ground"))
    bpy.context.collection.objects.link(bpy.data.objects.new(name, mesh))
    bpy.ops.export_scene.fbx(filepath=str(OUTPUT / f"{name}.fbx"), object_types={"MESH"}, apply_scale_options="FBX_SCALE_NONE", bake_anim=False,
                             mesh_smooth_type="FACE", colors_type="SRGB")
    print("RDR2CLOUD", name, len(used), "vertices", len(faces), "triangles, up to", round(np.hypot(east, north).max()), "m, heights", round(up.min(), 1), "to", round(up.max(), 1))


write("SM_RDR2Weather_Ground", np.r_[fan, np.c_[a, b, c][near], np.c_[a, c, d][near]])
write("SM_RDR2Weather_GroundFar", np.r_[np.c_[a, b, c][~near], np.c_[a, c, d][~near]])
print("RDR2CLOUD ground at the start", round(z[0], 2))
