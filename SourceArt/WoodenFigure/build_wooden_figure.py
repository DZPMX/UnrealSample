"""Build the wooden figure (model, skeleton, Idle/Walk/Run loops) in Blender and export it for Unreal.

Run headless:
    blender --background --factory-startup --python build_wooden_figure.py -- <output_dir> [<preview_dir>]

Writes <output_dir>/WoodenFigure.blend, <output_dir>/WoodenFigure.fbx and <output_dir>/WoodenFigure_timings.json
(cancel windows and charge sections for the Unreal montages). When <preview_dir> is given, renders a contact
sheet per animation (Eevee) into it for review.

Scene units are centimetres (unit scale 0.01), so the FBX declares centimetres and Unreal imports it
without unit conversion: bones keep a scale of 1.

The figure faces -Y (Blender front view), +Z is up, and its right side is -X. It has no arms: its
left hand (a floating shield_hand bone) holds the shield at its left side and its right hand (a floating
sword_hand bone) holds the sword upright in front of the body, slightly to the right.
Motion reference: the wooden figure in WalkingFat's "BOTW style grass" demo. Idle keeps the body still
while the floating hands drift; walking is a rigid side-to-side rocking on the rounded bottom with a
small lift at each extreme, and the two hands swing like arms in opposite phase.
"""
import json
import math
import os
import sys

import bpy
import numpy
from mathutils import Euler, Matrix, Vector

FPS = 30

# --- Shape (centimetres) -------------------------------------------------------------------------
BODY_RADIUS = 32.0
BODY_HEIGHT = 128.0

# Wooden training sword held point-up in the right hand; the hand bone sits at the middle of the grip
# and the blade sticks out above the head.
SWORD_HAND_REST = Vector((-16.0, -(BODY_RADIUS + 12.0), 48.0))
SWORD_GRIP = (5.0, 5.0, 20.0)                   # width, depth, length
SWORD_GUARD = (28.0, 6.0, 6.0)
SWORD_BLADE = (12.0, 4.0, 84.0)

# Plank shield held in the left hand beside the body (+X), a little forward, with a clear gap.
SHIELD_SIZE = (5.0, 34.0, 46.0)                 # thickness (X), width (Y), height (Z)
SHIELD_CENTER = Vector((BODY_RADIUS + 20.0, -6.0, 56.0))

BEVEL_WIDTH = 0.9
WOOD_COLOR = (0.55, 0.30, 0.13, 1.0)  # linear; matches M_WoodenFigure in Unreal

# --- Motion --------------------------------------------------------------------------------------
# Each loop is keyed on frames 0..length with the last key equal to the first, so it loops seamlessly.
IDLE = dict(length=60, body_roll=0.8, hand_bob=2.5, shield_yaw=4.0, hand_drift=0.8, sword_pitch=3.0)
WALK = dict(length=16, body_roll=12.0, body_lift=2.5, body_yaw=5.0, body_pitch=3.0,
            shield_yaw=35.0, sword_pitch=6.0, hand_swing=8.0, hand_bob=3.0)
RUN = dict(length=12, body_roll=16.0, body_lift=5.0, body_yaw=7.0, body_pitch=9.0,
           shield_yaw=45.0, sword_pitch=9.0, hand_swing=14.0, hand_bob=5.0)
HAND_BODY_FOLLOW = 0.5  # fraction of the body roll the floating hands follow while moving (they follow its full forward lean)

BONES = {
    # name: (head, tail, parent)
    "root": (Vector((0, 0, 0)), Vector((0, 0, 20)), None),
    "body": (Vector((0, 0, 0)), Vector((0, 0, BODY_HEIGHT)), "root"),
    "shield_hand": (SHIELD_CENTER, SHIELD_CENTER + Vector((0, 0, 20)), "root"),
    "sword_hand": (SWORD_HAND_REST, SWORD_HAND_REST + Vector((0, 0, 20)), "root"),
}


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 0.01
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.render.fps = FPS
    return scene


def make_material():
    material = bpy.data.materials.new("M_Wood")
    material.use_nodes = True
    bsdf = material.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = WOOD_COLOR
    bsdf.inputs["Roughness"].default_value = 0.65
    return material


def add_box(name, size, center, material):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=center)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bevel = obj.modifiers.new("Bevel", "BEVEL")
    bevel.width = BEVEL_WIDTH
    bevel.segments = 2
    bpy.ops.object.modifier_apply(modifier=bevel.name)
    obj.data.materials.append(material)
    return obj


