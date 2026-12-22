"""The weather controller's rules in Python, shared by check_controller.py and check_editor_tick.py, how the checks type into it, and the
blue noise of the cloud shadow rays as the GPU reads it, for check_gpu.py."""
import cloud_reference as ref
import weather_table as table

WORLD_ANCHOR = (1113.02649, -1290.67725, 0.0)       # game position of the UE origin: WorldAnchor's default (cloud_graph.game_position)


def game_point(centimetres):
    """A UE world position as a game position: metres, Y mirrored, plus the world anchor."""
    x, y, z = centimetres
    return x * 0.01 + WORLD_ANCHOR[0], -y * 0.01 + WORLD_ANCHOR[1], z * 0.01 + WORLD_ANCHOR[2]


def type_weight(controller, preset, weight=1.0, **others):
    """Set one weight the way the details panel does: a new map, with a change notification, which reruns construction.
    get_editor_property returns the actor's own map, so changing that in place would bypass the notification."""
    import unreal
    weights = unreal.Map(unreal.CurveTable, float)
    for key, value in controller.get_editor_property("weather_weights").items():
        weights[key] = value
    weights[preset] = weight
    controller.set_editor_properties(dict(others, weather_weights=weights))


def read_blue_noise(world):
    """T_RDR2Weather_BlueNoise, the noise that moves the cloud shadow rays' starts, read the way M_RDR2Weather_ShadowRays reads it, before
    its fraction is taken: rows of values 0 to 1, row = texel row & 63. A temporary unlit material draws it into a float target; 1 is
    added so that a result of the fallback material shows. Nothing is saved."""
    import unreal
    mel = unreal.MaterialEditingLibrary
    material = unreal.new_object(unreal.Material, name="M_RDR2WeatherBlueNoiseProbe")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    noise = mel.create_material_expression(material, unreal.MaterialExpressionTextureSample)
    noise.set_editor_properties(dict(texture=unreal.load_asset("/RDR2VolumetricClouds/Textures/T_RDR2Weather_BlueNoise"),
                                     sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE,
                                     mip_value_mode=unreal.TextureMipValueMode.TMVM_MIP_LEVEL, const_mip_value=0))
    mel.connect_material_expressions(mel.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate), "", noise, "UVs")
    lifted = mel.create_material_expression(material, unreal.MaterialExpressionAdd)
    lifted.set_editor_property("const_b", 1.0)
    mel.connect_material_expressions(noise, "R", lifted, "A")
    mel.connect_material_property(lifted, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(material)
    target = unreal.RenderingLibrary.create_render_target2d(world, 64, 64, unreal.TextureRenderTargetFormat.RTF_RGBA32F)
    unreal.RenderingLibrary.draw_material_to_render_target(world, target, material)
    pixels = unreal.RenderingLibrary.read_render_target_raw(world, target, False)
    rows = [[pixels[row * 64 + column].r - 1.0 for column in range(64)] for row in range(64)]
    assert all(0.0 <= value <= 1.0 for row in rows for value in row), "the blue noise probe did not draw"
    return rows


class Expected:
    """A weight newly set to 1 asks for that weather; one linear transition at a time, and a weather asked for meanwhile waits for it
    to end; the wind of the current mix carries the clouds; the weights show the mix."""
    def __init__(self, weather, curves):
        self.curves, self.count = curves, len(curves)
        self.start, self.end, self.next, self.blend = weather, weather, None, 0.0
        self.drift = dict(map=(0, 0), large=(0, 0, 0), detail=(0, 0, 0), cirrus=0)

    def weights(self):
        shown = [0.0] * self.count
        if self.next is not None:
            shown[self.next] = 1.0
        shown[self.end] = self.blend
        shown[self.start] = 1.0 if self.start == self.end else 1.0 - self.blend
        return shown

    def ask(self, weather):
        if self.weights()[weather] >= 1:
            return
        if self.start == self.end:
            self.end = weather
        else:
            self.next = None if weather == self.end else weather

    def advance(self, seconds, hour, transition):
        if self.start == self.end and self.next is not None:
            self.end, self.next = self.next, None
        if self.start != self.end:
            self.blend = min(self.blend + seconds / max(transition, 0.001), 1.0)
            if self.blend >= 1:
                self.start, self.blend = self.end, 0.0
        step = ref.wind_drift(self.state(hour), seconds)
        for name in ("map", "large", "detail"):
            self.drift[name] = ref.add(self.drift[name], step[name])
        self.drift["cirrus"] += self.state(hour)["wind_speed"] * seconds

    def state(self, hour): return table.mix(table.sample(self.curves, self.start, hour), table.sample(self.curves, self.end, hour), self.blend)
