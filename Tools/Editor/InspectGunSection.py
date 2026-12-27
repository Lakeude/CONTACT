"""Print pistol-grip extents for the rifles the player actually holds."""
import unreal

def dump(path, z_max):
    mesh = unreal.EditorAssetLibrary.load_asset(path)
    verts, _t, _n, _u, _g = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, 0, 0)
    grip = [v for v in verts if v.z <= z_max and abs(v.y) <= 2.2]
    unreal.log("GRIPX %s n %d x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f" % (
        path, len(grip), min(v.x for v in grip), max(v.x for v in grip),
        min(v.y for v in grip), max(v.y for v in grip), min(v.z for v in grip), max(v.z for v in grip)))
    # front-most grip slice: highest x among low verts
    xs = sorted(v.x for v in grip)
    unreal.log("GRIPX %s x p10 %.2f p50 %.2f p90 %.2f" % (path, xs[len(xs)//10], xs[len(xs)//2], xs[(len(xs)*9)//10]))

dump("/Game/Imported/RfaBren2/rfa-bren2/StaticMeshes/gun_rifle_cz_bren2", -1.2)
dump("/Game/Imported/RfaM4a1/rfa-m4a1/StaticMeshes/gun_rifle_m4a1_sopmod", -2.0)