def add_body(material):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=BODY_RADIUS)
    obj = bpy.context.active_object
    obj.name = "Body"
    stretch = BODY_HEIGHT - 2.0 * BODY_RADIUS
    for vertex in obj.data.vertices:
        if vertex.co.z > 1e-4:
            vertex.co.z += stretch
        vertex.co.z += BODY_RADIUS
    bpy.ops.object.shade_smooth()
    obj.data.materials.append(material)
    return obj


def bind_to_bone(obj, bone_name):
    group = obj.vertex_groups.new(name=bone_name)
    group.add(range(len(obj.data.vertices)), 1.0, "REPLACE")


def build_mesh(material):
    body = add_body(material)
    bind_to_bone(body, "body")

    hand = SWORD_HAND_REST
    guard_z = hand.z + SWORD_GRIP[2] / 2 + SWORD_GUARD[2] / 2
    blade_z = hand.z + SWORD_GRIP[2] / 2 + SWORD_GUARD[2] + SWORD_BLADE[2] / 2
    sword_parts = [
        add_box("SwordGrip", SWORD_GRIP, tuple(hand), material),
        add_box("SwordGuard", SWORD_GUARD, (hand.x, hand.y, guard_z), material),
        add_box("SwordBlade", SWORD_BLADE, (hand.x, hand.y, blade_z), material),
    ]
    for part in sword_parts:
        bind_to_bone(part, "sword_hand")

    shield = add_box("Shield", SHIELD_SIZE, SHIELD_CENTER, material)
    bind_to_bone(shield, "shield_hand")

    bpy.ops.object.select_all(action="DESELECT")
    for obj in [body, *sword_parts, shield]:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = "SK_WoodenFigure"
    body.data.name = "SK_WoodenFigure"
    return body


def build_armature():
    data = bpy.data.armatures.new("WoodenFigureRig")
    rig = bpy.data.objects.new("WoodenFigure", data)
    bpy.context.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    for name, (head, tail, parent) in BONES.items():
        bone = data.edit_bones.new(name)
        bone.head, bone.tail, bone.roll = head, tail, 0.0
        if parent:
            bone.parent = data.edit_bones[parent]
    bpy.ops.object.mode_set(mode="OBJECT")
    return rig


_previous_quaternions = {}


def key_bone_matrix(rig, bone_name, frame, world_rotation, world_offset):
    """Key a bone with a rotation matrix and offset given in armature (world) axes around its head."""
    pose_bone = rig.pose.bones[bone_name]
    rest = pose_bone.bone.matrix_local.to_3x3()
    quaternion = (rest.inverted() @ world_rotation @ rest).to_quaternion()
    previous = _previous_quaternions.get(bone_name)
    if previous is not None and previous.dot(quaternion) < 0.0:
        quaternion.negate()  # keep consecutive keys on the same hemisphere so whole turns interpolate correctly
    _previous_quaternions[bone_name] = quaternion.copy()
    pose_bone.rotation_mode = "QUATERNION"
    pose_bone.rotation_quaternion = quaternion
    pose_bone.location = rest.inverted() @ Vector(world_offset)
    pose_bone.keyframe_insert("rotation_quaternion", frame=frame)
    pose_bone.keyframe_insert("location", frame=frame)


def key_bone(rig, bone_name, frame, world_rotation_deg=(0, 0, 0), world_offset=(0, 0, 0)):
    """Key a bone with an XYZ Euler rotation (degrees) and offset given in armature (world) axes around its head."""
    world = Euler([math.radians(a) for a in world_rotation_deg], "XYZ").to_matrix()
    key_bone_matrix(rig, bone_name, frame, world, world_offset)


def new_action(rig, name, length):
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    action.use_frame_range = True
    action.frame_start, action.frame_end = 0, length
    rig.animation_data_create()
    rig.animation_data.action = action
    _previous_quaternions.clear()
    return action


def build_idle(rig):
    """Body still; both floating hands drift slowly, out of phase with each other."""
    p = IDLE
    new_action(rig, "Idle", p["length"])
    for frame in range(0, p["length"] + 1, 5):
        phase = 2 * math.pi * frame / p["length"]
        key_bone(rig, "body", frame, (0, p["body_roll"] * math.sin(phase), 0))
        key_bone(rig, "shield_hand", frame, (0, 0, p["shield_yaw"] * math.sin(phase + 1.0)),
                 (p["hand_drift"] * math.sin(phase + 0.5), 0, p["hand_bob"] * math.sin(phase)))
        key_bone(rig, "sword_hand", frame, (p["sword_pitch"] * math.sin(phase + math.pi + 1.0), 0, 0),
                 (p["hand_drift"] * math.sin(phase + math.pi + 0.5), 0, p["hand_bob"] * math.sin(phase + math.pi)))


