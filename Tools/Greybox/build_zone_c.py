# Cold Neon: Breach - Zone C greybox builder (Sector 4, C0-C7).
#
# Editor only. Open L_Sector4 and run it with Tools > Execute Python Script, or from the console in Cmd mode:
#   py "<project>/Tools/Greybox/build_zone_c.py"            builds everything
#   py "<project>/Tools/Greybox/build_zone_c.py" C4 C3      builds only these areas
#   py "<project>/Tools/Greybox/build_zone_c.py" --clear    removes everything it built
#
# Running it again replaces only the actors it made (tag CN_Greybox), so change a number below and re-run.
# To keep an actor you edited by hand, delete its CN_Greybox tag.
#
# Local axes: X = east, Y = south, Z = 0 at the C3/C4 floor, origin at the north-west corner of C3. All in cm.
# Dimensions come from the Zone C blueprint, sections 3 and 4.

import math
import sys

# --- SETTINGS -------------------------------------------------------------------------------------------------

TARGET_LEVEL = "L_S4_ZoneC"

# World position of the local origin. Z = -2700 puts the top of the C0 drop on the Zone B floor (-800).
ORIGIN = (0.0, 0.0, -2700.0)

WALL = 20.0          # wall, floor and ceiling thickness (Lumen wants at least 10)
DUCT = 150.0         # duct width and height. Blueprint: 90, once crawl exists
SHOW_MARKERS = True  # TextRender labels where Blueprints, logs and cameras go
ADD_LIGHTS = True    # one temporary light per room, so the closed rooms are readable in PIE

CUBE = "/Engine/BasicShapes/Cube"
CYLINDER = "/Engine/BasicShapes/Cylinder"
MATERIAL_DIR = "/Game/LevelPrototyping/Materials/"
MATERIALS = {
    "floor": "MI_PrototypeGrid_Gray",
    "wall": "MI_PrototypeGrid_Gray_02",
    "ceiling": "MI_PrototypeGrid_Gray_02",
    "prop": "MI_PrototypeGrid_TopDark",
    "accent": "MI_DefaultColorway",
}

# Build order. A wall shared by two rooms belongs to the first area listed here.
AREAS = ["C4", "C3", "C2", "C1", "C0", "CP2", "C5", "C6", "C7"]

# --- ROOMS ----------------------------------------------------------------------------------------------------
# (area, name, x0, x1, y0, y1, z0, z1): the empty space inside. Walls grow outwards from it.

DUCT_Y0 = 150.0 - DUCT / 2          # C0-C1 duct, centred on Y 150
DUCT_Y1 = 150.0 + DUCT / 2
CRAWL_X0 = 8185.0 - DUCT / 2        # C6 crawl, centred on X 8185
CRAWL_X1 = 8185.0 + DUCT / 2
C4_X, C4_Y = 2420.0, 550.0          # north-west corner of the C4 interior
CORE_X, CORE_Y, CORE_R = 8185.0, 4845.0, 1000.0
CORE_SIDES = 24

ROOMS = [
    ("C4", "Corridor", 2420, 6420, 550, 1950, 0, 600),
    ("C3", "Manifold", 0, 2400, 0, 1800, 0, 1200),
    ("C3", "ShortcutA", 2420, 3320, 0, 200, 400, 650),
    ("C3", "ShortcutB", 3140, 3320, 200, 530, 350, 650),
    ("C2", "Chimney", -320, -20, 0, 300, 400, 1600 + 250),
    ("C2", "NicheL3", -440, -320, 75, 225, 700, 900),
    ("C1", "HatchRoom", -620, -340, 10, 290, 1600, 1850),
    ("C1", "Duct", -1520, -620, DUCT_Y0, DUCT_Y1, 1600, 1600 + DUCT),
    ("C0", "Drop", -1520 - DUCT, -1520, DUCT_Y0, DUCT_Y1, 1600, 1900),
    ("CP2", "Airlock", 6440, 7040, 1050, 1450, 0, 300),
    ("C5", "Junction", 7060, 8260, 1100, 1400, 0, 300),
    ("C5", "NicheL6", 7660, 7860, 880, 1080, 0, 300),
    ("C6", "Drop", CRAWL_X0, CRAWL_X1, 1250 - DUCT / 2, 1250 + DUCT / 2, -300, -20),
    ("C6", "Crawl", CRAWL_X0, CRAWL_X1, 1250 + DUCT / 2, 3525, -300, -300 + DUCT),
    ("C6", "Overhead", 7985, 8385, 2125, 2925, -280 + DUCT, 120 + DUCT),
    ("C6", "Checkpoint3", 8035, 8335, 3525, 3825, -300, -50),
    ("C7", "EscapeVent", 6565, 7165, 4845 - DUCT / 2, 4845 + DUCT / 2, -300, -300 + DUCT),
]

