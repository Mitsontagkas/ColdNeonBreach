# Cold Neon: Breach - Zone A greybox builder (Sector 4, A0-A6).
#
# Editor only. Open L_Sector4 and run it with Tools > Execute Python Script, or from the console in Cmd mode:
#   py "<project>/Tools/Greybox/build_zone_a.py"            builds everything
#   py "<project>/Tools/Greybox/build_zone_a.py" A3 A4      builds only these areas
#   py "<project>/Tools/Greybox/build_zone_a.py" --clear    removes everything it built
#
# Running it again replaces only the actors it made (tag CN_Greybox), so change a number below and re-run.
# To keep an actor you edited by hand, delete its CN_Greybox tag.
#
# Local axes: X = east, Y = south, Z = 0 at the platform and the concourse, -300 at the service level. All in cm.
# Dimensions come from the Zone A blueprint, sections 3 and 4, mirrored east-west so the exit meets the stairs of B0.

import importlib
import os
import sys

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:  # pasted into the Python console instead of run as a file
    import unreal
    HERE = os.path.join(os.path.realpath(unreal.Paths.project_dir()), "Tools", "Greybox")
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import greybox_common

importlib.reload(greybox_common)  # the Editor keeps modules loaded between runs
from greybox_common import WALL, Piece, Shells, Zone, box, ramp

# --- SETTINGS -------------------------------------------------------------------------------------------------

TARGET_LEVEL = "L_S4_ZoneA"

# World position of the local origin. It puts the exit drop exactly on the top landing of the B0 stairs
# (opening at world -12501, -5250 to -4950, 0).
ORIGIN = (-21841.0, -10700.0, 600.0)

# Build order. A wall shared by two spaces belongs to the first area listed here.
AREAS = ["A3", "A1", "A0", "A2", "A4", "A5", "A6"]

SERVICE_Z = -300  # floor of the tunnel and the Shadowed Sector
GATES_X = (5600, 6200, 6800, 7400)
CONDUITS_X = (3600, 4400, 5200, 6000, 6800, 7600)

# --- GEOMETRY (no Unreal calls, so it can be checked outside the Editor) ----------------------------------------
# Every solid below is (area, name, x0, x1, y0, y1, z0, z1).

SOLIDS = [
    # Between platform and concourse, 2 m thick. The gates are cut through it.
    ("A2", "Checkpoint_Ground", "floor", 1800, 9000, 1600, 1800, -WALL, 0),
    ("A2", "Checkpoint_Block", "wall", 1800, 9000, 1600, 1800, 0, 500),
]

ROOMS = [
    ("A0", "Tube", 6800, 8600, 280, 580, 0, 240),
    ("A1", "Platform", 200, 9000, 600, 1600, 0, 500),
    ("A3", "Concourse", 1800, 9000, 1800, 4000, 0, 1200),
    ("A4", "Ramp", 2400, 3400, 4020, 4220, SERVICE_Z, 240),
    ("A4", "Tunnel", 2400, 8200, 4240, 4840, SERVICE_Z, 50),
    ("A5", "Crawl", 8000, 8150, 4860, 5000, SERVICE_Z, SERVICE_Z + 150),
    ("A6", "Shadowed", 6200, 9000, 5020, 5820, SERVICE_Z, SERVICE_Z + 240),
    ("A6", "Drop", 9020, 9320, 5450, 5750, -600, SERVICE_Z + 240),
]

# Openings cut through walls and floors: (name, x0, x1, y0, y1, z0, z1).
OPENINGS = [("Gate %d" % (i + 1), x - 100, x + 100, 1600, 1800, 0, 250) for i, x in enumerate(GATES_X)] + [
    ("Tube door", 7620, 7780, 580, 600, 0, 220),
    ("Turnstile", 3250, 3350, 4000, 4020, 0, 220),
    ("Ramp to tunnel", 2400, 2600, 4220, 4240, SERVICE_Z, SERVICE_Z + 220),
    ("Crawl mouth", 8000, 8150, 4840, 4860, SERVICE_Z, SERVICE_Z + 150),
    ("Crawl exit", 8000, 8150, 5000, 5020, SERVICE_Z, SERVICE_Z + 150),
    ("Exit v", 9000, 9020, 5500, 5700, SERVICE_Z, SERVICE_Z + 220),
    ("Zone B landing", 9320, 9340, 5450, 5750, -600, -350),
]