def hand_follow_offset(rest, roll, pitch):
    """Offset of a floating hand that follows the body's forward lean and part of its roll (its rest position
    rotated about the body pivot), so the held sword keeps clear of the body."""
    follow = Matrix.Rotation(math.radians(pitch), 3, "X") @ Matrix.Rotation(math.radians(roll * HAND_BODY_FOLLOW), 3, "Y")
    return follow @ rest - rest


def build_locomotion(rig, name, p):
    """Rigid rocking gait: roll side to side on the rounded bottom, lift at each extreme, swing both hands like arms."""
    new_action(rig, name, p["length"])
    for frame in range(p["length"] + 1):
        phase = 2 * math.pi * frame / p["length"]
        swing = math.sin(phase)
        roll = p["body_roll"] * swing
        lift = p["body_lift"] * abs(swing)
        bob = lift + p["hand_bob"] * abs(swing)
        key_bone(rig, "body", frame, (p["body_pitch"], roll, p["body_yaw"] * swing), (0, 0, lift))
        # The left hand turns the shield between edge-on and face-on as it swings forward and back.
        key_bone(rig, "shield_hand", frame, (p["body_pitch"], roll * HAND_BODY_FOLLOW, p["shield_yaw"] * swing),
                 hand_follow_offset(SHIELD_CENTER, roll, p["body_pitch"]) + Vector((0, -p["hand_swing"] * swing, bob)))
        # The right hand swings in the opposite phase, tipping the upright sword forward and back.
        key_bone(rig, "sword_hand", frame, (p["body_pitch"] + p["sword_pitch"] * swing, roll * HAND_BODY_FOLLOW, 0),
                 hand_follow_offset(SWORD_HAND_REST, roll, p["body_pitch"]) + Vector((0, p["hand_swing"] * swing, bob)))


# --- Attacks -------------------------------------------------------------------------------------
# Poses are described in the body's frame: the floating hands turn with the body's yaw and lean with its
# forward pitch about the pivot (they do not follow its roll). Azimuths are in degrees around the body axis:
# 0 = front (-Y), +90 = the figure's right (-X), -90 = its left (+X). Body yaw is positive toward the left.
# Blade elevation: 90 = pointing up (the rest pose), 0 = horizontal along the blade azimuth, negative = down.
#
# Rhythm reference: Link's one-handed sword in Breath of the Wild (30 fps). Each combo hit winds up for 2-3
# frames, strikes in 3 and then holds almost still for about 5 frames before the next hit may start; the
# fourth hit turns a full circle before its slash and holds longer. The charged spin turns in a third of a second.

def azimuth_vector(azimuth_deg):
    angle = math.radians(azimuth_deg)
    return Vector((-math.sin(angle), -math.cos(angle), 0.0))


def horizontal_polar(position):
    return (math.degrees(math.atan2(-position.x, -position.y)), math.hypot(position.x, position.y), position.z)


SWORD_REST_AZIMUTH, SWORD_REST_RADIUS, SWORD_REST_HEIGHT = horizontal_polar(SWORD_HAND_REST)
SHIELD_REST_AZIMUTH, SHIELD_REST_RADIUS, SHIELD_REST_HEIGHT = horizontal_polar(SHIELD_CENTER)

REST_POSE = dict(
    body_yaw=0.0, body_pitch=0.0, body_roll=0.0, lift=0.0,
    sword_azimuth=SWORD_REST_AZIMUTH, sword_radius=SWORD_REST_RADIUS, sword_height=SWORD_REST_HEIGHT,
    blade_azimuth=0.0, blade_elevation=90.0,
    shield_azimuth=SHIELD_REST_AZIMUTH, shield_radius=SHIELD_REST_RADIUS, shield_height=SHIELD_REST_HEIGHT,
    shield_turn=0.0,
)


def pose(**changes):
    """A full pose: the rest pose with the given parameters changed."""
    result = dict(REST_POSE)
    result.update(changes)
    return result


def slash_pose(azimuth, height, body_yaw, elevation=-5.0, radius=54.0, **changes):
    """Sword held out horizontally (slightly down) along a radial direction at the given azimuth."""
    return pose(body_yaw=body_yaw, sword_azimuth=azimuth, sword_radius=radius, sword_height=height,
                blade_azimuth=azimuth, blade_elevation=elevation, **changes)


