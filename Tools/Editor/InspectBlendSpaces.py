import unreal
BASE = "/MoverExamples/Characters/Mannequins/Animations/Manny/"
for n in ["BS_MM_WalkRun", "BS_MM_WalkRunStrafe", "BS_MM_CrouchStrafe"]:
    bs = unreal.load_asset(BASE + n)
    unreal.log("CONTACTINSPECT %s class=%s" % (n, bs.get_class().get_name()))
    try:
        for axis in (0, 1):
            p = bs.get_editor_property("blend_parameters")[axis] if hasattr(bs, "get_editor_property") else None
            unreal.log("CONTACTINSPECT   axis %d: name=%s min=%s max=%s grid=%s" % (axis, p.display_name, p.min, p.max, p.grid_num))
    except Exception as e:
        unreal.log("CONTACTINSPECT   axes failed %s" % e)
    try:
        samples = bs.get_editor_property("sample_data")
        for s in samples:
            a = s.animation
            unreal.log("CONTACTINSPECT   sample (%.1f, %.1f) %s len=%.2f" % (s.sample_value.x, s.sample_value.y, a.get_name() if a else None, a.get_play_length() if a else 0))
    except Exception as e:
        unreal.log("CONTACTINSPECT   samples failed %s" % e)