# Openings cut through walls and floors: (name, x0, x1, y0, y1, z0, z1).
OPENINGS = [
    ("C0 mouth from Zone B", -1520 - DUCT, -1520, DUCT_Y0, DUCT_Y1, 1900, 1920),
    ("C1 hatch to chimney", -340, -320, DUCT_Y0, DUCT_Y1, 1600, 1600 + DUCT),
    ("C2 to gantry", -20, 0, 20, 180, 400, 650),
    ("C3 chained door D", 2400, 2420, 20, 180, 400, 620),
    ("Shortcut to catwalk", 3140, 3320, 530, 550, 350, 580),
    ("C3 to C4", 2400, 2420, 1050, 1450, 0, 400),
    ("C4 bulkhead", 6420, 6440, 1050, 1450, 0, 400),
    ("CP2 to C5", 7040, 7060, 1175, 1325, 0, 220),
    ("C5 to niche L6", 7660, 7860, 1080, 1100, 0, 220),
    ("C5 floor hatch", CRAWL_X0, CRAWL_X1, 1250 - DUCT / 2, 1250 + DUCT / 2, -20, 0),
    ("C6 grating", CRAWL_X0, CRAWL_X1, 2325, 2725, -300 + DUCT, -280 + DUCT),
    ("CP3 to Core", CRAWL_X0, CRAWL_X1, 3825, 3845, -300, -80),
    ("Core to escape vent", 7165, 7185, 4845 - DUCT / 2, 4845 + DUCT / 2, -300, -300 + DUCT),
]

# --- GEOMETRY (no Unreal calls, so it can be checked outside the Editor) ----------------------------------------


class Piece:
    """One mesh: centre, size and rotation (pitch, yaw) in local cm."""

    def __init__(self, area, name, center, size, pitch=0.0, yaw=0.0, kind="prop", mesh="cube"):
        self.area = area
        self.name = name
        self.center = center
        self.size = size
        self.pitch = pitch
        self.yaw = yaw
        self.kind = kind
        self.mesh = mesh