# Combo: forehand (right to left), backhand, forehand, then a spinning backhand finisher. A strike swings the
# sword across the front while the body twists the same way and the shield swings back the other way, a frame
# behind the sword (it only reaches its end at the overshoot); the strike overshoots for a frame and settles into
# the hold. Each hit starts from the previous hit's hold pose, so a chained hit carries on from where the last
# one stopped.
HIT1_WINDUP = slash_pose(100.0, 76.0, -28.0, elevation=20.0, radius=50.0, body_pitch=-3.0, body_roll=-3.0,
                         shield_azimuth=-45.0, shield_radius=48.0, shield_height=60.0)
HIT1_CONTACT = slash_pose(-50.0, 62.0, 34.0, elevation=-8.0, radius=58.0, body_pitch=12.0, body_roll=4.0,
                          shield_azimuth=-100.0, shield_radius=46.0, shield_height=54.0)
HIT1_OVERSHOOT = slash_pose(-62.0, 60.0, 39.0, elevation=-10.0, radius=58.0, body_pitch=13.0, body_roll=5.0,
                            shield_azimuth=-122.0, shield_radius=46.0, shield_height=54.0)
HIT1_HOLD = slash_pose(-58.0, 61.0, 36.0, elevation=-9.0, radius=57.0, body_pitch=11.0, body_roll=4.0,
                       shield_azimuth=-118.0, shield_radius=46.0, shield_height=55.0)

# The backhand cocks the sword up on the left (above the shield, which is still back) instead of pulling it further back.
HIT2_WINDUP = slash_pose(-75.0, 82.0, 48.0, elevation=28.0, radius=54.0, body_pitch=5.0, body_roll=3.0,
                         shield_azimuth=-112.0, shield_radius=46.0, shield_height=50.0)
HIT2_CONTACT = slash_pose(55.0, 60.0, -36.0, elevation=-10.0, radius=58.0, body_pitch=12.0, body_roll=-4.0,
                          shield_azimuth=-75.0, shield_radius=48.0, shield_height=58.0)
HIT2_OVERSHOOT = slash_pose(66.0, 58.0, -41.0, elevation=-12.0, radius=58.0, body_pitch=13.0, body_roll=-5.0,
                            shield_azimuth=-55.0, shield_radius=48.0, shield_height=58.0)
HIT2_HOLD = slash_pose(62.0, 59.0, -38.0, elevation=-11.0, radius=57.0, body_pitch=11.0, body_roll=-4.0,
                       shield_azimuth=-58.0, shield_radius=48.0, shield_height=58.0)

# The third hit repeats the forehand from a higher wind-up and cuts slightly downward.
HIT3_WINDUP = slash_pose(72.0, 86.0, -46.0, elevation=32.0, radius=54.0, body_pitch=4.0, body_roll=-3.0,
                         shield_azimuth=-48.0, shield_radius=48.0, shield_height=60.0)
HIT3_CONTACT = slash_pose(-52.0, 54.0, 38.0, elevation=-18.0, radius=58.0, body_pitch=14.0, body_roll=5.0,
                          shield_azimuth=-100.0, shield_radius=46.0, shield_height=54.0)
HIT3_OVERSHOOT = slash_pose(-64.0, 50.0, 43.0, elevation=-22.0, radius=58.0, body_pitch=15.0, body_roll=6.0,
                            shield_azimuth=-122.0, shield_radius=46.0, shield_height=54.0)
HIT3_HOLD = slash_pose(-60.0, 52.0, 40.0, elevation=-20.0, radius=57.0, body_pitch=13.0, body_roll=5.0,
                       shield_azimuth=-118.0, shield_radius=46.0, shield_height=55.0)

# Finisher: tuck the shield behind, turn right a full circle with the sword held out on the left, then whip the
# sword across to the right while the turn brakes, and hold with both arms spread.
FINISHER_GATHER = slash_pose(-82.0, 58.0, 50.0, elevation=-12.0, radius=52.0, body_pitch=6.0, body_roll=3.0,
                             shield_azimuth=-150.0, shield_radius=44.0, shield_height=54.0)
FINISHER_SPIN_START = slash_pose(-90.0, 60.0, -75.0, elevation=-6.0, radius=58.0, body_pitch=4.0, body_roll=-2.0,
                                 lift=3.0, shield_azimuth=-150.0, shield_radius=44.0, shield_height=54.0)
