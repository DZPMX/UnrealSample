"""Where the RDR2 sun stands at a given hour.

The sun moves on a great circle through the east and west points of the horizon, tilted from north by `sun_roll`
(time.xml, `sun_yaw` 0). Its place on that circle follows the sunrise and sunset settings of visualsettings.dat, in
half turns: 0.5 is the east horizon, 1.5 the west horizon, linear between the hours given. The night, from the end of
sunset to the start of the next sunrise, is not given there; it is taken as linear too. check_reference.py compares the
model with the sun of four runtime records.
"""
import math
import re
from weather_table import STUDY

TIME_FILE = STUDY / "Original/common_0.rpf/data/levels/rdr3/time.xml"
SETTINGS_FILE = STUDY / "Original/update_1.rpf/common/data/visualsettings.dat"
EAST = 0.5                                              # half turns, the angle of the east horizon in visualsettings.dat


def _tilt():
    roll, yaw = map(float, re.search(r'<suninfo sun_roll="([-\d.]+)" sun_yaw="([-\d.]+)"', TIME_FILE.read_text(encoding="utf-8-sig")).groups())
    if yaw != 0:
        raise ValueError("the model assumes sun_yaw 0: the orbit crosses the horizon due east and due west")
    return roll


def _day_keys():
    """(hour, degrees along the orbit from the east horizon) at the start and end of sunrise and of sunset."""
    text = SETTINGS_FILE.read_text(encoding="utf-8-sig")
    value = lambda name: float(re.search(rf"^misc\.{name}\s+([-\d.]+)", text, re.M).group(1))
    return [(value(f"{phase}.{edge}Hour"), (value(f"{phase}.{edge}Angle") - EAST) * 180.0)
            for phase in ("SunRise", "SunSet") for edge in ("Start", "End")]


TILT, DAY = _tilt(), _day_keys()


def angle(hour):
    """Degrees along the orbit: 0 at the east horizon, 180 at the west horizon, growing through the day."""
    keys = DAY + [(DAY[0][0] + 24, DAY[0][1] + 360)]    # the night runs on to the next sunrise
    hour = (hour - DAY[0][0]) % 24 + DAY[0][0]
    for (h0, a0), (h1, a1) in zip(keys, keys[1:]):
        if h0 <= hour <= h1:
            return a0 + (a1 - a0) * (hour - h0) / (h1 - h0)
    raise ValueError(hour)


def direction(hour):
    """Unit vector towards the sun, game axes."""
    a, tilt = math.radians(angle(hour)), math.radians(TILT)
    return math.cos(a), math.sin(a) * math.cos(tilt), math.sin(a) * math.sin(tilt)


def curve_keys():
    """(hour, degrees) keys of the same curve over 0 to 24 h, for the UE curve asset. Linear between keys."""
    keys = []
    for hour in sorted({0.0} | {h % 24 for h, _ in DAY}):
        degrees = (angle(hour) + 180.0) % 360.0 - 180.0
        while keys and degrees <= keys[-1][1]:
            degrees += 360.0
        keys.append((hour, degrees))
    return keys + [(24.0, keys[0][1] + 360.0)]          # the same moment as 0 h, one turn on
