# Cold Neon: Breach - shared part of the greybox builders (build_zone_a.py, build_zone_b.py, build_zone_c.py).
#
# Do not run this file. The zone scripts hold the numbers, this one turns them into actors.

import math

WALL = 20.0          # wall, floor and ceiling thickness (Lumen wants at least 10)
SHOW_MARKERS = True  # TextRender labels where Blueprints, logs and cameras go
ADD_LIGHTS = True    # temporary lights, so the rooms are readable in PIE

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
FACING_YAW = {"W": 180.0, "N": -90.0, "E": 0.0, "S": 90.0}
TAG = "CN_Greybox"


class Zone:
    """What a zone script hands over.

    areas:   build order. A wall shared by two rooms belongs to the first area listed.
    pieces:  function that returns every Piece of the zone.
    markers: (area, text, x, y, z of the floor, facing). Facing = direction the player comes from.
    lights:  (area, x, y, z, radius, candelas, (r, g, b)), then any extra actor tags ("Grid" = goes dark with the grid).
    """

    def __init__(self, name, level, origin, areas, pieces, markers, lights):
        self.name = name
        self.level = level
        self.origin = origin
        self.areas = areas
        self.pieces = pieces
        self.markers = markers
        self.lights = lights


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


class Shells:
    """Builds solids minus the empty spaces and minus what is already built, so no two pieces overlap."""

    def __init__(self, areas, rooms, openings):
        self.areas = areas
        self.rooms = rooms
        self.holes = [r[2:] for r in rooms] + [o[1:] for o in openings]
        self.built = []
        self.pieces = []

    def add(self, area, name, kind, solid):
        parts = subtract_all([solid], self.holes + self.built)
        for i, part in enumerate(parts):
            label = name if len(parts) == 1 else "%s_%d" % (name, i + 1)
            self.pieces.append(box(area, label, *part, kind=kind))
        self.built.extend(parts)

    def add_rooms(self):
        """Floor, ceiling and walls of every room (area, name, x0, x1, y0, y1, z0, z1)."""
        t = WALL
        for area, name, x0, x1, y0, y1, z0, z1 in sorted(self.rooms, key=lambda r: self.areas.index(r[0])):
            for side, kind, solid in (
                ("Floor", "floor", (x0 - t, x1 + t, y0 - t, y1 + t, z0 - t, z0)),
                ("Ceiling", "ceiling", (x0 - t, x1 + t, y0 - t, y1 + t, z1, z1 + t)),
                ("WallN", "wall", (x0 - t, x1 + t, y0 - t, y0, z0, z1)),
                ("WallS", "wall", (x0 - t, x1 + t, y1, y1 + t, z0, z1)),
                ("WallW", "wall", (x0 - t, x0, y0, y1, z0, z1)),
                ("WallE", "wall", (x1, x1 + t, y0, y1, z0, z1)),
            ):
                self.add(area, "%s_%s" % (name, side), kind, solid)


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


# --- UNREAL ---------------------------------------------------------------------------------------------------


def build(zone, areas, clear_only=False):
    import unreal

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if levels.is_in_play_in_editor():
        raise RuntimeError("Stop PIE first.")

    def level_name(level):
        return level.get_outer().get_name()

    previous = level_name(levels.get_current_level())
    if previous != zone.level:
        levels.set_current_level_by_name(zone.level)
    if level_name(levels.get_current_level()) != zone.level:
        raise RuntimeError("%s is not open. Open L_Sector4 and check that %s is loaded and unlocked in the Levels "
                           "panel." % (zone.level, zone.level))

    meshes = {"cube": unreal.load_asset(CUBE), "cylinder": unreal.load_asset(CYLINDER)}
    if not all(meshes.values()):
        raise RuntimeError("Engine basic shapes did not load.")
    materials = {}
    for kind, asset in MATERIALS.items():
        materials[kind] = unreal.load_asset(MATERIAL_DIR + asset)
        if not materials[kind]:
            unreal.log_warning("Greybox: material %s not found, using the mesh default." % asset)

    def world(p):
        return unreal.Vector(zone.origin[0] + p[0], zone.origin[1] + p[1], zone.origin[2] + p[2])

    def spawn(actor_class, area, folder, label, position, pitch=0.0, yaw=0.0, tags=()):
        rotation = unreal.Rotator(roll=0.0, pitch=pitch, yaw=yaw)
        actor = actors.spawn_actor_from_class(actor_class, world(position), rotation)
        if not actor:
            raise RuntimeError("Could not spawn %s." % label)
        # Set again: placing an actor in the Editor can snap it to the grid.
        actor.set_actor_location_and_rotation(world(position), rotation, False, True)
        actor.tags = [TAG, "%s_%s" % (TAG, area)] + list(tags)
        actor.set_actor_label("%s_%s" % (area, label))
        actor.set_folder_path("Greybox/%s/%s" % (area, folder))
        return actor

    def remove_old():
        area_tags = {"%s_%s" % (TAG, a) for a in areas}
        old = []
        for actor in actors.get_all_level_actors():
            tags = {str(t) for t in actor.tags}
            if TAG in tags and tags & area_tags and level_name(actor.get_level()) == zone.level:
                old.append(actor)
        if old:
            actors.destroy_actors(old)
        return len(old)

    folders = {"floor": "Floors", "wall": "Walls", "ceiling": "Ceilings", "prop": "Props", "accent": "Props"}
    pieces = [] if clear_only else [p for p in zone.pieces() if p.area in areas]
    markers = [m for m in zone.markers if m[0] in areas] if SHOW_MARKERS and not clear_only else []
    lights = [l for l in zone.lights if l[0] in areas] if ADD_LIGHTS and not clear_only else []

    try:
        with unreal.ScopedEditorTransaction("%s greybox" % zone.name):
            removed = remove_old()
            with unreal.ScopedSlowTask(len(pieces) + len(markers) + len(lights), "%s greybox" % zone.name) as task:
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
                for i, (area, x, y, z, radius, candelas, rgb, *tags) in enumerate(lights):
                    task.enter_progress_frame(1, "Lights")
                    actor = spawn(unreal.PointLight, area, "Lights", "TempLight_%d" % (i + 1), (x, y, z), tags=tags)
                    component = actor.get_component_by_class(unreal.PointLightComponent)
                    component.set_mobility(unreal.ComponentMobility.MOVABLE)
                    component.set_intensity_units(unreal.LightUnits.CANDELAS)
                    component.set_intensity(float(candelas))
                    component.set_attenuation_radius(float(radius))
                    component.set_light_color(unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
            actors.set_selected_level_actors([])
    finally:
        if previous != zone.level:
            levels.set_current_level_by_name(previous)

    unreal.log("Greybox %s: removed %d, built %d meshes, %d markers, %d lights in %s. Save the level to keep it."
               % (", ".join(areas), removed, len(pieces), len(markers), len(lights), zone.level))


def main(zone, args):
    clear_only = "--clear" in args
    areas = [a.upper() for a in args if a != "--clear"] or list(zone.areas)
    unknown = [a for a in areas if a not in zone.areas]
    if unknown:
        raise ValueError("Unknown area %s. Use: %s" % (", ".join(unknown), " ".join(zone.areas)))
    build(zone, areas, clear_only)
