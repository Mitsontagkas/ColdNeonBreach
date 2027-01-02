# Cold Neon: Breach - prepares the C7 east wall for the ending cinematic.
#
# Editor only. Open L_Sector4, then Tools > Execute Python Script, or in Cmd mode:
#   py "<project>/Tools/Greybox/place_c7_ending.py"            cuts the wall and builds the alcove behind it
#   py "<project>/Tools/Greybox/place_c7_ending.py" --clear    puts the full wall back
#
# It raises the foot of C7_Core_WallE_Weak, fills the gap with C7_BreakWall (the part the cinematic hides and breaks)
# and builds a closed alcove behind it for the Goliath. Running it again replaces only its own actors (tag CN_C7_Ending).
# Run it again after build_zone_c.py C7, because that one brings the full wall back.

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
from greybox_common import CUBE, MATERIAL_DIR, MATERIALS, WALL, box

# --- SETTINGS (world cm) --------------------------------------------------------------------------------------

LEVEL = "L_S4_ZoneC"
WEAK_WALL = "C7_Core_WallE_Weak"
TAG = "CN_C7_Ending"

FLOOR, CEILING = -3000.0, -1500.0  # of the Core
WALL_X0, WALL_X1 = 9185.0, 9205.0
WALL_Y0, WALL_Y1 = 4710.5, 4979.5
BREAK_HEIGHT = 350.0               # the part that breaks, from the floor up
ALCOVE_DEPTH, ALCOVE_WIDTH, ALCOVE_HEIGHT = 400.0, 400.0, 400.0


def upper_wall():
    return box("C7", WEAK_WALL, WALL_X0, WALL_X1, WALL_Y0, WALL_Y1, FLOOR + BREAK_HEIGHT, CEILING)


def full_wall():
    return box("C7", WEAK_WALL, WALL_X0, WALL_X1, WALL_Y0, WALL_Y1, FLOOR, CEILING)


def pieces():
    middle = (WALL_Y0 + WALL_Y1) / 2.0
    y0, y1 = middle - ALCOVE_WIDTH / 2.0, middle + ALCOVE_WIDTH / 2.0
    back, top = WALL_X1 + ALCOVE_DEPTH, FLOOR + ALCOVE_HEIGHT
    side = WALL_X1 - 25.0  # the side walls reach into the slanted walls next to the weak one, so no gap is left
    return [
        box("C7", "C7_BreakWall", WALL_X0, WALL_X1, WALL_Y0, WALL_Y1, FLOOR, FLOOR + BREAK_HEIGHT),
        box("C7", "C7_Alcove_Floor", WALL_X1, back + WALL, y0 - WALL, y1 + WALL, FLOOR - WALL, FLOOR, "floor"),
        box("C7", "C7_Alcove_Ceiling", WALL_X1, back + WALL, y0 - WALL, y1 + WALL, top, top + WALL),
        box("C7", "C7_Alcove_WallN", side, back + WALL, y0 - WALL, y0, FLOOR, top),
        box("C7", "C7_Alcove_WallS", side, back + WALL, y1, y1 + WALL, FLOOR, top),
        box("C7", "C7_Alcove_WallE", back, back + WALL, y0, y1, FLOOR, top),
    ]


# --- UNREAL ---------------------------------------------------------------------------------------------------


def main(args):
    import unreal

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if levels.is_in_play_in_editor():
        raise RuntimeError("Stop PIE first.")

    def level_name(level):
        return level.get_outer().get_name()

    def place(actor, piece):
        actor.set_actor_location_and_rotation(unreal.Vector(*piece.center), unreal.Rotator(), False, True)
        actor.set_actor_scale3d(unreal.Vector(*(s / 100.0 for s in piece.size)))

    clear_only = "--clear" in args
    cube = unreal.load_asset(CUBE)
    if not cube:
        raise RuntimeError("Engine basic shapes did not load.")

    previous = level_name(levels.get_current_level())
    if previous != LEVEL:
        levels.set_current_level_by_name(LEVEL)
    if level_name(levels.get_current_level()) != LEVEL:
        raise RuntimeError("%s is not open. Open L_Sector4 and check that %s is loaded and unlocked in the Levels "
                           "panel." % (LEVEL, LEVEL))

    built = []
    try:
        here = [a for a in actors.get_all_level_actors() if level_name(a.get_level()) == LEVEL]
        weak = [a for a in here if a.get_actor_label() == WEAK_WALL]
        if len(weak) != 1:
            raise RuntimeError("Expected one %s, found %d." % (WEAK_WALL, len(weak)))
        with unreal.ScopedEditorTransaction("C7 ending"):
            old = [a for a in here if TAG in {str(t) for t in a.tags}]
            if old:
                actors.destroy_actors(old)
            weak[0].modify()
            place(weak[0], full_wall() if clear_only else upper_wall())
            for piece in [] if clear_only else pieces():
                actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*piece.center),
                                                      unreal.Rotator())
                if not actor:
                    raise RuntimeError("Could not spawn %s." % piece.name)
                actor.tags = [TAG]
                actor.set_actor_label(piece.name)
                actor.set_folder_path("Cinematics/C7")
                component = actor.static_mesh_component
                component.set_static_mesh(cube)
                # The part that breaks looks like the wall above it.
                material = (weak[0].static_mesh_component.get_material(0) if piece.name == "C7_BreakWall"
                            else unreal.load_asset(MATERIAL_DIR + MATERIALS[piece.kind]))
                if material:
                    component.set_material(0, material)
                if piece.name == "C7_BreakWall":
                    # Static actors cannot be hidden reliably by a Level Sequence.
                    component.set_mobility(unreal.ComponentMobility.MOVABLE)
                place(actor, piece)
                built.append(piece)
            actors.set_selected_level_actors([])
    finally:
        if previous != LEVEL:
            levels.set_current_level_by_name(previous)

    unreal.log("C7 ending: removed %d, built %d in %s, %s is %s. Save the level to keep it."
               % (len(old), len(built), LEVEL, WEAK_WALL, "whole again" if clear_only else "cut"))


if __name__ == "__main__":
    main(sys.argv[1:])
