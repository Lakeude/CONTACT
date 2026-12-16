"""Creates /Game/Maps/L_Wilderness (streamed terrain + weather) and /Game/Maps/L_MainMenu (menu backdrop)."""
import unreal

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def spawn(cls_path, label):
    cls = unreal.load_class(None, cls_path)
    a = actor_sub.spawn_actor_from_class(cls, unreal.Vector(0, 0, 0))
    a.set_actor_label(label)
    return a


def make(path, actors):
    level_sub.new_level(path)
    for cls_path, label in actors:
        spawn(cls_path, label)
    if not level_sub.save_current_level():
        raise RuntimeError("could not save " + path)
    unreal.log("CONTACT: created " + path)


make("/Game/Maps/L_Wilderness", [("/Script/ContactSystems.ContactTerrainStreamer", "Terrain"), ("/Script/ContactSystems.ContactWeatherActor", "Weather")])
make("/Game/Maps/L_MainMenu", [("/Script/ContactSystems.ContactTerrainStreamer", "Backdrop"), ("/Script/ContactSystems.ContactWeatherActor", "Weather")])
# then run Tools/Editor/SetMenuMode.py to give the menu level its game mode