def shells():
    s = Shells(AREAS, ROOMS, OPENINGS)
    for area, name, kind, *solid in SOLIDS:
        s.add(area, name, kind, tuple(solid))
    s.add_rooms()
    return s.pieces


def cylinder(area, name, x, y, z0, z1, radius, kind="prop"):
    return Piece(area, name, (x, y, (z0 + z1) / 2.0), (radius * 2.0, radius * 2.0, z1 - z0), kind=kind, mesh="cylinder")


def props():
    out = []

    # A0: benches. The player sits on the north one, facing the two citizens and the door.
    out.append(box("A0", "Bench_N", 6900, 8500, 280, 340, 0, 45))
    out.append(box("A0", "Bench_S1", 6900, 7600, 520, 580, 0, 45))
    out.append(box("A0", "Bench_S2", 7800, 8500, 520, 580, 0, 45))

    # A3: holo of the High Chancellor, the closed Archive door, quota screens. No cover, on purpose.
    out.append(cylinder("A3", "Holo_Base", 5600, 2600, 0, 60, 200))
    out.append(box("A3", "Holo_Chancellor", 5590, 5610, 2450, 2750, 100, 900, "accent"))
    out.append(box("A3", "Archive_Door", 1800, 1810, 2600, 3100, 0, 400, "accent"))
    out.append(box("A3", "Screen_1", 8990, 9000, 2100, 2400, 200, 400, "accent"))
    out.append(box("A3", "Screen_2", 8990, 9000, 2900, 3200, 200, 400, "accent"))
    out.append(box("A3", "Screen_3", 4650, 4950, 1800, 1810, 200, 400, "accent"))
    out.append(box("A3", "Screen_4", 6650, 6950, 3990, 4000, 200, 400, "accent"))

    # A4: maintenance turnstile, 1 m wide and 2 m deep.
    out.append(box("A4", "Turnstile_W", 3000, 3250, 3800, 4000, 0, 300, "accent"))
    out.append(box("A4", "Turnstile_E", 3350, 3600, 3800, 4000, 0, 300, "accent"))

    # A4: from the turnstile down to the service level, then pipes and power conduits along the north wall.
    out.append(box("A4", "Ramp_Landing", 3200, 3400, 4020, 4220, SERVICE_Z, 0, "floor"))
    out.append(ramp("A4", "Ramp", (2620, 4120, SERVICE_Z), (3200, 4120, 0), 200))
    for i, x in enumerate(CONDUITS_X):
        out.append(box("A4", "Conduit_%d" % (i + 1), x - 60, x + 60, 4240, 4300, SERVICE_Z, SERVICE_Z + 200, "accent"))
    edges = [2600] + [v for x in CONDUITS_X for v in (x - 60, x + 60)] + [8200]
    for i in range(0, len(edges), 2):
        for h in (110, 170):
            out.append(box("A4", "Pipe%d_%d" % (h, i // 2 + 1), edges[i], edges[i + 1], 4240, 4260,
                           SERVICE_Z + h, SERVICE_Z + h + 20))

    # A6: the heat exchanger that hides Whisper from the crawlspace.
    out.append(box("A6", "HeatExchanger", 7250, 7450, 5020, 5250, SERVICE_Z, SERVICE_Z + 180))
    return out


def all_pieces():
    return shells() + props()


# (area, text, x, y, z of the floor, facing): facing = direction the player comes from.
MARKERS = [
    ("A0", "Player seat", 7700, 390, 0, "S"),
    ("A1", "A-CP0", 7700, 800, 0, "N"),
    ("A1", "A-L1 ID card", 7400, 700, 0, "S"),
    ("A2", "Scanner S1", 5600, 1560, 0, "N"),
    ("A2", "Scanner S2", 6200, 1560, 0, "N"),
    ("A2", "Scanner S3", 6800, 1560, 0, "N"),
    ("A2", "Scanner S4", 7400, 1560, 0, "N"),
    ("A3", "A-CP1", 6500, 2000, 0, "N"),
    ("A3", "Enforcer E1", 4200, 2000, 0, "S"),
    ("A3", "Enforcer E2", 4200, 3400, 0, "N"),
    ("A3", "Enforcer E3 start", 7600, 3200, 0, "W"),
    ("A3", "Enforcer E3 end", 3400, 3200, 0, "E"),
    ("A3", "A-L2 quota screen", 6800, 3950, 0, "N"),
    ("A3", "Archive (closed)", 1860, 2850, 0, "E"),
    ("A4", "Turnstile T, laser lattice", 3300, 3760, 0, "N"),
    ("A4", "A-CP2, Sync-Cycle countdown", 2510, 4130, SERVICE_Z, "E"),
    ("A4", "A-L3 Thought-Trace", 5600, 4400, SERVICE_Z, "W"),
    ("A5", "EMP dampener (e)", 7600, 4340, SERVICE_Z, "S"),
    ("A5", "Unit-93 (scripted)", 7950, 4540, SERVICE_Z, "W"),
    ("A5", "Crawlspace o", 8075, 4800, SERVICE_Z, "N"),
    ("A6", "Whisper", 7150, 5150, SERVICE_Z, "S"),
    ("A6", "A-L4 Sync notes", 6500, 5400, SERVICE_Z, "E"),
    ("A6", "T-AB-1", 8075, 5150, SERVICE_Z, "N"),
    ("A6", "Stair sensor, door v", 8960, 5600, SERVICE_Z, "W"),
]

# Temporary lights: (area, x, y, z, radius, candelas, (r, g, b)). Colours follow section 5 of the blueprint.
# The service level goes dark in the blackout (tag "Grid"). Only the LEDs of the power conduits stay on.
COLD, VIOLET, GOLD, RED, BLUE = ((0.8, 0.9, 1.0), (0.6, 0.25, 1.0), (1.0, 0.8, 0.4), (1.0, 0.1, 0.08), (0.3, 0.5, 1.0))
LIGHTS = [
    ("A0", 7700, 430, 210, 1000, 6, COLD),
    ("A1", 1500, 1100, 450, 2200, 40, COLD),
    ("A1", 4000, 1100, 450, 2200, 40, COLD),
    ("A1", 6500, 1100, 450, 2200, 40, COLD),
    ("A1", 8300, 1100, 450, 2200, 40, COLD),
    ("A2", 5900, 1540, 300, 900, 10, VIOLET),
    ("A2", 7100, 1540, 300, 900, 10, VIOLET),
    ("A3", 2700, 2900, 1050, 2600, 70, COLD),
    ("A3", 4300, 2900, 1050, 2600, 70, COLD),
    ("A3", 5800, 2600, 700, 2600, 60, GOLD),
    ("A3", 7700, 2900, 1050, 2600, 70, COLD),
    ("A4", 3300, 3780, 330, 700, 6, RED),
    ("A4", 2800, 4120, 180, 900, 6, COLD, "Grid"),
    ("A4", 3200, 4540, 0, 1300, 10, COLD, "Grid"),
    ("A4", 4800, 4540, 0, 1300, 10, COLD, "Grid"),
    ("A4", 6400, 4540, 0, 1300, 10, COLD, "Grid"),
    ("A5", 7800, 4540, 0, 1300, 10, BLUE, "Grid"),
    ("A6", 7800, 5600, -90, 1200, 3, BLUE),
    ("A6", 9170, 5600, -120, 1000, 6, COLD),
] + [("A4", x, 4310, SERVICE_Z + 150, 200, 0.15, BLUE) for x in CONDUITS_X]

ZONE = Zone("Zone A", TARGET_LEVEL, ORIGIN, AREAS, all_pieces, MARKERS, LIGHTS)

if __name__ == "__main__":
    greybox_common.main(ZONE, sys.argv[1:])