FINISHER_SPIN_END = dict(FINISHER_SPIN_START, body_yaw=-263.0)
FINISHER_CONTACT = slash_pose(62.0, 58.0, -395.0, elevation=-10.0, radius=58.0, body_pitch=12.0, body_roll=-5.0,
                              shield_azimuth=-95.0, shield_radius=50.0, shield_height=58.0)
FINISHER_OVERSHOOT = slash_pose(72.0, 56.0, -401.0, elevation=-12.0, radius=58.0, body_pitch=13.0, body_roll=-6.0,
                                shield_azimuth=-80.0, shield_radius=50.0, shield_height=58.0)
FINISHER_HOLD = slash_pose(68.0, 57.0, -398.0, elevation=-11.0, radius=57.0, body_pitch=11.0, body_roll=-5.0,
                           shield_azimuth=-78.0, shield_radius=50.0, shield_height=58.0)

# Each action starts from its start pose at frame 0, then moves into each key (frame, easing, pose) in turn.
# cancel_window_start (frames) is the end of the hold: the next combo hit, a charge, the whirlwind or a dodge
# may start from there on.
ATTACK_1 = dict(length=24, cancel_window_start=12, start=REST_POSE, keys=[
    (3, "inout", HIT1_WINDUP),
    (6, "in", HIT1_CONTACT),
    (7, "out", HIT1_OVERSHOOT),
    (12, "out", HIT1_HOLD),
    (24, "inout", REST_POSE),
])
ATTACK_2 = dict(length=23, cancel_window_start=11, start=HIT1_HOLD, keys=[
    (2, "inout", HIT2_WINDUP),
    (5, "in", HIT2_CONTACT),
    (6, "out", HIT2_OVERSHOOT),
    (11, "out", HIT2_HOLD),
    (23, "inout", REST_POSE),
])
ATTACK_3 = dict(length=24, cancel_window_start=12, start=HIT2_HOLD, keys=[
    (3, "inout", HIT3_WINDUP),
    (6, "in", HIT3_CONTACT),
    (7, "out", HIT3_OVERSHOOT),
    (12, "out", HIT3_HOLD),
    (24, "inout", REST_POSE),
])
ATTACK_4 = dict(length=37, cancel_window_start=28, start=HIT3_HOLD, keys=[  # the window opens late in the recovery
    (4, "inout", FINISHER_GATHER),
    (8, "in", FINISHER_SPIN_START),
    (12, "linear", FINISHER_SPIN_END),
    (15, "linear", FINISHER_CONTACT),
    (16, "out", FINISHER_OVERSHOOT),
    (26, "out", FINISHER_HOLD),
    (37, "inout", pose(body_yaw=-360.0)),
])
LIGHT_ATTACKS = {"Attack1": ATTACK_1, "Attack2": ATTACK_2, "Attack3": ATTACK_3, "Attack4": ATTACK_4}  # combo order

# Charging: a quick draw-back ("Enter") into the wound-up pose: sword drawn back behind the right side, body
# turned right and leaning in, shield raised in front. Then two loops on the same boundary pose: "Charging"
# trembles slightly, "Charged" (full charge) trembles harder.
CHARGE_POSE = slash_pose(150.0, 58.0, -55.0, elevation=-12.0, radius=50.0, body_pitch=8.0,
                         shield_azimuth=-25.0, shield_radius=50.0, shield_height=64.0, shield_turn=15.0)
CHARGE_DRAW_OVERSHOOT = dict(CHARGE_POSE, body_yaw=-62.0, sword_azimuth=158.0, blade_azimuth=158.0, body_pitch=10.0)
CHARGE = dict(enter_length=9, enter_keys=[(5, "out", CHARGE_DRAW_OVERSHOOT), (9, "inout", CHARGE_POSE)],
              loop_length=18, charging_tremble=(0.8, 1.0, 2), charged_tremble=(2.0, 2.5, 3))

# Released charge: a short dip, then one fast turn to the left with the sword held out on the right and a small
# hop, braking into a brief hold before recovering.
SPIN_ANTICIPATION = dict(CHARGE_POSE, body_yaw=-60.0, sword_azimuth=156.0, blade_azimuth=156.0, body_pitch=10.0)
SPIN_START = slash_pose(110.0, 62.0, 40.0, elevation=-6.0, radius=58.0, body_pitch=4.0, lift=4.0,
                        shield_azimuth=-95.0, shield_radius=44.0, shield_height=58.0)
SPIN_TURNING = slash_pose(100.0, 62.0, 240.0, elevation=-6.0, radius=58.0, body_pitch=4.0, lift=4.0,
                          shield_azimuth=-95.0, shield_radius=44.0, shield_height=58.0)
