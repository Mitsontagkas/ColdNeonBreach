# Cold Neon: Breach - Zone B greybox builder (Sector 4, B0-B6 and the restricted tunnel T).
#
# Editor only. Open L_Sector4 and run it with Tools > Execute Python Script, or from the console in Cmd mode:
#   py "<project>/Tools/Greybox/build_zone_b.py"            builds everything
#   py "<project>/Tools/Greybox/build_zone_b.py" B3 T       builds only these areas
#   py "<project>/Tools/Greybox/build_zone_b.py" --clear    removes everything it built
#
# Running it again replaces only the actors it made (tag CN_Greybox), so change a number below and re-run.
# To keep an actor you edited by hand, delete its CN_Greybox tag.
#
# Local axes: X = east, Y = south, Z = 0 at the street, origin at the north-west corner of the district. All in cm.
# Dimensions come from the Zone B blueprint, sections 3 and 4.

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

TARGET_LEVEL = "L_S4_ZoneB"

# World position of the local origin. It puts the service vent V exactly on the C0 mouth (world -1595, 150, -800).
ORIGIN = (-11095.0, -5750.0, -800.0)

CLOSE_ZONE_A = False  # True puts a plate at the top of the entry stairs, to test Zone B without Zone A
CLOSE_TUNNEL = True  # plate on the T entrance, until the scanner door exists. Set to False to walk the tunnel

# Build order. A wall shared by two spaces belongs to the first area listed here.
AREAS = ["B0", "B1", "B2", "B3", "B4", "B5", "B6", "T"]

# --- GEOMETRY (no Unreal calls, so it can be checked outside the Editor) ----------------------------------------
# Every solid below is (area, name, x0, x1, y0, y1, z0, z1).

GROUND = [
    ("B0", "Ground_Street", 0, 10000, 0, 1400, -WALL, 0),
    ("B2", "Ground_BlindSpot", 0, 5600, 1400, 6220, -WALL, 0),
    ("B3", "Ground_Artery", 5600, 6800, 1400, 6220, -WALL, 0),
    ("B4", "Ground_East", 6800, 10000, 1400, 4620, -WALL, 0),
    ("B5", "Ground_Hub", 6800, 10000, 4620, 6220, -WALL, 0),
]

# Closed buildings. The streets are the space between them.
BUILDINGS = [
    ("B0", "Facade_N", 0, 10000, 0, 200, 0, 1000),
    ("B0", "Outer_W", 0, 200, 200, 6220, 0, 1000),
    ("B0", "Outer_E", 9800, 10000, 200, 6220, 0, 1000),
    ("B1", "Gate_W", 200, 2400, 1400, 1600, 0, 800),
    ("B1", "Gate_E", 3000, 5000, 1400, 1600, 0, 800),
    ("B2", "Block_1", 1000, 2400, 1600, 2800, 0, 800),
    ("B2", "Block_2", 3000, 4600, 1600, 2400, 0, 1000),
    ("B2", "Block_3", 3000, 4000, 2800, 3600, 0, 700),
    ("B2", "Block_South", 200, 5600, 5000, 6220, 0, 800),
    ("B3", "Artery_W1", 5000, 5600, 1400, 2400, 0, 900),
    ("B3", "Artery_W2", 5000, 5600, 2800, 4200, 0, 900),
    ("B3", "Artery_W3", 5000, 5600, 4600, 5000, 0, 900),
    ("B3", "Artery_End", 5600, 6800, 5600, 6220, 0, 900),
    ("B4", "Block_NE", 6800, 9800, 1400, 3200, 0, 1000),
    ("B4", "Block_SE", 6800, 9600, 3400, 4200, 0, 900),
    ("B5", "Hub_Back", 6800, 9800, 6040, 6220, 0, 800),
]

# Closed interiors: the empty space inside. Walls grow outwards from it, and it is also cut out of the buildings.
ROOMS = [
    ("B0", "Entry", -1386, 0, 500, 800, 0, 1100),
    ("B5", "Hub", 7200, 9800, 4620, 6020, 0, 800),
    ("T", "Stairs", 2375, 2525, 5000, 5693, -400, 220),
    ("T", "Tunnel", 2375, 6800, 5693, 5843, -400, -180),
    ("T", "ShaftLow", 6820, 6990, 4957, 6020, -400, 0),
    ("T", "Shaft", 6820, 7180, 4620, 6020, 0, 800),
]

