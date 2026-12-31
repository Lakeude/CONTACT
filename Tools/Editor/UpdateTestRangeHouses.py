"""Deduplicate overlapping AContactProcBuilding actors at identical (X, Y) spots in /Game/Maps/L_TestRange."""
import unreal

MAP_PATH = "/Game/Maps/L_TestRange"
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

if not level_sub.load_level(MAP_PATH):
    raise RuntimeError("Failed to load " + MAP_PATH)

seen = {}
removed = 0
kept = 0
for a in list(actor_sub.get_all_level_actors()):
    if a is None or a.get_class().get_name() != "ContactProcBuilding":
        continue
    loc = a.get_actor_location()
    key = (round(loc.x / 200.0), round(loc.y / 200.0))
    if key in seen:
        unreal.log("CONTACT-RANGE dedup removing overlapping %s at (%.0f, %.0f, %.0f)" % (
            a.get_actor_label(), loc.x, loc.y, loc.z))
        actor_sub.destroy_actor(a)
        removed += 1
    else:
        seen[key] = a
        kept += 1
        unreal.log("CONTACT-RANGE keeping %s at (%.0f, %.0f, %.0f) bApt=%s Seed=%d" % (
            a.get_actor_label(), loc.x, loc.y, loc.z,
            a.get_editor_property("bApartment"), a.get_editor_property("Seed")))

if removed > 0:
    if not level_sub.save_current_level():
        raise RuntimeError("Failed to save " + MAP_PATH)

unreal.log("CONTACT-RANGE DEDUP DONE: kept=%d, removed=%d" % (kept, removed))
