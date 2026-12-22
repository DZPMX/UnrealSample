"""Write the source files for import_assets.py. Game-derived data, so the output folder is the git-ignored tmp folder.

  CT_RDR2Weather_<weather>.csv     one preset per weather: a row per parameter, a column per hour key
  C_RDR2SunOrbit.csv               hour, angle of the sun along its orbit in degrees (sun_orbit.py)
  T_RDR2Weather_Profiles.png       128 x 22, height profile of each weather, cloud base on the left
  T_RDR2Weather_CoverageNoise.exr  512 x 512 half float, the noise the coverage is made of
  T_RDR2Weather_RegionMask.exr     512 x 512 half float, four regions of the map
  T_RDR2Weather_Cirrus.png         2048 x 2048, high clouds
  T_RDR2Cloud_Warp.png             512 x 512, displacement noise
  T_RDR2Cloud_NoiseSlices.png      256 x 128, the 32 cubed noise as 8 x 4 slices
  T_RDR2Weather_BlueNoise.png      64 x 64 16-bit grey, layer 0 of the blue noise the cloud shadow rays start from
  T_RDR2Weather_MeterMask.png      40 x 40 grey, white where the game measures the picture's brightness for the exposure
  T_RDR2Weather_LookTables.exr     768 x 48 half float, the nine look tables: humidity low, middle, high across, temperature low, middle,
                                   high down. Each is 16 cubed: red across a 16 x 16 tile, green down, blue picks the tile
"""
import shutil
import struct
import sys
import zlib
from pathlib import Path
import cloud_reference as ref
import sun_orbit
import weather_table as table

OUTPUT = Path(__file__).resolve().parents[3] / "tmp/rdr2cloud_20261220"
METER = (14, 26), (11, 37)                               # of 40 across and down: 0.35 to 0.65 and 0.275 to 0.925, from the shader of a captured frame


def write_png(path, width, height, pixels, grey=0):
    """Rows top to bottom: 8-bit RGBA, or one grey channel of `grey` bits, 8 or 16, big-endian."""
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    stride = width * (grey // 8 or 4)
    rows = b"".join(b"\0" + pixels[y * stride:(y + 1) * stride] for y in range(height))
    depth, colour = (grey, 0) if grey else (8, 6)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, colour, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def write_exr(path, rows):
    """Uncompressed half-float RGBA scanlines, rows top to bottom."""
    width, height = len(rows[0]), len(rows)
    attribute = lambda name, kind, data: name + b"\0" + kind + b"\0" + struct.pack("<I", len(data)) + data
    channels = b"".join(n + b"\0" + struct.pack("<iBxxxii", 1, 0, 1, 1) for n in (b"A", b"B", b"G", b"R")) + b"\0"
    window = struct.pack("<iiii", 0, 0, width - 1, height - 1)
    header = struct.pack("<II", 20000630, 2) + attribute(b"channels", b"chlist", channels) + attribute(b"compression", b"compression", b"\0") \
        + attribute(b"dataWindow", b"box2i", window) + attribute(b"displayWindow", b"box2i", window) \
        + attribute(b"lineOrder", b"lineOrder", b"\0") + attribute(b"pixelAspectRatio", b"float", struct.pack("<f", 1)) \
        + attribute(b"screenWindowCenter", b"v2f", struct.pack("<ff", 0, 0)) + attribute(b"screenWindowWidth", b"float", struct.pack("<f", 1)) + b"\0"
    line = 8 + width * 8
    offsets = b"".join(struct.pack("<Q", len(header) + height * 8 + y * line) for y in range(height))
    body = b"".join(struct.pack("<iI", y, width * 8) + struct.pack(f"<{width * 4}e", *(texel[c] for c in (3, 2, 1, 0) for texel in row))
                    for y, row in enumerate(rows))
    path.write_bytes(header + offsets + body)


def write_preset(path, index, curves):
    """Curve table source. The key at 24 repeats the first one, so the curve closes over midnight."""
    rows = [(table.PROFILE_ROW, [index] * 14)] + [(name, curves[field] + curves[field][:1]) for name, field, _ in table.PARAMETERS + table.AIR_PARAMETERS + table.WIND_PARAMETERS]
    lines = [["Name", *table.KEY_HOURS, 24]] + [[name, *map(repr, values)] for name, values in rows]
    path.write_text("\n".join(",".join(map(str, line)) for line in lines) + "\n", encoding="utf-8")


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    names, columns, curves = table.load()
    for index, name in enumerate(names):
        write_preset(OUTPUT / f"CT_RDR2Weather_{name}.csv", index, curves[index])
    (OUTPUT / "C_RDR2SunOrbit.csv").write_text("".join(f"{hour!r},{degrees!r}\n" for hour, degrees in sun_orbit.curve_keys()), encoding="utf-8")
    write_png(OUTPUT / "T_RDR2Weather_Profiles.png", 128, len(names), b"".join(bytes(t) for column in columns for t in ref.load_profile(column)))
    write_exr(OUTPUT / "T_RDR2Weather_CoverageNoise.exr", ref.load_bc("fog2dnoise512.dds", alpha=True))
    write_exr(OUTPUT / "T_RDR2Weather_RegionMask.exr", ref.load_bc("cloudregionmask.dds", alpha=True))
    shutil.copyfile(table.STUDY / "Preview/clouds_high.png", OUTPUT / "T_RDR2Weather_Cirrus.png")
    warp = ref.load_bc("fogsampleoffsetnoise.dds")
    write_png(OUTPUT / "T_RDR2Cloud_Warp.png", 512, 512, bytes(round(c * 255) for row in warp for texel in row for c in texel[:3] + (1.0,)))
    volume = ref.load_volume()
    slices = bytearray()
    for y in range(128):
        for x in range(256):
            value = volume[x % 32 + 32 * (y % 32 + 32 * (x // 32 + 8 * (y // 32)))]
            slices += bytes((value, value, value, 255))
    write_png(OUTPUT / "T_RDR2Cloud_NoiseSlices.png", 256, 128, bytes(slices))
    blue = ref.load_blue_noise()
    write_png(OUTPUT / "T_RDR2Weather_BlueNoise.png", 64, 64, struct.pack(">4096H", *(round(v * 65535) for row in blue for v in row)), grey=16)
    (left, right), (top, bottom) = METER
    write_png(OUTPUT / "T_RDR2Weather_MeterMask.png", 40, 40, bytes(255 * (left <= x < right and top <= y < bottom) for y in range(40) for x in range(40)), grey=8)
    looks = []
    for warmth in "lmh":
        tables = [struct.unpack("<12288f", (table.STUDY / f"LookTables/weather_lut_t{warmth}_h{damp}.f32").read_bytes()) for damp in "lmh"]
        looks += [[look[(y * 256 + x) * 3:(y * 256 + x) * 3 + 3] + (1.0,) for look in tables for x in range(256)] for y in range(16)]
    write_exr(OUTPUT / "T_RDR2Weather_LookTables.exr", looks)
    print("written to", OUTPUT)


if __name__ == "__main__":
    sys.exit(main())
