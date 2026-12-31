"""Creates (or updates) the scenery maps: L_Kestrel, L_Harrow, L_Hollow, L_Test and L_Training. Each is streamed terrain (its own noise seed) + weather +
one ContactMapScenery actor naming the layout (see Source/ContactSystems/Private/ContactMapScenery.cpp). Run inside the editor:
  UnrealEditor-Cmd CONTACT.uproject -run=pythonscript -script=Tools/Editor/CreateSceneryMaps.py
The seeds and layout ids must match ContactMaps::Maps(). Running it again updates existing maps in place."""
import os

import unreal

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

MAPS = [
    ("/Game/Maps/L_Kestrel", "village", 71011),
    ("/Game/Maps/L_Harrow", "industrial", 14093),
    ("/Game/Maps/L_Hollow", "town", 90517),
    ("/Game/Maps/L_Test", "test", 44001),
    ("/Game/Maps/L_Training", "training", 52077),
]

# CONTACT_ONLY_MAPS="training" (comma separated layout ids) limits the run, so adding one map does not rewrite the others.
ONLY = [s.strip() for s in os.environ.get("CONTACT_ONLY_MAPS", "").split(",") if s.strip()]
if ONLY:
    MAPS = [m for m in MAPS if m[1] in ONLY]

TERRAIN = "/Script/ContactSystems.ContactTerrainStreamer"
WEATHER = "/Script/ContactSystems.ContactWeatherActor"
SCENERY = "/Script/ContactSystems.ContactMapScenery"


def find_or_spawn(cls_path, label):
    cls = unreal.load_class(None, cls_path)
    for a in actor_sub.get_all_level_actors():
        if a.get_class() == cls:
            return a
    a = actor_sub.spawn_actor_from_class(cls, unreal.Vector(0, 0, 0))
    a.set_actor_label(label)
    return a


for path, layout, seed in MAPS:
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        level_sub.load_level(path)
    else:
        level_sub.new_level(path)
    terrain = find_or_spawn(TERRAIN, "Terrain")
    terrain.set_editor_property("seed", seed)
    find_or_spawn(WEATHER, "Weather")
    scenery = find_or_spawn(SCENERY, "Scenery_" + layout)
    scenery.set_editor_property("layout", layout)
    if not level_sub.save_current_level():
        raise RuntimeError("could not save " + path)
    unreal.log("CONTACT: updated %s (layout %s, terrain seed %d)" % (path, layout, seed))
