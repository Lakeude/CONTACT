"""Creates /Game/Maps/L_TestRange containing the ContactTestRange actor.

Run:  UnrealEditor-Cmd.exe CONTACT.uproject -run=pythonscript -script="Tools/Editor/CreateTestRangeMap.py"
(or:  -ExecutePythonScript=...)
"""
import unreal

MAP_PATH = "/Game/Maps/L_TestRange"

level_lib = unreal.EditorLevelLibrary
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)

if not unreal.EditorAssetLibrary.does_directory_exist("/Game/Maps"):
    unreal.EditorAssetLibrary.make_directory("/Game/Maps")

level_sub.new_level(MAP_PATH)

range_class = unreal.load_class(None, "/Script/CONTACT.ContactTestRange")
if range_class is None:
    raise RuntimeError("ContactTestRange class not found - is the CONTACT module built?")

actor = actor_sub.spawn_actor_from_class(range_class, unreal.Vector(0, 0, 0))
actor.set_actor_label("ContactTestRange")

if not level_sub.save_current_level():
    raise RuntimeError("failed to save " + MAP_PATH)
unreal.log("CONTACT: created " + MAP_PATH)