def box(area, name, x0, x1, y0, y1, z0, z1, kind="prop"):
    return Piece(area, name, ((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0),
                 (x1 - x0, y1 - y0, z1 - z0), kind=kind)


def subtract(solid, hole):
    """Splits an axis-aligned box (x0, x1, y0, y1, z0, z1) into the parts outside the hole."""
    s = list(solid)
    if any(hole[a] >= s[a + 1] or hole[a + 1] <= s[a] for a in (0, 2, 4)):
        return [tuple(s)]
    parts = []
    for a in (0, 2, 4):
        if hole[a] > s[a]:
            low = list(s)
            low[a + 1] = hole[a]
            parts.append(tuple(low))
            s[a] = hole[a]
        if hole[a + 1] < s[a + 1]:
            high = list(s)
            high[a] = hole[a + 1]
            parts.append(tuple(high))
            s[a + 1] = hole[a + 1]
    return parts


def subtract_all(solids, holes):
    for hole in holes:
        solids = [part for solid in solids for part in subtract(solid, hole)]
    return solids


def room_shells():
    """Floor, ceiling and walls of every room, minus the rooms, the openings and what is already built."""
    holes = [r[2:] for r in ROOMS] + [o[1:] for o in OPENINGS]
    built = []
    pieces = []

    def add_shell(area, name, sides):
        for side, kind, solid in sides:
            parts = subtract_all([solid], holes + built)
            for i, part in enumerate(parts):
                label = "%s_%s" % (name, side) if len(parts) == 1 else "%s_%s_%d" % (name, side, i + 1)
                pieces.append(box(area, label, *part, kind=kind))
            built.extend(parts)

    for area, name, x0, x1, y0, y1, z0, z1 in sorted(ROOMS, key=lambda r: AREAS.index(r[0])):
        t = WALL
        add_shell(area, name, [
            ("Floor", "floor", (x0 - t, x1 + t, y0 - t, y1 + t, z0 - t, z0)),
            ("Ceiling", "ceiling", (x0 - t, x1 + t, y0 - t, y1 + t, z1, z1 + t)),
            ("WallN", "wall", (x0 - t, x1 + t, y0 - t, y0, z0, z1)),
            ("WallS", "wall", (x0 - t, x1 + t, y1, y1 + t, z0, z1)),
            ("WallW", "wall", (x0 - t, x0, y0, y1, z0, z1)),
            ("WallE", "wall", (x1, x1 + t, y0, y1, z0, z1)),
        ])

    # C7 Core: floor and ceiling plates, and a ring of flat wall segments. The north segment (door) and the west
    # one (escape vent) are axis aligned, so they go through the same cuts as the rooms.
    r, t, z0, z1 = CORE_R, WALL, -300.0, 1200.0
    x0, x1, y0, y1 = CORE_X - r - t, CORE_X + r + t, CORE_Y - r, CORE_Y + r + t
    half = (r + t) * math.tan(math.pi / CORE_SIDES)
    add_shell("C7", "Core", [
        ("Floor", "floor", (x0, x1, y0, y1, z0 - t, z0)),
        ("Ceiling", "ceiling", (x0, x1, y0, y1, z1, z1 + t)),
        ("WallN", "wall", (CORE_X - half, CORE_X + half, CORE_Y - r - t, CORE_Y - r, z0, z1)),
        ("WallW_Vent", "wall", (x0, x0 + t, CORE_Y - half, CORE_Y + half, z0, z1)),
    ])
    for i in range(CORE_SIDES):
        angle = 360.0 / CORE_SIDES * i          # 0 = east, 90 = south
        if angle in (180.0, 270.0):
            continue
        a = math.radians(angle)
        center = (CORE_X + math.cos(a) * (r + t / 2), CORE_Y + math.sin(a) * (r + t / 2), (z0 + z1) / 2)
        weak = angle == 0.0
        pieces.append(Piece("C7", "Core_WallE_Weak" if weak else "Core_Wall_%03d" % angle, center,
                            (t, 2 * half, z1 - z0), yaw=angle, kind="accent" if weak else "wall"))
    return pieces


def ramp(area, name, low, high, width):
    """Walkable slab whose top surface goes from low to high (points on its centre line). Runs along X or Y."""
    dx, dy, dz = (high[i] - low[i] for i in range(3))
    run = math.hypot(dx, dy)
    pitch, yaw = math.atan2(dz, run), math.atan2(dy, dx)
    down = WALL / 2.0
    center = ((low[0] + high[0]) / 2 + math.sin(pitch) * math.cos(yaw) * down,
              (low[1] + high[1]) / 2 + math.sin(pitch) * math.sin(yaw) * down,
              (low[2] + high[2]) / 2 - math.cos(pitch) * down)
    return Piece(area, name, center, (math.hypot(run, dz), width, WALL),
                 pitch=math.degrees(pitch), yaw=math.degrees(yaw), kind="floor")


def rail(area, name, x0, x1, y, floor_z):
    """Two bars, 50 and 100 cm high: blocks the player, not the view."""
    return [box(area, "%s_Rail%d" % (name, h), x0, x1, y - 2.5, y + 2.5, floor_z + h - 5, floor_z + h)
            for h in (50, 100)]


def props():
    out = []

    # C2: three ledges on alternating sides, so the 12 m descent is four 3 m drops (no ladder system yet).
    for i, (x0, x1, z) in enumerate(((-320, -170, 1300), (-170, -20, 1000), (-320, -170, 700))):
        out.append(box("C2", "Ledge_%d" % (i + 1), x0, x1, 0, 300, z - WALL, z, "floor"))

    # C3: gantry, stairs down to the floor, control desk (L2), coolant line C-3, fan.
    out.append(box("C3", "Gantry", 0, 2400, 0, 200, 400 - WALL, 400, "floor"))
    out.append(ramp("C3", "Stairs", (2300, 900, 0), (2300, 200, 400), 200))
    out += rail("C3", "Gantry", 0, 2200, 197.5, 400)
    out.append(box("C3", "Desk_L2", 1750, 1870, 0, 50, 400, 490))
    out.append(box("C3", "Coolant_C3", 0, 2400, 1550, 1590, 220, 260, "accent"))
    out.append(Piece("C3", "Fan", (10, 800, 600), (800, 800, 20), pitch=90.0, kind="accent", mesh="cylinder"))
    out.append(ramp("C3", "Shortcut_Ramp", (3230, 530, 350), (3230, 200, 400), 180))

    # C4: racks (block sight, not sound), catwalk with stairs at both ends, L4 ledge, booth, coolant alcoves.
    x, y = C4_X, C4_Y
    for i in range(7):
        out.append(box("C4", "Rack_N%d" % (i + 1), x + 500 * (i + 1), x + 500 * (i + 1) + 100, y + 200, y + 500, 0, 250))
    for i in range(6):
        out.append(box("C4", "Rack_S%d" % (i + 1), x + 500 * (i + 1), x + 500 * (i + 1) + 100, y + 900, y + 1200, 0, 250))
    out.append(box("C4", "Catwalk", x + 720, x + 3280, y, y + 120, 350 - WALL, 350, "floor"))
    out.append(ramp("C4", "Catwalk_StairsW", (x + 120, y + 60, 0), (x + 720, y + 60, 350), 120))
    out.append(ramp("C4", "Catwalk_StairsE", (x + 3880, y + 60, 0), (x + 3280, y + 60, 350), 120))
    out.append(box("C4", "Catwalk_LedgeL4", x + 2200, x + 2400, y + 120, y + 200, 350 - WALL, 350, "accent"))
    out += rail("C4", "Catwalk_W", x + 720, x + 2200, y + 117.5, 350)
    out += rail("C4", "Catwalk_L4", x + 2200, x + 2400, y + 197.5, 350)
    out += rail("C4", "Catwalk_E", x + 2400, x + 3280, y + 117.5, 350)
    for i, (cx, cy) in enumerate(((600, 300), (2100, 300), (3100, 300), (1100, 800), (2600, 800))):
        out.append(box("C4", "Coolant_%d" % (i + 1), x + cx, x + cx + 200, y + cy, y + cy + 100, 0, 2, "accent"))
    # Booth: open to the south, window to the west (the Enforcer looks down the aisle). The west wall stops 200 cm
    # before the corridor wall: with 100 the NavMesh was cut and the Enforcer could not leave the booth.
    out.append(box("C4", "Booth_WallN", x + 3500, x + 4000, y + 900, y + 910, 0, 250))
    out.append(box("C4", "Booth_WallW_Low", x + 3500, x + 3510, y + 910, y + 1200, 0, 100))
    out.append(box("C4", "Booth_WallW_High", x + 3500, x + 3510, y + 910, y + 1200, 210, 250))
    out.append(box("C4", "Booth_Roof", x + 3500, x + 4000, y + 900, y + 1300, 250, 260))

    # The bulkhead opening is 4 m high and the airlock 3 m, so this closes the gap above the airlock ceiling.
    out.append(box("CP2", "Lintel", 6440, 6460, 1050, 1450, 300 + WALL, 400, "wall"))

    # C5: splice panel. C6: bars in the grating, so the Goliath is visible from below.
    out.append(box("C5", "SplicePanel", 8020, 8100, 1100, 1110, 90, 190, "accent"))
    for i in range(8):
        y0 = 2325 + 20 + i * 50
        out.append(box("C6", "Grating_%d" % (i + 1), CRAWL_X0, CRAWL_X1, y0, y0 + 10, -300 + DUCT, -280 + DUCT))

    # C7: pillar and extraction console.
    out.append(Piece("C7", "Pillar", (CORE_X, CORE_Y, 450), (400, 400, 1500), kind="accent", mesh="cylinder"))
    out.append(box("C7", "Console", CORE_X - 60, CORE_X + 60, CORE_Y - 530, CORE_Y - 470, -300, -200))
    return out


def all_pieces():
    return room_shells() + props()


# (area, text, x, y, z of the floor, facing): facing = direction the player comes from, W or N.
MARKERS = [
    ("C0", "C-CP1", -1595, 150, 1600, "W"),
    ("C1", "Thermal sweep 1", -1300, 150, 1600, "W"),
    ("C1", "Thermal sweep 2", -1000, 150, 1600, "W"),
    ("C1", "Thermal sweep 3", -700, 150, 1600, "W"),
    ("C1", "L1 terminal + stun ammo", -480, 40, 1600, "W"),
    ("C1", "Magnetic hatch", -345, 150, 1600, "W"),
    ("C2", "L3 audio", -400, 150, 700, "E"),
    ("C2", "BP_CN_SwingingLamp", -90, 150, 1000, "W"),
    ("C3", "CAM-C1", 1200, 100, 400, "W"),
    ("C3", "L2 text", 1810, 25, 490, "W"),
    ("C3", "RN-C3 relay", 2380, 30, 400, "W"),
    ("C3", "BP_CN_ChainedDoor (D)", 2395, 100, 400, "W"),
    ("C3", "Stun ammo", 1200, 100, 0, "W"),
    ("C3", "Hide C3", 1750, 1700, 0, "W"),
    ("C3", "Goliath reveal start", 300, 1250, 0, "W"),
    ("C3", "Goliath reveal end", 2300, 1250, 0, "W"),
    ("C4", "Goliath G1", 2670, 1250, 0, "W"),
    ("C4", "Goliath G2", 4170, 1250, 0, "W"),
    ("C4", "Goliath G3", 5670, 1250, 0, "W"),
    ("C4", "Hide N1", 2670, 700, 0, "W"),
    ("C4", "Hide N2", 4070, 700, 0, "W"),
    ("C4", "Hide N3", 5170, 700, 0, "W"),
    ("C4", "Hide S1", 3170, 1700, 0, "W"),
    ("C4", "Hide S2", 4670, 1700, 0, "W"),
    ("C4", "L5 terminal T5", 4570, 780, 0, "W"),
    ("C4", "L4 Thought-Trace", 4720, 710, 350, "W"),
    ("C4", "BP_EMPPickup", 3370, 1700, 0, "W"),
    ("C4", "JB-C4", 3270, 1930, 0, "W"),
    ("C4", "CAM-C2", 2470, 600, 480, "W"),
    ("C4", "CAM-C3", 6370, 900, 480, "W"),
    ("C4", "Enforcer E", 6070, 1600, 0, "W"),
    ("C4", "Bulkhead terminal K", 6370, 1700, 0, "W"),
    ("C4", "BP_BlastDoor", 6410, 1250, 0, "W"),
    ("CP2", "C-CP2", 6740, 1250, 0, "W"),
    ("C5", "L6 audio + JB-C5", 7760, 900, 0, "W"),
    ("C5", "Splice panel X", 8060, 1120, 190, "W"),
    ("C5", "Heartbeat pulse P", 8250, 1370, 100, "W"),
    ("C6", "C-CP3 + L7", 8185, 3675, -300, "N"),
    ("C6", "Goliath overhead (scripted)", 8185, 2200, -280 + DUCT, "N"),
    ("C7", "Extraction console", CORE_X, CORE_Y - 500, -200, "N"),
    ("C7", "L8 ledger", 8000, 5060, -300, "N"),
    ("C7", "CAM-C4", CORE_X, CORE_Y - 300, 1000, "N"),
    ("C7", "Weak wall W", CORE_X + 960, CORE_Y, -300, "N"),
    ("C7", "Escape vent V", CORE_X - 960, CORE_Y, -300, "N"),
]
FACING_YAW = {"W": 180.0, "N": -90.0, "E": 0.0}

# Temporary lights: (area, x, y, z, radius, candelas, (r, g, b)). Colours follow section 5 of the blueprint.
LIGHTS = [
    ("C1", -1200, 150, 1730, 900, 3, (0.55, 0.30, 1.0)),
    ("C1", -480, 150, 1820, 600, 3, (0.55, 0.30, 1.0)),
    ("C2", -170, 150, 620, 1500, 8, (0.75, 0.85, 0.25)),
    ("C3", 500, 900, 1000, 3000, 60, (0.95, 0.95, 1.0)),
    ("C3", 1900, 900, 1000, 3000, 60, (0.95, 0.95, 1.0)),
    ("C3", 2900, 100, 620, 900, 4, (0.95, 0.95, 1.0)),
    ("C4", 3170, 1250, 560, 1800, 15, (0.80, 0.90, 1.0)),
    ("C4", 4420, 1250, 560, 1800, 15, (0.80, 0.90, 1.0)),
    ("C4", 5670, 1250, 560, 1800, 15, (0.80, 0.90, 1.0)),
    ("C4", 6170, 1650, 235, 900, 10, (1.0, 0.90, 0.70)),
    ("CP2", 6740, 1250, 280, 900, 8, (1.0, 1.0, 1.0)),
    ("C5", 7350, 1250, 280, 1200, 15, (1.0, 1.0, 1.0)),
    ("C5", 7960, 1250, 280, 1200, 15, (1.0, 1.0, 1.0)),
    ("C6", 8185, 2525, 100 + DUCT, 900, 6, (0.80, 0.90, 1.0)),
    ("C6", 8185, 3675, -70, 600, 3, (0.35, 0.30, 1.0)),
    ("C7", 8185, 4345, 700, 2500, 60, (0.35, 0.30, 1.0)),
    ("C7", 8185, 5345, 700, 2500, 60, (0.35, 0.30, 1.0)),
]

# --- UNREAL ---------------------------------------------------------------------------------------------------

TAG = "CN_Greybox"


def build(areas, clear_only=False):
    import unreal

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if levels.is_in_play_in_editor():
        raise RuntimeError("Stop PIE first.")

    def level_name(level):
        return level.get_outer().get_name()

    previous = level_name(levels.get_current_level())
    if previous != TARGET_LEVEL:
        levels.set_current_level_by_name(TARGET_LEVEL)
    if level_name(levels.get_current_level()) != TARGET_LEVEL:
        raise RuntimeError("%s is not open. Open L_Sector4 and check that %s is loaded and unlocked in the Levels "
                           "panel." % (TARGET_LEVEL, TARGET_LEVEL))

    meshes = {"cube": unreal.load_asset(CUBE), "cylinder": unreal.load_asset(CYLINDER)}
    if not all(meshes.values()):
        raise RuntimeError("Engine basic shapes did not load.")
    materials = {}
    for kind, asset in MATERIALS.items():
        materials[kind] = unreal.load_asset(MATERIAL_DIR + asset)
        if not materials[kind]:
            unreal.log_warning("Greybox: material %s not found, using the mesh default." % asset)

    def world(p):
        return unreal.Vector(ORIGIN[0] + p[0], ORIGIN[1] + p[1], ORIGIN[2] + p[2])

    def spawn(actor_class, area, folder, label, position, pitch=0.0, yaw=0.0):
        rotation = unreal.Rotator(roll=0.0, pitch=pitch, yaw=yaw)
        actor = actors.spawn_actor_from_class(actor_class, world(position), rotation)
        if not actor:
            raise RuntimeError("Could not spawn %s." % label)
        # Set again: placing an actor in the Editor can snap it to the grid.
        actor.set_actor_location_and_rotation(world(position), rotation, False, True)
        actor.tags = [TAG, "%s_%s" % (TAG, area)]
        actor.set_actor_label("%s_%s" % (area, label))
        actor.set_folder_path("Greybox/%s/%s" % (area, folder))
        return actor

    def remove_old():
        area_tags = {"%s_%s" % (TAG, a) for a in areas}
        old = []
        for actor in actors.get_all_level_actors():
            tags = {str(t) for t in actor.tags}
            if TAG in tags and tags & area_tags and level_name(actor.get_level()) == TARGET_LEVEL:
                old.append(actor)
        if old:
            actors.destroy_actors(old)
        return len(old)

    folders = {"floor": "Floors", "wall": "Walls", "ceiling": "Ceilings", "prop": "Props", "accent": "Props"}
    pieces = [] if clear_only else [p for p in all_pieces() if p.area in areas]
    markers = [m for m in MARKERS if m[0] in areas] if SHOW_MARKERS and not clear_only else []
    lights = [l for l in LIGHTS if l[0] in areas] if ADD_LIGHTS and not clear_only else []

    try:
        with unreal.ScopedEditorTransaction("Zone C greybox"):
            removed = remove_old()
            with unreal.ScopedSlowTask(len(pieces) + len(markers) + len(lights), "Zone C greybox") as task:
                task.make_dialog(False)
                for p in pieces:
                    task.enter_progress_frame(1, p.name)
                    actor = spawn(unreal.StaticMeshActor, p.area, folders[p.kind], p.name, p.center, p.pitch, p.yaw)
                    actor.set_actor_scale3d(unreal.Vector(*(s / 100.0 for s in p.size)))
                    component = actor.static_mesh_component
                    component.set_static_mesh(meshes[p.mesh])
                    if materials[p.kind]:
                        component.set_material(0, materials[p.kind])
                for area, text, x, y, z, facing in markers:
                    task.enter_progress_frame(1, text)
                    actor = spawn(unreal.TextRenderActor, area, "Markers", "Marker " + text, (x, y, z + 60.0),
                                  yaw=FACING_YAW[facing])
                    component = actor.text_render
                    component.set_text(text)
                    component.set_world_size(24.0)
                    component.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
                    component.set_text_render_color(unreal.Color(r=255, g=200, b=0, a=255))
                for i, (area, x, y, z, radius, candelas, rgb) in enumerate(lights):
                    task.enter_progress_frame(1, "Lights")
                    actor = spawn(unreal.PointLight, area, "Lights", "TempLight_%d" % (i + 1), (x, y, z))
                    component = actor.get_component_by_class(unreal.PointLightComponent)
                    component.set_mobility(unreal.ComponentMobility.MOVABLE)
                    component.set_intensity_units(unreal.LightUnits.CANDELAS)
                    component.set_intensity(float(candelas))
                    component.set_attenuation_radius(float(radius))
                    component.set_light_color(unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
            actors.set_selected_level_actors([])
    finally:
        if previous != TARGET_LEVEL:
            levels.set_current_level_by_name(previous)

    unreal.log("Greybox %s: removed %d, built %d meshes, %d markers, %d lights in %s. Save the level to keep it."
               % (", ".join(areas), removed, len(pieces), len(markers), len(lights), TARGET_LEVEL))


def main(args):
    clear_only = "--clear" in args
    areas = [a.upper() for a in args if a != "--clear"] or list(AREAS)
    unknown = [a for a in areas if a not in AREAS]
    if unknown:
        raise ValueError("Unknown area %s. Use: %s" % (", ".join(unknown), " ".join(AREAS)))
    build(areas, clear_only)


if __name__ == "__main__":
    main(sys.argv[1:])
