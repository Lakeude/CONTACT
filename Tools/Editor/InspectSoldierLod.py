"""Logs SKM_Soldier bones and whether LOD0 still skins the finger bones."""
import unreal

MESH = "/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier"
mesh = unreal.EditorAssetLibrary.load_asset(MESH)
unreal.log("LODINSPECT mesh %s" % mesh)
if not mesh:
    raise RuntimeError("missing soldier mesh")

skel = mesh.get_editor_property("skeleton")
unreal.log("LODINSPECT skeleton %s" % skel)

world = unreal.EditorLevelLibrary.get_editor_world()
actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
comp = actor.skeletal_mesh_component
if hasattr(comp, "set_skeletal_mesh_asset"):
    comp.set_skeletal_mesh_asset(mesh)
else:
    comp.set_skeletal_mesh(mesh)

count = comp.get_num_bones()
unreal.log("LODINSPECT comp bones %s lods %s" % (count, mesh.get_num_lods() if hasattr(mesh, "get_num_lods") else "?"))
names = []
for i in range(count):
    name = str(comp.get_bone_name(i))
    names.append(name)
    parent = comp.get_parent_bone(name)
    loc = comp.get_socket_location(name)
    unreal.log("LODINSPECT bone %d %s parent %s loc %s" % (i, name, parent, loc))

need = [
    "RightHand", "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
    "RightHandIndex1", "RightHandIndex2", "RightHandIndex3",
    "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3",
    "RightHandRing1", "RightHandRing2", "RightHandRing3",
    "RightHandPinky1", "RightHandPinky2", "RightHandPinky3",
    "LeftHandIndex3", "LeftHandMiddle3", "LeftHandPinky3",
]
for bone in need:
    unreal.log("LODINSPECT need %s idx %s" % (bone, comp.get_bone_index(bone)))

actor.destroy_actor()
unreal.log("LODINSPECT done bones %d" % len(names))
