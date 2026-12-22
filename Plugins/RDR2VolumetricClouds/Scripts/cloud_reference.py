"""CPU reference of the RDR2 clouds: the same formulas the UE materials are built from, in metres and game axes.

Game axes: X east, Y north, Z up, 1 unit taken as 1 m. Whatever depends on weather and hour comes in as `state`, a dictionary of
weather_table.py fields. FRAME holds the constants of the recorded frame (C113.csv of the Codex study, record A); only those that no
weather changes are read here. The source textures stay in the study folder.
"""
import csv
import math
import struct
from weather_table import STUDY

GUIDE, DDS = STUDY / "UE-Cloud-Guide", STUDY / "Textures/Clouds"
DDS_HEADER = 148                                        # magic + header + DX10 extension
PLANET_RADIUS = 318000.0
CIRRUS_ALTITUDE, CIRRUS_SCALE = 8000.0, 1.2000000424450263e-05   # C85.w and C80.zw

with open(GUIDE / "C113.csv", encoding="utf-8-sig", newline="") as _file:
    FRAME = {int(row["C"]): tuple(float(row[k]) for k in "xyzw") for row in csv.DictReader(_file)}
MAP_SIZE = 1 / FRAME[43][3]


def clamp01(x): return min(max(x, 0.0), 1.0)
def lerp(a, b, t): return a + (b - a) * t
def add(a, b): return tuple(x + y for x, y in zip(a, b))
def scale(a, s): return tuple(x * s for x in a)
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def normalize(a): return scale(a, 1 / math.sqrt(dot(a, a)))


def sphere_hits(start, direction, center, radius):
    """Distances along a unit direction to where a line enters and leaves a sphere, or None when it misses."""
    offset = tuple(s - c for s, c in zip(start, center))
    half_b = dot(offset, direction)
    square = half_b * half_b - (dot(offset, offset) - radius * radius)
    if square < 0:
        return None
    root = math.sqrt(square)
    return -half_b - root, -half_b + root


def smoothstep(low, high, x):
    t = clamp01((x - low) / (high - low))
    return t * t * (3.0 - 2.0 * t)


# ------------------------------------------------------------------------------------------------ textures
def _rgb565(value): return ((value >> 11) / 31.0, (value >> 5 & 63) / 63.0, (value & 31) / 31.0)


def _bc1_colors(block, four_colors):
    first, second, bits = struct.unpack("<HHI", block)
    a, b = _rgb565(first), _rgb565(second)
    if four_colors or first > second:
        palette = (a, b, tuple((2 * x + y) / 3 for x, y in zip(a, b)), tuple((x + 2 * y) / 3 for x, y in zip(a, b)))
    else:
        palette = (a, b, tuple((x + y) / 2 for x, y in zip(a, b)), (0.0, 0.0, 0.0))
    return [palette[bits >> 2 * i & 3] for i in range(16)]


def _bc3_alpha(block):
    a, b, bits = block[0], block[1], int.from_bytes(block[2:8], "little")
    steps = [(a * (7 - i) + b * i) / 7 for i in range(1, 7)] if a > b else [(a * (5 - i) + b * i) / 5 for i in range(1, 5)] + [0, 255]
    palette = [a, b] + steps
    return [palette[bits >> 3 * i & 7] / 255.0 for i in range(16)]


