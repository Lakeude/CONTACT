"""Marks M_Soldier as usable on skeletal meshes (without the flag the engine draws the grey default material on a skinned mesh)."""
import unreal
eal = unreal.EditorAssetLibrary
mat = eal.load_asset("/Game/Characters/Soldier/SKM_Soldier/Materials/M_Soldier")
mat.set_editor_property("used_with_skeletal_mesh", True)
unreal.MaterialEditingLibrary.recompile_material(mat)
eal.save_loaded_asset(mat)
unreal.log("SOLDIERFIX used_with_skeletal_mesh=%s" % mat.get_editor_property("used_with_skeletal_mesh"))
