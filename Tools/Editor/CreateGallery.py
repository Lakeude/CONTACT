"""Creates /Game/Maps/L_ModelGallery: every imported model laid out in a grid with a weather actor, so imports can be inspected.
Logs 'CONTACT-GALLERY name: size(x,y,z) cm' for each model so orientation/unit conversion can be verified."""
import json
import os
import unreal

PROJECT = unreal.SystemLibrary.get_project_directory()
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
level_sub.new_level("/Game/Maps/L_ModelGallery")


def spawn(cls_path, label, loc=unreal.Vector(0, 0, 0)):
    cls = unreal.load_class(None, cls_path)
    a = actor_sub.spawn_actor_from_class(cls, loc)
    a.set_actor_label(label)
    return a


spawn("/Script/ContactSystems.ContactWeatherActor", "Weather")
floor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -2))
floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane.Plane"))
floor.set_actor_scale3d(unreal.Vector(400, 400, 1))
floor.set_actor_label("Floor")

names = sorted(f[:-4] for f in os.listdir(os.path.join(PROJECT, "ExternalAssets", "ue")) if f.endswith(".glb"))
cols = 8
spacing = 2600.0
for i, name in enumerate(names):
    parts = json.load(open(os.path.join(PROJECT, "ExternalAssets", "ue", name + ".parts.json")))["parts"]
    pascal = "".join(p.capitalize() for p in name.replace("_", "-").split("-"))
    base = "/Game/Imported/%s/%s/StaticMeshes/" % (pascal, name)
    origin = unreal.Vector((i % cols) * spacing, (i // cols) * spacing, 0)
    mn = unreal.Vector(1e9, 1e9, 1e9)
    mx = unreal.Vector(-1e9, -1e9, -1e9)
    for p in parts:
        if not p.get("mesh"):
            continue
        mesh = unreal.load_asset(base + p["mesh"]) or unreal.load_asset(base + name)
        if not mesh:
            unreal.log_warning("CONTACT-GALLERY %s missing mesh %s" % (name, p["mesh"]))
            continue
        a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, origin)
        a.static_mesh_component.set_static_mesh(mesh)
        a.set_actor_label("%s_%s" % (name, p["mesh"]))
        bb = mesh.get_bounds()
        o, e = bb.origin + origin, bb.box_extent
        mn = unreal.Vector(min(mn.x, o.x - e.x), min(mn.y, o.y - e.y), min(mn.z, o.z - e.z))
        mx = unreal.Vector(max(mx.x, o.x + e.x), max(mx.y, o.y + e.y), max(mx.z, o.z + e.z))
    unreal.log("CONTACT-GALLERY %s: x[%.0f,%.0f] y[%.0f,%.0f] z[%.0f,%.0f] (relative to origin)" % (
        name, mn.x - origin.x, mx.x - origin.x, mn.y - origin.y, mx.y - origin.y, mn.z, mx.z))
if not level_sub.save_current_level():
    raise RuntimeError("could not save gallery")