SPIN_FINISH = slash_pose(88.0, 60.0, 306.0, elevation=-9.0, radius=58.0, body_pitch=8.0,
                         shield_azimuth=-92.0, shield_radius=46.0, shield_height=58.0)
SPIN_HOLD = slash_pose(85.0, 60.0, 310.0, elevation=-10.0, radius=57.0, body_pitch=8.0,
                       shield_azimuth=-92.0, shield_radius=46.0, shield_height=58.0)
SPIN_ATTACK = dict(length=27, start=CHARGE_POSE, keys=[
    (2, "out", SPIN_ANTICIPATION),
    (5, "in", SPIN_START),
    (9, "linear", SPIN_TURNING),
    (12, "out", SPIN_FINISH),
    (18, "out", SPIN_HOLD),
    (27, "inout", pose(body_yaw=360.0)),
])

# Right-button whirlwind: continuous turning at a constant rate, one turn per loop.
WHIRLWIND = dict(length=15, sword=dict(azimuth=90.0, height=64.0, elevation=-8.0, radius=55.0),
                 shield_azimuth=-95.0, shield_radius=46.0, body_wobble=2.0)


# How a pose parameter moves from one key into the next (t and the result both run from 0 to 1).
EASINGS = {
    "linear": lambda t: t,
    "in": lambda t: t * t * (1.5 - 0.5 * t),     # accelerates from rest into the key at 1.5x the average speed: strikes
    "out": lambda t: 1.0 - (1.0 - t) ** 2,       # decelerates into the key: overshoots, holds, the charge draw-back
    "inout": lambda t: t * t * (3.0 - 2.0 * t),  # slow, fast, slow: wind-ups, recoveries
}
# Strikes sweep the sword up to about 100 degrees a frame. The hands are translated, so between two keys they
# move on a straight chord; keying every half frame keeps them on their arcs, clear of the body.
KEYS_PER_FRAME = 2


def eased_pose(start, keys, frame):
    """The pose at a (possibly fractional) frame: the start pose at frame 0, then each key eased in from the one before."""
    previous_frame, previous = 0, start
    for key_frame, easing, target in keys:
        if frame <= key_frame:
            t = EASINGS[easing]((frame - previous_frame) / (key_frame - previous_frame))
            return {name: previous[name] + (target[name] - previous[name]) * t for name in REST_POSE}
        previous_frame, previous = key_frame, target
    return dict(previous)


def key_pose(rig, frame, p):
    body_turn = Matrix.Rotation(math.radians(p["body_yaw"]), 3, "Z")
    hand_frame = body_turn @ Matrix.Rotation(math.radians(p["body_pitch"]), 3, "X")  # yaw and forward lean, no roll
    lift = Vector((0.0, 0.0, p["lift"]))
    key_bone(rig, "body", frame, (p["body_pitch"], p["body_roll"], p["body_yaw"]), lift)

    sword_hand = azimuth_vector(p["sword_azimuth"]) * p["sword_radius"] + Vector((0.0, 0.0, p["sword_height"]))
    blade = (Matrix.Rotation(math.radians(-p["blade_azimuth"]), 3, "Z")
             @ Matrix.Rotation(math.radians(90.0 - p["blade_elevation"]), 3, "X"))
    key_bone_matrix(rig, "sword_hand", frame, hand_frame @ blade, hand_frame @ sword_hand + lift - SWORD_HAND_REST)

    shield_hand = azimuth_vector(p["shield_azimuth"]) * p["shield_radius"] + Vector((0.0, 0.0, p["shield_height"]))
    shield = Matrix.Rotation(math.radians(SHIELD_REST_AZIMUTH - p["shield_azimuth"] + p["shield_turn"]), 3, "Z")
    key_bone_matrix(rig, "shield_hand", frame, hand_frame @ shield, hand_frame @ shield_hand + lift - SHIELD_CENTER)


def key_eased_frames(rig, start, keys, length):
    """Key frames 0..length of the current action, KEYS_PER_FRAME times a frame."""
    for step in range(length * KEYS_PER_FRAME + 1):
        frame = step / KEYS_PER_FRAME
        key_pose(rig, frame, eased_pose(start, keys, frame))


def build_keyed_action(rig, name, spec):
    new_action(rig, name, spec["length"])
    key_eased_frames(rig, spec["start"], spec["keys"], spec["length"])


