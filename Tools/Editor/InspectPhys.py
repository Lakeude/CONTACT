import unreal
eal = unreal.EditorAssetLibrary
pa = eal.load_asset("/Game/Characters/Soldier/SKM_Soldier/SkeletalMeshes/SKM_Soldier_PhysicsAsset")
unreal.log("PHYSINSPECT class %s" % pa.get_class().get_name())
try:
    sb = pa.get_editor_property("skeletal_body_setups")
    unreal.log("PHYSINSPECT bodies %d" % len(sb))
    for b in sb:
        g = b.get_editor_property("agg_geom")
        unreal.log("PHYSINSPECT body %s sphyl=%d box=%d sphere=%d convex=%d" % (b.get_editor_property("bone_name"), len(g.get_editor_property("sphyl_elems")), len(g.get_editor_property("box_elems")), len(g.get_editor_property("sphere_elems")), len(g.get_editor_property("convex_elems"))))
except Exception as e:
    unreal.log("PHYSINSPECT err %s" % e)
try:
    cs = pa.get_editor_property("constraint_setup")
    unreal.log("PHYSINSPECT constraints %d" % len(cs))
except Exception as e:
    unreal.log("PHYSINSPECT err2 %s" % e)