# Openings cut through walls and floors: (name, x0, x1, y0, y1, z0, z1).
OPENINGS = [
    ("Entry to street", 0, 200, 500, 800, 0, 350),
    ("Entry from Zone A", -1406, -1386, 500, 800, 800, 1050),
    ("Bulkhead K", 8000, 8200, 4600, 4620, 0, 250),
    ("T mouth", 2375, 2525, 4980, 5000, 0, 220),
    ("Tunnel to shaft", 6800, 6820, 5693, 5843, -400, -180),
    ("Shaft to rafters", 7180, 7200, 5700, 5850, 400, 620),
    # 190, not 150: the walls of C0 reach up to this floor, and their rim stays visible as the frame of the vent.
    ("Service vent V", 9405, 9595, 5805, 5995, -WALL, 0),
]

RACKS_X = (7600, 8000, 8400, 8800, 9200)


def shells():
    s = Shells(AREAS, ROOMS, OPENINGS)
    for area, name, *solid in GROUND:
        s.add(area, name, "floor", tuple(solid))
    for area, name, *solid in BUILDINGS:
        s.add(area, name, "wall", tuple(solid))
    s.add_rooms()
    return s.pieces


def cylinder(area, name, x, y, z0, z1, radius, kind="prop"):
    return Piece(area, name, (x, y, (z0 + z1) / 2.0), (radius * 2.0, radius * 2.0, z1 - z0), kind=kind, mesh="cylinder")


def props():
    out = []

    # B0: stairs down from Zone A, and door steps to hide behind along the street.
    out.append(ramp("B0", "Entry_Stairs", (200, 650, 0), (-1186, 650, 800), 300))
    out.append(box("B0", "Entry_Landing", -1386, -1186, 500, 800, 800 - WALL, 800, "floor"))
    if CLOSE_ZONE_A:
        out.append(box("B0", "Entry_TempDoor", -1406, -1386, 500, 800, 800, 1050, "accent"))
    for i, (x, y) in enumerate(((900, 200), (1900, 200), (4000, 200), (5000, 1280), (7000, 200), (8500, 1280))):
        out.append(box("B0", "Stoop_%d" % (i + 1), x, x + 200, y, y + 120, 0, 110))

    # B1: Compliance-C holo above the 6 m gate.
    out.append(box("B1", "Holo_ComplianceC", 2500, 2900, 1490, 1510, 500, 700, "accent"))

    # B2: filtration plant ruin, sensor array M, dead masts that mark the edge of the blind spot.
    for i, wall in enumerate(((800, 1300, 3400, 3420), (1600, 2200, 3400, 3420), (800, 820, 3420, 4400),
                              (2180, 2200, 3420, 3700), (2180, 2200, 4000, 4400), (1200, 2180, 4380, 4400))):
        out.append(box("B2", "Plant_Wall_%d" % (i + 1), *wall, 0, 300))
    for i, (x, y) in enumerate(((1150, 3750), (1700, 3700), (1500, 4150))):
        out.append(cylinder("B2", "Plant_Tank_%d" % (i + 1), x, y, 0, 350, 130))
    out.append(box("B2", "SensorArray_M", 2600, 2800, 3060, 3100, 0, 200, "accent"))
    for i, (x, y) in enumerate(((2420, 1650), (2980, 1650), (4970, 2350), (4970, 2850), (4970, 4150), (4970, 4650))):
        out.append(cylinder("B2", "Mast_%d" % (i + 1), x, y, 0, 500, 10, "accent"))

    # B5: racks, rafters along the west and north walls, step down from them, ceiling fans.
    for i, x in enumerate(RACKS_X):
        out.append(box("B5", "Rack_%d" % (i + 1), x, x + 100, 5000, 5700, 0, 250))
    out.append(box("B5", "Rafters_W", 7200, 7320, 4740, 5850, 400 - WALL, 400, "floor"))
    out.append(box("B5", "Rafters_N", 7200, 9600, 4620, 4740, 400 - WALL, 400, "floor"))
    out.append(box("B5", "Rafters_Step", 9600, 9800, 4620, 4820, 0, 200))
    for i, x in enumerate((7850, 8650, 9450)):
        out.append(cylinder("B5", "Fan_%d" % (i + 1), x, 4950, 760, 780, 150, "accent"))

    # T: stairs down, then two flights from -4 m to the rafters at +4 m (no ladder system yet).
    if CLOSE_TUNNEL:
        out.append(box("T", "TempDoor", 2375, 2525, 4980, 5000, 0, 220, "accent"))
    out.append(ramp("T", "Stairs_Down", (2450, 5693, -400), (2450, 5000, 0), 150))
    out.append(ramp("T", "Shaft_Flight1", (6905, 5650, -400), (6905, 4957, 0), 170))
    out.append(ramp("T", "Shaft_Flight2", (7095, 4957, 0), (7095, 5650, 400), 170))
    out.append(box("T", "Shaft_Spine", 6990, 7010, 4957, 6020, 0, 800, "wall"))
    out.append(box("T", "Shaft_Landing", 7010, 7180, 5650, 6020, 400 - WALL, 400, "floor"))
    return out