def build_charge(rig):
    """The draw-back into CHARGE_POSE, then the charging loop and the charged loop, each starting and ending on CHARGE_POSE."""
    enter, loop = CHARGE["enter_length"], CHARGE["loop_length"]
    new_action(rig, "Charge", enter + 2 * loop)
    key_eased_frames(rig, REST_POSE, CHARGE["enter_keys"], enter)
    for frame in range(2 * loop + 1):
        sword_shake, body_shake, cycles = CHARGE["charging_tremble"] if frame < loop else CHARGE["charged_tremble"]
        wave = math.sin(2 * math.pi * cycles * (frame % loop) / loop) if frame != 2 * loop else 0.0
        key_pose(rig, enter + frame, dict(CHARGE_POSE, sword_azimuth=CHARGE_POSE["sword_azimuth"] + sword_shake * wave,
                                          sword_height=CHARGE_POSE["sword_height"] + 0.5 * sword_shake * wave,
                                          body_roll=body_shake * wave))


def build_whirlwind(rig):
    spec = WHIRLWIND
    new_action(rig, "Whirlwind", spec["length"])
    sword = spec["sword"]
    for frame in range(spec["length"] + 1):
        turn = 360.0 * frame / spec["length"]
        wobble = spec["body_wobble"] * math.sin(2 * math.pi * frame / spec["length"])
        key_pose(rig, frame, slash_pose(sword["azimuth"], sword["height"], turn, elevation=sword["elevation"],
                                        radius=sword["radius"], body_roll=wobble,
                                        shield_azimuth=spec["shield_azimuth"], shield_radius=spec["shield_radius"]))


def write_timings(path):
    """Timings the Unreal import needs to build the montages, in seconds."""
    timings = {
        "cancel_window_start": {name: spec["cancel_window_start"] / FPS for name, spec in LIGHT_ATTACKS.items()},
        "charge_sections": {"Enter": 0.0, "Charging": CHARGE["enter_length"] / FPS,
                            "Charged": (CHARGE["enter_length"] + CHARGE["loop_length"]) / FPS},
    }
    with open(path, "w", encoding="utf-8") as stream:
        json.dump(timings, stream, indent=2)


def bind_mesh(mesh, rig):
    mesh.parent = rig
    modifier = mesh.modifiers.new("Armature", "ARMATURE")
    modifier.object = rig


def export_fbx(path, mesh, rig):
    bpy.ops.object.select_all(action="DESELECT")
    mesh.select_set(True)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=True, object_types={"ARMATURE", "MESH"},
        apply_scale_options="FBX_SCALE_NONE", add_leaf_bones=False, armature_nodetype="NULL",
        bake_anim=True, bake_anim_use_all_actions=True, bake_anim_use_nla_strips=False,
        bake_anim_force_startend_keying=True, bake_anim_step=1.0 / KEYS_PER_FRAME, bake_anim_simplify_factor=0.0,
        mesh_smooth_type="FACE")


