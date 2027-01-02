# Cold Neon: Breach - places the 14 static citizens of Zone A (A0 tube, A1 queues, A3 concourse).
#
# Editor only. Needs BP_Citizen (guide a-crowd.md). Open L_Sector4, then Tools > Execute Python Script, or in Cmd mode:
#   py "<project>/Tools/Greybox/place_citizens.py"            places everyone
#   py "<project>/Tools/Greybox/place_citizens.py" --clear    removes everyone it placed
#
# Running it again replaces only the actors it made (tag CN_Citizen), so change a number below and re-run.
# To keep a citizen you moved by hand, delete its CN_Citizen tag.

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
import build_zone_a

importlib.reload(build_zone_a)  # the Editor keeps modules loaded between runs

# --- SETTINGS -------------------------------------------------------------------------------------------------

BLUEPRINT = "/Game/Blueprints/CustomBP/BP_Citizen"
ANIMATIONS = "/Game/Characters/UEFN_Mannequin/Animations"
NEUTRAL = ("M_Neutral_Stand_Idle_Loop",)  # one foot forward
RELAXED = ("M_Relaxed_Stand_Idle_Loop",)
# Idle breaks: small moves that are played in a loop. Any M_Relaxed_Stand_Idle_Break_v01 to v08 fits here.
BREAK_1 = ("M_Relaxed_Stand_Idle_Break_v02",)
BREAK_2 = ("M_Relaxed_Stand_Idle_Break_v04",)
BREAK_3 = ("M_Relaxed_Stand_Idle_Break_v06",)
SIT = ("M_interaction_bench_idle_loop", "M_interaction_bench_idle_loop_Montage")  # the first one that exists
TAG = "CN_Citizen"
HALF_HEIGHT = 90.0  # Capsule Half Height of BP_Citizen: the actor's origin is this far above the floor

# Pivot of the seated pair. A larger Y moves them further back on the bench.
SEAT_Y = 520
SEAT_YAW = -90

# (label, clip, local x, local y, yaw). Same axes as build_zone_a.py. Yaw: 0 = east, 90 = south, 180 = west, -90 = north.
CITIZENS = [
    # A0: on the south benches, either side of the door, facing the player's seat.
    ("A0_Seated_1", SIT, 7400, SEAT_Y, SEAT_YAW),
    ("A0_Seated_2", SIT, 8000, SEAT_Y, SEAT_YAW),
    # A1: queues at gates 1 and 2. Gates 3 and 4, next to A-CP0, stay free for the player.
    ("A1_Queue1_1", RELAXED, 5590, 1440, 90),
    ("A1_Queue1_2", BREAK_1, 5615, 1320, 84),
    ("A1_Queue1_3", NEUTRAL, 5592, 1205, 95),
    ("A1_Queue2_1", BREAK_2, 6210, 1435, 92),
    ("A1_Queue2_2", RELAXED, 6188, 1315, 97),
    ("A1_Queue2_3", BREAK_3, 6206, 1190, 86),
    # A3: around the holo, off E3's line (y 3200) and off the way to the turnstile (y 3700).
    ("A3_Holo_1", RELAXED, 5020, 2490, 11),
    ("A3_Holo_2", BREAK_3, 5060, 2740, -14),
    ("A3_Holo_3", NEUTRAL, 6180, 2470, 167),
    ("A3_Holo_4", RELAXED, 6140, 2700, -169),
    # A3: two people talking under the screen of the east wall.
    ("A3_Talk_1", BREAK_1, 8620, 2190, 90),
    ("A3_Talk_2", BREAK_2, 8605, 2310, -90),
]

# --- UNREAL ---------------------------------------------------------------------------------------------------


def find_animation(names):
    import unreal

    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    found = {str(a.asset_name): a for a in registry.get_assets_by_path(ANIMATIONS, recursive=True)}
    for name in names:
        animation = found[name].get_asset() if name in found else None
        if isinstance(animation, unreal.AnimSequenceBase):
            return animation
    raise RuntimeError("No animation named %s under %s." % (" or ".join(names), ANIMATIONS))


def main(args):
    import unreal

    zone_level = build_zone_a.TARGET_LEVEL
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if levels.is_in_play_in_editor():
        raise RuntimeError("Stop PIE first.")

    clear_only = "--clear" in args
    citizen_class, clips = None, {}
    if not clear_only:
        # Everything is looked up before the old citizens go away.
        citizen_class = unreal.EditorAssetLibrary.load_blueprint_class(BLUEPRINT)
        if not citizen_class:
            raise RuntimeError("%s not found. Make it first (guide a-crowd.md)." % BLUEPRINT)
        clips = {names: find_animation(names) for names in {citizen[1] for citizen in CITIZENS}}

    def level_name(level):
        return level.get_outer().get_name()

    previous = level_name(levels.get_current_level())
    if previous != zone_level:
        levels.set_current_level_by_name(zone_level)
    if level_name(levels.get_current_level()) != zone_level:
        raise RuntimeError("%s is not open. Open L_Sector4 and check that %s is loaded and unlocked in the Levels "
                           "panel." % (zone_level, zone_level))

    placed = 0
    try:
        with unreal.ScopedEditorTransaction("Zone A citizens"):
            old = [a for a in actors.get_all_level_actors()
                   if TAG in {str(t) for t in a.tags} and level_name(a.get_level()) == zone_level]
            if old:
                actors.destroy_actors(old)
            for i, (label, names, x, y, yaw) in enumerate([] if clear_only else CITIZENS):
                ox, oy, oz = build_zone_a.ORIGIN
                location = unreal.Vector(ox + x, oy + y, oz + HALF_HEIGHT)
                rotation = unreal.Rotator(roll=0.0, pitch=0.0, yaw=float(yaw))
                actor = actors.spawn_actor_from_class(citizen_class, location, rotation)
                if not actor:
                    raise RuntimeError("Could not spawn %s." % label)
                # Set again: placing an actor in the Editor can snap it to the grid.
                actor.set_actor_location_and_rotation(location, rotation, False, True)
                actor.tags = [TAG]
                actor.set_actor_label("Citizen_%s" % label)
                actor.set_folder_path("Citizens")
                clip = clips[names]
                try:
                    actor.set_editor_property("IdleAnim", clip)
                    # Spread over the clip, so no two citizens next to each other move together.
                    actor.set_editor_property("StartTime", clip.get_play_length() * ((i * 0.381966) % 1.0))
                except Exception as error:
                    actors.destroy_actor(actor)
                    raise RuntimeError("BP_Citizen needs the variables IdleAnim (Anim Sequence Base) and StartTime "
                                       "(Float), both Instance Editable and compiled. %s" % error)
                placed += 1
            actors.set_selected_level_actors([])
    finally:
        if previous != zone_level:
            levels.set_current_level_by_name(previous)

    unreal.log("Citizens: removed %d, placed %d in %s. Save the level to keep it." % (len(old), placed, zone_level))


if __name__ == "__main__":
    main(sys.argv[1:])