def all_pieces():
    return shells() + props()


# (area, text, x, y, z of the floor, facing): facing = direction the player comes from.
MARKERS = [
    ("B0", "B-CP0", 350, 650, 0, "W"),
    ("B0", "T-AB-2", 0, 650, 115, "W"),
    ("B0", "Drone D2 start", 3800, 800, 0, "W"),
    ("B0", "Drone D2 end", 9300, 800, 0, "W"),
    ("B1", "Face sweep", 2700, 1300, 0, "N"),
    ("B1", "Enforcer E1", 3300, 1000, 0, "W"),
    ("B1", "CAM-B1", 3050, 1380, 450, "N"),
    ("B2", "B-CP1", 2700, 2950, 0, "N"),
    ("B2", "RN-B relay (M)", 2700, 3050, 200, "N"),
    ("B2", "BP_EMPPickup", 1250, 3000, 0, "E"),
    ("B2", "Stun ammo", 4500, 2650, 0, "W"),
    ("B2", "Hide dumpster 1", 450, 3050, 0, "E"),
    ("B2", "Hide dumpster 2", 4250, 4050, 0, "N"),
    ("B2", "B-L1 work order", 4050, 2430, 0, "S"),
    ("B2", "B-L2 dead-drop", 780, 4350, 0, "W"),
    ("B2", "Scanner T", 2600, 4970, 0, "N"),
    ("B3", "Drone D1 start", 6200, 1600, 0, "W"),
    ("B3", "Drone D1 end", 6200, 5500, 0, "W"),
    ("B3", "JB-B", 5630, 4800, 0, "E"),
    ("B4", "Enforcer E2 start", 7000, 4400, 0, "N"),
    ("B4", "Enforcer E2 end", 9300, 4400, 0, "N"),
    ("B4", "CAM-B2", 9250, 4230, 350, "S"),
    ("B4", "B-L3 Thought-Trace", 7850, 4550, 0, "N"),
    ("B4", "Bulkhead terminal K", 8300, 4570, 0, "N"),
    ("B4", "BP_BlastDoor K", 8100, 4590, 0, "N"),
    ("B5", "B-CP2 + T-BC-1", 8100, 4850, 0, "N"),
    ("B5", "Terminal P + B-L4", 9050, 5350, 0, "N"),
    ("B5", "CAM-B3", 9720, 4830, 600, "S"),
    ("B5", "Hide cable cabinet", 8250, 5900, 0, "N"),
    ("B6", "Service vent V to C0", 9500, 5780, 0, "N"),
    ("T", "Rafters exit", 7260, 5775, 400, "W"),
]

# Temporary lights: (area, x, y, z, radius, candelas, (r, g, b)). Colours follow section 5 of the blueprint. The
# fissure (B4) has none on purpose.
COLD, SODIUM, MAGENTA = (0.75, 0.85, 1.0), (1.0, 0.75, 0.35), (1.0, 0.25, 0.75)
LIGHTS = [
    ("B0", -700, 650, 1000, 1500, 15, COLD),
    ("B0", 1300, 800, 700, 2500, 60, COLD),
    ("B0", 5200, 800, 700, 2500, 60, COLD),
    ("B0", 8200, 800, 700, 2500, 60, COLD),
    ("B1", 2700, 1350, 600, 1500, 30, MAGENTA),
    ("B2", 2700, 2300, 500, 1800, 25, SODIUM),
    ("B2", 600, 2600, 500, 1800, 25, SODIUM),
    ("B2", 1500, 3200, 500, 1800, 25, SODIUM),
    ("B2", 2700, 4400, 500, 1800, 25, SODIUM),
    ("B2", 4500, 3200, 500, 1800, 25, SODIUM),
    ("B2", 4300, 4600, 500, 1800, 25, SODIUM),
    ("B3", 6200, 2000, 700, 2200, 40, COLD),
    ("B3", 6200, 4800, 700, 2200, 40, COLD),
    ("B4", 8100, 4400, 400, 1500, 20, COLD),
    ("B5", 7900, 5400, 700, 1800, 30, (0.45, 1.0, 0.70)),
    ("B5", 9050, 5400, 700, 1800, 30, (0.45, 1.0, 0.70)),
    ("T", 2450, 5400, 150, 900, 4, SODIUM),
    ("T", 4000, 5768, -200, 1200, 4, SODIUM),
    ("T", 5600, 5768, -200, 1200, 4, SODIUM),
    ("T", 6905, 5300, 500, 1400, 10, COLD),
    ("T", 7095, 5300, 700, 1200, 10, COLD),
]

ZONE = Zone("Zone B", TARGET_LEVEL, ORIGIN, AREAS, all_pieces, MARKERS, LIGHTS)

if __name__ == "__main__":
    greybox_common.main(ZONE, sys.argv[1:])