# --- Preview -------------------------------------------------------------------------------------
def setup_preview_scene(scene):
    scene.render.engine = "BLENDER_EEVEE_NEXT" if "BLENDER_EEVEE_NEXT" in {e.identifier for e in bpy.types.RenderSettings.bl_rna.properties["engine"].enum_items} else "BLENDER_EEVEE"
    scene.render.resolution_x = scene.render.resolution_y = 320
    scene.render.film_transparent = False
    scene.view_settings.view_transform = "Standard"
    world = bpy.data.worlds.new("PreviewWorld")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.55, 0.65, 0.8, 1.0)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
    scene.world = world
    bpy.ops.mesh.primitive_plane_add(size=2000, location=(0, 0, 0))
    ground = bpy.context.active_object
    ground_material = bpy.data.materials.new("M_PreviewGround")
    ground_material.use_nodes = True
    ground_bsdf = ground_material.node_tree.nodes["Principled BSDF"]
    ground_bsdf.inputs["Base Color"].default_value = (0.18, 0.35, 0.12, 1.0)
    ground_bsdf.inputs["Roughness"].default_value = 1.0
    ground_bsdf.inputs["Specular IOR Level"].default_value = 0.0
    ground.data.materials.append(ground_material)
    sun_data = bpy.data.lights.new("Sun", "SUN")
    sun_data.energy = 3.5
    sun = bpy.data.objects.new("Sun", sun_data)
    sun.rotation_euler = Euler((math.radians(50), math.radians(10), math.radians(-35)), "XYZ")
    scene.collection.objects.link(sun)
    fill_data = bpy.data.lights.new("Fill", "SUN")
    fill_data.energy = 1.6
    fill = bpy.data.objects.new("Fill", fill_data)
    fill.rotation_euler = Euler((math.radians(60), math.radians(-15), math.radians(150)), "XYZ")
    scene.collection.objects.link(fill)
    camera_data = bpy.data.cameras.new("PreviewCamera")
    camera_data.clip_start, camera_data.clip_end = 1.0, 10000.0
    camera_data.lens = 50
    camera = bpy.data.objects.new("PreviewCamera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    return camera


def aim_camera(camera, location, target=(0, 0, 70)):
    camera.location = location
    direction = Vector(target) - Vector(location)
    camera.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def render_sheet(scene, rig, action_name, frames, path, columns=4):
    rig.animation_data.action = bpy.data.actions[action_name]
    tiles = []
    for frame in frames:
        scene.frame_set(frame)
        scene.render.filepath = path + f"_tmp_{frame:03d}.png"
        bpy.ops.render.render(write_still=True)
        image = bpy.data.images.load(scene.render.filepath)
        width, height = image.size
        pixels = numpy.array(image.pixels[:], dtype=numpy.float32).reshape(height, width, 4)
        tiles.append(pixels)
        bpy.data.images.remove(image)
        os.remove(scene.render.filepath)
    rows = math.ceil(len(tiles) / columns)
    height, width = tiles[0].shape[:2]
    sheet = numpy.ones((rows * height, columns * width, 4), dtype=numpy.float32)
    for index, tile in enumerate(tiles):
        row, column = divmod(index, columns)
        top = (rows - 1 - row) * height  # Blender images are stored bottom-up
        sheet[top:top + height, column * width:(column + 1) * width] = tile
    output = bpy.data.images.new("sheet", columns * width, rows * height, alpha=True)
    output.pixels = sheet.ravel()
    output.filepath_raw = path + ".png"
    output.file_format = "PNG"
    output.save()
    bpy.data.images.remove(output)


def render_previews(scene, rig, preview_dir):
    camera = setup_preview_scene(scene)
    views = {"front": (-170, -330, 120), "back": (90, 340, 115), "side": (360, -60, 110), "high": (-200, -320, 300)}
    def evenly(length):
        return [round(i * length / 8) for i in range(8)]

    def key_frames(spec):
        return [0] + [frame for frame, _, _ in spec["keys"]]

    sheets = [
        ("Idle", evenly(IDLE["length"]), ["front"]),
        ("Walk", evenly(WALK["length"]), ["front", "back", "side"]),
        ("Run", evenly(RUN["length"]), ["front"]),
        *[(name, key_frames(spec), ["high"]) for name, spec in LIGHT_ATTACKS.items()],
        ("Charge", evenly(CHARGE["enter_length"] + 2 * CHARGE["loop_length"]), ["high"]),
        ("SpinAttack", key_frames(SPIN_ATTACK), ["high"]),
        ("Whirlwind", evenly(WHIRLWIND["length"]), ["high"]),
    ]
    for action_name, frames, view_names in sheets:
        for view_name in view_names:
            aim_camera(camera, views[view_name])
            render_sheet(scene, rig, action_name, frames, os.path.join(preview_dir, f"{action_name}_{view_name}"))


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:]
    output_dir = arguments[0]
    preview_dir = arguments[1] if len(arguments) > 1 else None
    os.makedirs(output_dir, exist_ok=True)

    scene = reset_scene()
    material = make_material()
    mesh = build_mesh(material)
    rig = build_armature()
    bind_mesh(mesh, rig)
    build_idle(rig)
    build_locomotion(rig, "Walk", WALK)
    build_locomotion(rig, "Run", RUN)
    for name, spec in LIGHT_ATTACKS.items():
        build_keyed_action(rig, name, spec)
    build_charge(rig)
    build_keyed_action(rig, "SpinAttack", SPIN_ATTACK)
    build_whirlwind(rig)
    rig.animation_data.action = bpy.data.actions["Idle"]
    scene.frame_start, scene.frame_end = 0, IDLE["length"]

    bpy.context.preferences.filepaths.save_version = 0  # no WoodenFigure.blend1 backup when overwriting
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(output_dir, "WoodenFigure.blend"))
    export_fbx(os.path.join(output_dir, "WoodenFigure.fbx"), mesh, rig)
    write_timings(os.path.join(output_dir, "WoodenFigure_timings.json"))
    if preview_dir:
        os.makedirs(preview_dir, exist_ok=True)
        render_previews(scene, rig, preview_dir)
    print("[WoodenFigure] done", {"actions": [a.name for a in bpy.data.actions], "bones": list(BONES)})


main()
