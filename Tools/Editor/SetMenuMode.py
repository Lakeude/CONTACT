"""Makes /Game/Maps/L_MainMenu use the menu game mode (no pawn, menu controller)."""
import unreal

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
level_sub.load_level("/Game/Maps/L_MainMenu")
world = unreal.EditorLevelLibrary.get_editor_world()
ws = world.get_world_settings()
ws.set_editor_property("default_game_mode", unreal.load_class(None, "/Script/CONTACT.ContactMenuGameMode"))
if not level_sub.save_current_level():
    raise RuntimeError("could not save L_MainMenu")
unreal.log("CONTACT: L_MainMenu now uses ContactMenuGameMode (%s)" % ws.get_editor_property("default_game_mode"))
