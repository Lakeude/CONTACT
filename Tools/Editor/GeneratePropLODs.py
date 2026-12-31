"""Generate automatic distance LODs (LOD0 untouched at 100%) on imported 4K interior props
and the utility helicopter so high-poly meshes stay identical up close and drop triangle count
at medium/far distances.
"""
import unreal

eal = unreal.EditorAssetLibrary
sms = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)

FOLDERS = [
    "/Game/Imported/Interiors",
    "/Game/Imported/UtilityHelicopter",
]

# Keep LOD0 at 100% original geometry; add 3 distance LODs for medium/far rendering.
LOD_PRESET = [
    (1.00, 1.00),  # LOD0: untouched original
    (0.45, 0.35),  # LOD1: medium distance
    (0.18, 0.16),  # LOD2: far
    (0.06, 0.06),  # LOD3: distant
]

updated = 0
for folder in FOLDERS:
    if not eal.does_directory_exist(folder):
        continue
    for path in eal.list_assets(folder, recursive=True, include_folder=False):
        mesh = eal.load_asset(path)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        tris = sms.get_number_verts(mesh, 0)
        if tris < 1500:
            continue
        opts = unreal.StaticMeshReductionOptions()
        opts.set_editor_property("auto_compute_lod_screen_size", False)
        settings = []
        for pct, screen_sz in LOD_PRESET:
            s = unreal.StaticMeshReductionSettings()
            s.set_editor_property("percent_triangles", pct)
            s.set_editor_property("screen_size", screen_sz)
            settings.append(s)
        opts.set_editor_property("reduction_settings", settings)
        sms.set_lods(mesh, opts)
        # Interior props do not need a Mesh Distance Field generated in the global Lumen atlas.
        if folder.startswith("/Game/Imported/Interiors"):
            try:
                mesh.set_editor_property("generate_mesh_distance_field", False)
            except Exception:
                pass
        eal.save_loaded_asset(mesh, only_if_is_dirty=False)
        updated += 1
        unreal.log("CONTACT-LOD OK %s (verts0=%d, lods=%d)" % (
            mesh.get_name(), tris, mesh.get_num_lods()))

unreal.log("CONTACT-LOD DONE: %d meshes updated." % updated)