def load_bc(name, size=512, alpha=False):
    """Mip 0 of a BC1 (alpha=False) or BC3 texture as rows of RGBA tuples."""
    data, stride = (DDS / name).read_bytes()[DDS_HEADER:], 16 if alpha else 8
    rows = [[None] * size for _ in range(size)]
    for index in range((size // 4) ** 2):
        block = data[index * stride:(index + 1) * stride]
        colors = _bc1_colors(block[-8:], four_colors=alpha)
        alphas = _bc3_alpha(block[:8]) if alpha else [1.0] * 16
        left, top = index % (size // 4) * 4, index // (size // 4) * 4
        for i in range(16):
            rows[top + i // 4][left + i % 4] = colors[i] + (alphas[i],)
    return rows


def load_profile(column):
    """Height profile in one atlas column, bottom of the cloud first, RGBA bytes."""
    data = (DDS / "cloudtypeatlas.dds").read_bytes()[DDS_HEADER:]
    texel = lambda row: data[(row * 128 + column) * 4:][:4]
    return [(t[2], t[1], t[0], t[3]) for t in (texel(127 - i) for i in range(128))]


def mix_profiles(a, b, blend):
    """The game blends the two whole profiles, not the columns between them. Values 0 to 1."""
    return [tuple(lerp(x, y, blend) / 255.0 for x, y in zip(p, q)) for p, q in zip(a, b)]


def load_volume(): return (DDS / "cloudnoisevolume.dds").read_bytes()[DDS_HEADER:]


def sample_2d(rows, u, v, wrap=True):
    """Bilinear, wrapping on both axes or clamped to the edge texels."""
    size = len(rows)
    index = (lambda i: i % size) if wrap else (lambda i: min(max(i, 0), size - 1))
    x, y = u * size - 0.5, v * size - 0.5
    x0, y0 = math.floor(x), math.floor(y)
    fx, fy = x - x0, y - y0
    a, b = rows[index(y0)], rows[index(y0 + 1)]
    left, right = index(x0), index(x0 + 1)
    return tuple(lerp(lerp(a[left][c], a[right][c], fx), lerp(b[left][c], b[right][c], fx), fy) for c in range(len(a[0])))


# ------------------------------------------------------------------------------------------------ wind
def wind_drift(wind, seconds):
    """How far the wind has carried the coverage, the large noise and the detail noise after `seconds`, in metres."""
    angle = math.radians(wind["wind_from"])
    x, y = -math.sin(angle) * wind["wind_speed"], -math.cos(angle) * wind["wind_speed"]
    large, detail = wind["large_scale_wind_velocity_scale"], wind["cloud_detail_wind_velocity_scale"]
    return dict(map=scale((x, y), seconds), large=scale((x, y, wind["large_scale_wind_vertical_speed"]), large * seconds),
                detail=scale((x, y, wind["cloud_detail_wind_vertical_speed"]), detail * seconds), upwind=(math.sin(angle), math.cos(angle)))


# ------------------------------------------------------------------------------------------------ coverage
def coverage(u, v, state, noise, region, drift=(0.0, 0.0), offsets=(FRAME[53], FRAME[54])):
    """Coverage of the two horizontal layers at a generator coordinate, 0 to 1 over the map, v growing southwards."""
    mask = sample_2d(region, u, v)
    radius = math.hypot((u % 1) * 2 - 1, (v % 1) * 2 - 1)
    layers = []
    for i, sign in enumerate((1, -1)):                                    # the second layer reads the noise backwards
        field = lambda name: state[f"cloud_horizontal_shape_{name}"]
        n = sample_2d(noise, sign * u + offsets[i][0] + drift[0] / MAP_SIZE, sign * v + offsets[i][1] - drift[1] / MAP_SIZE)
        octaves = [clamp01((value - field(f"noise_bounds_{i}_{c}_x")) / (field(f"noise_bounds_{i}_{c}_y") - field(f"noise_bounds_{i}_{c}_x")))
                   for value, c in zip((n[2], n[0], n[1]), "rgb")]        # the fields called r, g, b belong to texture B, R, G
        amount = clamp01(dot(octaves, [field(f"octave_{i}_{c}") for c in "xyz"]))
        shape = smoothstep(field(f"{i}_y"), field(f"{i}_z"), amount) * state["cloud_density"]
        near, far = (state[f"cloud_map_erosion_0_{c}" + ("#2" if i else "")] for c in "xy")
        layers.append(clamp01(shape * smoothstep(near, far, radius) + dot(mask, [state[f"cloud_region_mask_{i}_{c}"] for c in "xyzw"])))
    return tuple(layers)


def bake_coverage(state, noise, region, drift=(0.0, 0.0)):
    """The 512 x 512 map the game renders every frame: rows of (layer 0, layer 1), stored upside down."""
    return [[coverage((x + 0.5) / 512, (511.5 - row) / 512, state, noise, region, drift) for x in range(512)] for row in range(512)]


# ------------------------------------------------------------------------------------------------ density and light
class Reference:
    """Density and lighting of a world position. `cover(x, y)` returns the coverage of the two layers at a world position."""
    def __init__(self, state, profile, cover, drift=None):
        self.state, self.profile, self.cover = state, profile, cover
        self.drift = drift or dict(large=(0.0, 0.0, 0.0), detail=(0.0, 0.0, 0.0))
        self.shadow = None                                                 # a CloudShadow, or none: the cloud shadow map's visibility is 1
        self.volume, self.warp = load_volume(), load_bc("fogsampleoffsetnoise.dds")

    def noise(self, p):
        q = [c * 32 - 0.5 for c in p]
        base = [math.floor(c) for c in q]
        total = 0.0
        for corner in range(8):
            offset = (corner & 1, corner >> 1 & 1, corner >> 2)
            weight = math.prod(q[i] - base[i] if offset[i] else 1 - (q[i] - base[i]) for i in range(3))
            x, y, z = ((base[i] + offset[i]) % 32 for i in range(3))
            total += weight * self.volume[x + 32 * (y + 32 * z)]
        return total / 255.0

    def altitude(self, p, center):
        """Height over a sphere whose top lies below `center`."""
        return math.sqrt((p[0] - center[0]) ** 2 + (p[1] - center[1]) ** 2 + (p[2] + PLANET_RADIUS) ** 2) - PLANET_RADIUS

    def layer_height(self, p, center):
        """0 at the cloud base, 1 at 1300 m above it. No weather changes this scale."""
        return clamp01((self.altitude(p, center) - self.state["cloud_height"]) * FRAME[42][2])

    def shape(self, sheared, p, h):
        """Wide shape, uneroded density, the profile's detail type at `p` and the second layer's coverage, read at `sheared`."""
        s, cover = self.state, self.cover(*sheared[:2])
        row = h * 128 - 0.5
        low = math.floor(row)
        a, b = (self.profile[min(max(i, 0), 127)] for i in (low, low + 1))
        profile = [lerp(x, y, row - low) for x, y in zip(a, b)]
        first = smoothstep(1 - profile[0] + s["cloud_type_smooth_0_x"], 1 - profile[0] + s["cloud_type_smooth_0_y"], cover[0])
        second = smoothstep(1 - profile[1] + s["cloud_type_smooth_x"], 1 - profile[1] + s["cloud_type_smooth_y"], cover[1])
        wide = min(first + profile[2] * second, 1.0)
        large = self.noise(scale(add(p, blown(FRAME[60], self.drift["large"])), FRAME[58][1]))
        low, high = (lerp(s[f"cloud_large_noise_low_{c}"], s[f"cloud_large_noise_high_{c}"], h) for c in "yz")
        return wide, wide * clamp01((large - low) / (high - low)), profile[3], cover[1]

    def erosion_top(self, detail_type): return lerp(self.state["cloud_detail_noise_low_x"], self.state["cloud_detail_noise_high_x"], detail_type)

    def erode(self, base, p, detail_type, warp=(0.0, 0.0, 0.0), threshold=None):
        if threshold is None:
            threshold = 1 - self.noise(add(scale(add(p, scale(blown(FRAME[59], self.drift["detail"]), 1.5)), FRAME[58][0]), warp))
        return clamp01((base - threshold) / max(self.erosion_top(detail_type) - threshold, 0.00001))

    def shear(self, p, h): return add(p, scale(self.upwind, h * self.state["cloud_wind_shear"]))

    @property
    def upwind(self): return self.drift.get("upwind", RECORDED_UPWIND) + (0.0,)

    def cloud(self, p, center):
        """Cloud density of a view sample, per metre, and the rain veil below the second layer's coverage."""
        s, h = self.state, self.layer_height(p, center)
        wide, base, detail_type, cover = self.shape(self.shear(p, h), p, h)
        rain = clamp01(cover - s["rain_threshold"]) * s["rain_density_falloff"] * (1 - min(h * 10, 1))
        if h <= 0 or wide <= 0:
            return 0.0, rain
        uvw = scale(add(p, blown(FRAME[59], self.drift["detail"])), FRAME[70][3])
        top_view, side_view = sample_2d(self.warp, uvw[0], uvw[1]), sample_2d(self.warp, uvw[0], uvw[2])
        strength = lerp(s["cloud_detail_noise_low_y"], s["cloud_detail_noise_high_y"], detail_type)
        warp = tuple((2 * a + 2 * b - 2) * strength for a, b in zip(top_view[:3], side_view[:3]))
        return self.erode(base, p, detail_type, warp), rain

    def medium(self, p, center):
        """Cloud density and total density with haze and rain. The game ends every ray at the weather's cloud top."""
        s = self.state
        if self.altitude(p, center) > s["cloud_height_top"]:
            return 0.0, 0.0
        cloud, rain = self.cloud(p, center)
        haze = (1 - clamp01((p[2] - s["fog_height"]) / max(s["fog_falloff"], 0.0001))) ** 3 * s["fog_density"]
        return cloud, cloud + (haze + rain) * s["localized_fog_density_mult_raymarch"]

    def light_step(self, to_sun):
        """Spacing of the light samples: from straight up towards the sun by the weather's share, then one step long."""
        share = self.state["direct_light_absorption_zenith_bias"]
        tilted = add(scale((0.0, 0.0, 1.0), 1 - share), scale(to_sun, share))
        return scale(tilted, self.state["direct_light_absorption_dist"] / math.sqrt(dot(tilted, tilted)))

    def light(self, p, center, density, to_sun=FRAME[70][:3]):
        """Visibility towards the sun and towards the sky for a sample inside a cloud."""
        s, sheared = self.state, self.shear(p, self.layer_height(p, center))
        step, visible, near = self.light_step(to_sun), 1.0, 0.0
        for k, weight in ((0.25, 0.1), (0.5, 0.2), (1, 0.4), (2, 0.8), (4, 1.6)):
            q = add(sheared, scale(step, k))                              # no second shear at the light samples
            _, base, detail_type, _ = self.shape(q, q, self.layer_height(q, center))
            eroded = self.erode(base, q, detail_type)
            visible *= math.exp(-(base + eroded) * s["direct_light_absorption"] * weight)
            if k == 1:
                near = base + density + eroded
        sun = visible * (1 - math.exp(-near * s["powder_exponent"]))
        q = add(sheared, (0, 0, 100))
        _, base, detail_type, _ = self.shape(q, q, self.layer_height(q, center))
        above = self.erode(base, q, detail_type, threshold=0.15)
        sky = math.exp(-(near - density * (1 - s["ambient_absorption_local"]) + 3 * above) * s["ambient_absorption"])
        return sun, sky

    def phase(self, cosine, density):
        s = self.state
        g = min(s["anisotropy_high_density"], 0.99)
        back = clamp01(density / max(s["density_backscatter_ratio"], 0.0001)) * s["backscatter_intensity"]
        return henyey_greenstein(g * 0.6666666865, cosine) * s["anisotropy_low_mult"] * lerp(s["secondary_phase_density_mult"], 1, density) \
            + max(henyey_greenstein(g, cosine), back)

    def height_visibility(self, p):
        """The game's height visibility of a sample: darkest below the base height, none above base + falloff (game height, metres)."""
        s = self.state
        shadow = math.sqrt(clamp01(1 - (p[2] - s["fog_shadow_base_height"]) / s["fog_shadow_falloff"])) * s["local_atmosphere_fog_shadow_amount"]
        return (1 - shadow) ** 2

    def shadow_density(self, p, center):
        """Density a cloud shadow ray integrates: the wide shape times the large noise, unsheared and uneroded, stretched so that
        0.15 is empty and the weather's erosion threshold cloud_detail_noise_low_x is full."""
        _, base, _, _ = self.shape(p, p, self.layer_height(p, center))
        return clamp01((base - 0.15) / (self.state["cloud_detail_noise_low_x"] - 0.15))

    def sources(self, p, center, cosine, to_sun=FRAME[70][:3]):
        """Total density and the three light integrands: sky, sun with phase, sun without phase. All three take the height visibility;
        the sky's multiplier on it, fog_shadow_ambient_mult, is 1 in every weather. The cloud shadow map darkens the sun with phase
        everywhere and the sun without phase only where there is rain but no cloud; it is read at the sheared position."""
        cloud, density = self.medium(p, center)
        if density <= 0:
            return 0.0, (0.0, 0.0, 0.0)
        sun, sky = self.light(p, center, cloud, to_sun) if cloud > 0 else (math.exp(-density * self.state["local_absorption"]),) * 2
        height = self.height_visibility(p)
        shadow = self.shadow.visibility(self.shear(p, self.layer_height(p, center))) if self.shadow else 1.0
        return density, (sky * height, self.phase(cosine, density) * sun * height * shadow, sun * height * (1.0 if cloud > 0 else shadow))

    def march(self, camera, direction, samples_at_15km, to_sun=FRAME[70][:3], top=1500.0, stop=FRAME[58][2]):
        """UE's loop: even steps between 160 m and the layer top, the ground or 22 km, until `stop` of the light
        is left. Returns steps, transmittance, light integrals."""
        n = scale(direction, 1 / math.sqrt(dot(direction, direction)))
        up = camera[2] + PLANET_RADIUS
        b, end = up * n[2], 22000.0
        for radius, sign in ((PLANET_RADIUS + top, 1), (PLANET_RADIUS, -1)):
            root = b * b - up * up + radius * radius
            if root >= 0 and -b + sign * math.sqrt(root) > 0:
                end = min(end, -b + sign * math.sqrt(root))
        count = max(2, int(samples_at_15km * min((end - 160) / 15000, 1)))
        step, cosine = (end - 160) / count, dot(n, to_sun)
        transmittance, light = 1.0, [0.0, 0.0, 0.0]
        for i in range(count):
            density, source = self.sources(add(camera, scale(n, 160 + (i + 0.5) * step)), camera, cosine, to_sun)
            through = math.exp(-density * step)
            light = [a + transmittance * s * (1 - through) for a, s in zip(light, source)]
            transmittance *= through
            if transmittance < stop:
                break
        return count, transmittance, light


def view_ray(ix, iy):
    """Unnormalised view direction of a 1920 x 1080 pixel of the recorded frame."""
    ndc = ((ix + 0.5) * FRAME[30][0] * 2 - 1, 1 - (iy + 0.5) * FRAME[30][1] * 2, 1.0)
    return tuple(dot(ndc, FRAME[i][:3]) for i in (24, 25, 26))


def blown(offset, drift): return tuple(o - d for o, d in zip(offset, drift))
def henyey_greenstein(g, cosine): return (1 - g * g) / (1 + g * g - 2 * g * cosine) ** 1.5 / (4 * math.pi)


RECORDED_UPWIND = tuple(c / 400 for c in FRAME[44][:2])                   # C44.xy = upwind direction x 400 m of shear


# ------------------------------------------------------------------------------------------------ cloud shadow map
SHADOW_WIDTH = 10000.0               # misc.fog.cloud_shadow_coverage: metres across the map
SHADOW_OFFSET = 1.0                  # misc.fog.cloud_shadow_offset: the map plane lies this share of the way from the ground to the cloud top
SHADOW_REACH = FRAME[64][3]          # C64.w, 32000 m: the longest shadow ray, and how far towards the light the map's centre may lie
SHADOW_STEP = 150.0                  # metres per step of a shadow ray (the game multiplies by 0.0066666668); at least two steps
SHADOW_JITTER = 37.5                 # metres a shadow ray starts further back towards the light, times the fraction of a blue noise value
SHADOW_GROUND = -57.0                # G[364]: the ground height shadow rays stop at, as the recorded world bounds hold (ReceiverInputs.json)
SHADOW_EXPONENT_SCALE = 318000.0     # the encoding's exponent per metre is the weather's cloud_shadow_exponent over this
SHADOW_EDGE = 0.9                    # share of the half width after which the map fades to cloud_shadow_base
SHADOW_STOP = 0.001                  # a shadow ray stops once less light than this is left


def load_blue_noise():
    """Layer 0 of the game's blue_noise_64 (64 x 64 x 32 layers, R16 unorm), the candidate for the noise the shadow rays read (t25,
    g_BlueNoise): rows of values 0 to 1. Which texture the game binds there is not recorded; the name and layout match."""
    data = (STUDY / "Textures/Related/blue_noise_64.dds").read_bytes()[DDS_HEADER:DDS_HEADER + 64 * 64 * 2]
    values = struct.unpack("<4096H", data)
    return [[value / 65535 for value in values[row * 64:row * 64 + 64]] for row in range(64)]


class ShadowProjection:
    """The plane of the shadow map: across the light, through the point where the light that reaches the ground below the camera
    enters the cloud top. `down` is the light's direction of travel; game axes."""
    def __init__(self, camera, to_light, top):
        ground = (camera[0], camera[1], 0.0)
        self.sphere = (camera[0], camera[1], -PLANET_RADIUS)
        hits = sphere_hits(ground, to_light, self.sphere, PLANET_RADIUS + top)
        reach = hits[1] if hits and hits[1] <= SHADOW_REACH else SHADOW_REACH
        self.center = add(ground, scale(to_light, reach * SHADOW_OFFSET))
        self.down = scale(to_light, -1.0)
        axis = next((a for a in ((0.0, 0.0, 1.0), (1.0, 0.0, 0.0)) if abs(dot(self.down, a)) <= 0.99), (0.0, 1.0, 0.0))
        self.across = normalize(cross(self.down, axis))
        self.along = normalize(cross(self.down, self.across))

    def place(self, p):
        """Map coordinates, 0 to 1 across and along, and the depth along the light below the plane in metres."""
        offset = tuple(a - b for a, b in zip(p, self.center))
        return dot(self.across, offset) / SHADOW_WIDTH + 0.5, dot(self.along, offset) / SHADOW_WIDTH + 0.5, dot(self.down, offset)

    def point(self, u, v):
        return add(self.center, add(scale(self.across, (u - 0.5) * SHADOW_WIDTH), scale(self.along, (v - 0.5) * SHADOW_WIDTH)))


class CloudShadow:
    """The game's cloud shadow map for one camera and light, and the sun visibility a sample reads from it (Vmap).

    `traced` texels a side are traced, one ray each; the samples read a map of `query` texels a side made from them. The game traces 2048
    and reads 1024: five query rows of 2 x 2 traced texels are averaged, then five of those across. A ray's start moves back towards the
    light by the fraction of the blue noise value at the traced texel & 63. Texels are worked out when first needed."""
    def __init__(self, reference, camera, to_light, traced=2048, query=1024):
        self.reference, self.camera, self.traced, self.query, self.noise = reference, camera, traced, query, load_blue_noise()
        self.projection = ShadowProjection(camera, to_light, reference.state["cloud_height_top"])
        self.exponent = reference.state["cloud_shadow_exponent"] / SHADOW_EXPONENT_SCALE
        self._rays, self._bands, self._texels = {}, {}, {}

    def ray(self, column, row):
        """One traced texel: e^(exponent x depth), with the depth where the light has mostly gone, from the map plane."""
        if (column, row) in self._rays:
            return self._rays[column, row]
        r, s, p = self.reference, self.reference.state, self.projection
        start = p.point((column + 0.5) / self.traced, (row + 0.5) / self.traced)
        top = sphere_hits(start, p.down, p.sphere, PLANET_RADIUS + s["cloud_height_top"])
        if top is None:
            encoded = 0.0                                                     # the game writes 0 where a ray misses the cloud top
        else:
            x = add(start, scale(p.down, top[0] - SHADOW_JITTER * math.modf(self.noise[row & 63][column & 63])[0]))
            if x[2] < SHADOW_GROUND:
                encoded = math.exp(top[0] * self.exponent)
            else:
                base = sphere_hits(x, p.down, p.sphere, PLANET_RADIUS + s["cloud_height"])
                length, ground = (base[0] if base else top[1]), SHADOW_REACH   # a ray that misses the cloud base ends where it leaves the top
                if p.down[2] < 0:
                    length = min(length, (x[2] - SHADOW_GROUND) / max(-p.down[2], 1e-6))
                    ground = min((start[2] - SHADOW_GROUND) / max(-p.down[2], 1e-6), SHADOW_REACH)
                length = min(length, SHADOW_REACH)
                steps = max(int(length / SHADOW_STEP), 2)
                step = length / steps
                transmittance, front = 1.0, ground
                for k in range(steps):
                    if transmittance <= SHADOW_STOP:
                        break
                    transmittance *= math.exp(-step * r.shadow_density(x, self.camera))
                    front += transmittance ** 4 * (step * k - front)          # moves the depth towards this step by the light left, to the 4th
                    x = add(x, scale(p.down, step))
                front = min(top[0] + front, ground)
                encoded = math.exp(self.exponent * (front + transmittance * (ground - front)))
        self._rays[column, row] = encoded
        return encoded

    def band(self, column, row):
        """First filter pass, at the query size: the mean of five rows, each the mean of its traced texels. Traced rows clamp at the edge."""
        if (column, row) not in self._bands:
            per = self.traced // self.query
            rows = (min(max((row + offset) * per + j, 0), self.traced - 1) for offset in range(-2, 3) for j in range(per))
            self._bands[column, row] = sum(self.ray(column * per + i, y) for y in rows for i in range(per)) / (5 * per * per)
        return self._bands[column, row]

    def texel(self, column, row):
        """Second filter pass: the mean of five first-pass texels across. Outside the map they count as 0, as the game's loads read."""
        if (column, row) not in self._texels:
            self._texels[column, row] = sum(self.band(x, row) for x in range(column - 2, column + 3) if 0 <= x < self.query) / 5
        return self._texels[column, row]

    def visibility(self, p):
        """Vmap at a sheared sample position: depth below the stored depth, darkened, faded to the weather's base value at the edge,
        squared, and no lower than what the weather lets through. The game's floor is 1 - cloud_shadow_alpha_scattering x l, with l a
        light weight it reads from two globals that are not identified; this takes l as 1, as the recorded frames have it."""
        s = self.reference.state
        u, v, depth = self.projection.place(p)
        edge = max(abs(2 * u - 1), abs(2 * v - 1))
        base = s["cloud_shadow_base"]
        if edge > 1:
            lit = base
        else:
            x, y = u * self.query - 0.5, v * self.query - 0.5
            x0, y0 = math.floor(x), math.floor(y)
            at = lambda i, j: self.texel(min(max(i, 0), self.query - 1), min(max(j, 0), self.query - 1))
            stored = lerp(lerp(at(x0, y0), at(x0 + 1, y0), x - x0), lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), x - x0), y - y0)
            lit = clamp01(stored / math.exp(self.exponent * depth))
            lit = clamp01(lit * (1 + s["cloud_shadow_darkening_fog"]) - s["cloud_shadow_darkening_fog"])
            lit = lerp(lit, base, clamp01((edge - SHADOW_EDGE) * 10))
        return max(lit * lit, 1 - s["cloud_shadow_alpha_scattering"])


# ------------------------------------------------------------------------------------------------ high clouds
def sun_tint(transmittance, state, fields=("dir_transmittance_col_mult", "dir_transmittance_intensity_mult")):
    """Sunlight on clouds as a share of the light outside the air. The game splits what the air lets through, divided by pi, into a
    colour of length 1 and a strength; a weather keeps only part of each. Captured frames agree within 4%."""
    light = scale(transmittance, 1 / math.pi)
    length = math.sqrt(dot(light, light))
    dimming = lerp(1, length, state[fields[1]])
    return tuple(lerp(1, c / max(length, 0.0001), state[fields[0]]) * dimming for c in light)


def high_clouds(state, texture, camera, view, to_sun, travelled=0.0):
    """Textured cirrus (opacity, phase) and the uniform high haze (opacity, phase) of a unit view direction, game axes."""
    cosine, g = dot(view, to_sun), state["anisotropy_cirrus"]
    haze = (1 - max(view[2], 0)) ** state["cloud_cirrostratus_falloff"] * state["cloud_cirrostratus_density"]
    haze_phase = max(henyey_greenstein(g, cosine), 0.1)
    if view[2] <= 0:
        return 0.0, 0.0, haze, haze_phase
    from_center = camera[2] + PLANET_RADIUS
    along = from_center * view[2]
    distance = math.sqrt(along * along - from_center ** 2 + (PLANET_RADIUS + CIRRUS_ALTITUDE) ** 2) - along
    u = (camera[0] + view[0] * distance - travelled) * CIRRUS_SCALE + FRAME[83][0]
    v = (camera[1] + view[1] * distance) * CIRRUS_SCALE + FRAME[83][1]
    thin, dense = sample_2d(texture, u, v)[2], sample_2d(texture, u * 2, v * 2)
    opacity = clamp01(lerp(dense[1] * state["cloud_cirrus_density_y"], dense[0] * state["cloud_cirrus_density_x"], thin))
    phase = max(henyey_greenstein(g, cosine) + henyey_greenstein(g * 0.6666666865, cosine) * opacity ** 2, state["phase_min_cirrus"])
    return opacity, phase, haze, haze_phase


# ------------------------------------------------------------------------------------------------ air and light
# The game's air at a weather value of 1, per metre at ground level, read from three captured frames.
GAS_WAVELENGTH = (680.0, 550.0, 440.0)                   # nm, where GAS_SCATTERING holds; gas scatters by the inverse fourth power
GAS_SCATTERING, OZONE_ABSORPTION, PARTICLE_SCATTERING = (5.4738e-6, 1.27898e-5, 3.1225e-5), (4.1776e-6, 1.01189e-5, 4.153e-7), 4.0e-6
PARTICLE_ABSORPTION, GAS_HEIGHT = 1 / 9, 8000.0
AIR_RADIUS, AIR_THICKNESS, SUN_WIDTH, SKY_EYE_HEIGHT = 6360000.0, 60000.0, 0.00935, 80.0
SKY_DIRECTIONS, REPEATED_SCATTERING = 64, 0.1           # the second is fitted to the captured frames
SUNLIGHT_HEIGHT, CIRRUS_LIGHT_HEIGHT = 1500.0, 8000.0


class AirLight:
    """A weather's air and the light the clouds get through it, as RDR2AirLight.cpp in the plugin works them out."""
    HEIGHTS = 32

    def __init__(self, state, to_sun):
        get = lambda name: state[f"sky_scattering_{name}"]
        self.state, self.to_sun = state, to_sun
        self.gas = tuple(g * (base / get(f"{color}_wavelength")) ** 4 / get("molecule_desnity_scaler")
                         for g, base, color in zip(GAS_SCATTERING, GAS_WAVELENGTH, ("red", "green", "blue")))
        self.gas_tint, self.particle_tint = (tuple(get(f"{which}_col_{c}") for c in "rgb") for which in ("sky", "sun"))
        self.ozone = scale(OZONE_ABSORPTION, get("ozone_concentration"))
        self.particles = PARTICLE_SCATTERING * get("aerosol_density_scale") * (1 + get("aerosol_absorption_scale"))
        self.particle_height, self.forward = get("aerosol_height") * 1000, min(get("mie_scatter"), 0.99)
        self.shares = [self._sun_left(AIR_THICKNESS * (i / (self.HEIGHTS - 1)) ** 3) for i in range(self.HEIGHTS)]

    @staticmethod
    def _height(start, up, distance):
        radius = AIR_RADIUS + start
        return max(math.sqrt(radius * radius + distance * (distance + 2 * radius * up)) - AIR_RADIUS, 0.0)

    @staticmethod
    def _to_space(start, up):
        radius = AIR_RADIUS + start
        return -radius * up + math.sqrt(max(radius * radius * (up * up - 1) + (AIR_RADIUS + AIR_THICKNESS) ** 2, 0.0))

    def above_horizon(self, height):
        """Share of the sun above the horizon of a height."""
        return smoothstep(0.0, SUN_WIDTH, math.asin(self.to_sun[2]) + math.acos(AIR_RADIUS / (AIR_RADIUS + height)))

    def _sun_left(self, height, steps=24):
        up, shown = self.to_sun[2], self.above_horizon(height)
        if shown <= 0:
            return 0.0, 0.0, 0.0
        length, near, gas, particles = self._to_space(height, up), 0.0, 0.0, 0.0
        for i in range(1, steps + 1):
            far = length * (i / steps) ** 3
            passed = self._height(height, up, (near + far) / 2)
            gas, particles = gas + math.exp(-passed / GAS_HEIGHT) * (far - near), particles + math.exp(-passed / self.particle_height) * (far - near)
            near = far
        return tuple(shown * math.exp(-(g + o) * gas - self.particles * (1 + PARTICLE_ABSORPTION) * particles) for g, o in zip(self.gas, self.ozone))

    def sun_left(self, height):
        """Share of the sunlight outside the air that arrives at a height, per channel."""
        place = clamp01(height / AIR_THICKNESS) ** (1 / 3) * (self.HEIGHTS - 1)
        below = min(int(place), self.HEIGHTS - 2)
        return tuple(lerp(a, b, place - below) for a, b in zip(self.shares[below], self.shares[below + 1]))

    def sky(self, direction, steps=20):
        """Light the sky sends from one direction, for a sun of illuminance 1."""
        cosine, g = dot(direction, self.to_sun), self.forward
        even = REPEATED_SCATTERING / (4 * math.pi)
        gas_phase = 3 / (16 * math.pi) * (1 + cosine * cosine) + even
        particle_phase = 3 * (1 - g * g) / (8 * math.pi * (2 + g * g)) * (1 + cosine * cosine) / (1 + g * g - 2 * g * cosine) ** 1.5 + even
        length, near, depth, light = self._to_space(SKY_EYE_HEIGHT, direction[2]), 0.0, [0.0] * 3, [0.0] * 3
        for i in range(1, steps + 1):
            far = length * (i / steps) ** 2
            height = self._height(SKY_EYE_HEIGHT, direction[2], (near + far) / 2)
            gas, particles, left = math.exp(-height / GAS_HEIGHT) * (far - near), math.exp(-height / self.particle_height) * (far - near), self.sun_left(height)
            for c in range(3):
                loss = (self.gas[c] + self.ozone[c]) * gas + self.particles * (1 + PARTICLE_ABSORPTION) * particles
                source = self.gas[c] * self.gas_tint[c] * gas_phase * gas + self.particles * self.particle_tint[c] * particle_phase * particles
                light[c] += source * left[c] * math.exp(-depth[c] - loss / 2)
                depth[c] += loss
            near = far
        return tuple(light)

    def sky_sums(self):
        """The game's ambient cube over the upper half of the sky, averaged over its faces, and the sky around the zenith."""
        sides, top, zenith = [0.0] * 3, [0.0] * 3, [0.0] * 3
        for k in range(SKY_DIRECTIONS):
            up = 1 - (k + 0.5) / SKY_DIRECTIONS
            turn, flat = int(f"{k:032b}"[::-1], 2) * 2 * math.pi / 2 ** 32, math.sqrt(1 - up * up)
            light = self.sky((flat * math.cos(turn), flat * math.sin(turn), up))
            for c in range(3):
                top[c] += light[c] * 3 / SKY_DIRECTIONS * up * up
                sides[c] += light[c] * 3 / SKY_DIRECTIONS * (1 - up * up)
                zenith[c] += light[c] / 12 if k in (0, 1, 2, 4, 8, 16, 32) else 0.0
        return tuple(((s + t) * math.pi + (s * 0.125 + t * 0.5) * 3) / 6 for s, t in zip(sides, top)), tuple(zenith)

    def colors(self, outside=10.0):
        """The vectors the controller writes to the parameter collection. `outside` is its SunOutsideAir."""
        s, outside = self.state, outside * self.state["sky_scattering_sun_intensity_multiplier"]
        color = lambda name: tuple(s[f"{name}_{c}"] for c in "rgb")
        upper, zenith = self.sky_sums()
        sky = tuple(v * s["sky_intensity"] * outside for v in color("sky_col"))
        from_sky = tuple(a * b / (math.pi * s["fog_isotropic_phase"]) for a, b in zip(upper, sky))
        size = math.sqrt(dot(from_sky, from_sky))
        on_cloud = scale(sun_tint(self.sun_left(SUNLIGHT_HEIGHT), s), self.above_horizon(SUNLIGHT_HEIGHT))
        on_cirrus = scale(sun_tint(self.sun_left(CIRRUS_LIGHT_HEIGHT), s, ("cirrus_dir_transmittance_col_mult", "cirrus_dir_transmittance_intensity_mult")),
                          self.above_horizon(CIRRUS_LIGHT_HEIGHT))
        sun = tuple(v * s["direct_light_intensity"] * outside for v in color("direct_light_color"))
        return dict(CloudSunLight=tuple(a * b for a, b in zip(on_cloud, sun)), CirrusSunLight=tuple(a * b for a, b in zip(on_cirrus, sun)),
                    CloudSunFill=tuple(a * b * c * s["dir_light_scattering_strength"] for a, b, c in zip(zenith, sky, color("direct_light_color"))),
                    CloudSkyLight=from_sky, AirInShadow=tuple(v / size * s["sky_scattering_shadow_filter"] if size > 1e-15 else 0.0 for v in from_sky))
