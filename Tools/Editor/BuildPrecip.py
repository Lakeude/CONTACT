"""Rebuilds only M_ContactPrecip (the rain/snow material) from BuildArt.py. Set CONTACT_PRECIP_DEBUG=1 to leave the vertex offset out, 2 to force full opacity."""
import os
import unreal

here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "BuildArt.py"), encoding="utf-8").read()
exec(compile(src[:src.index("if not unreal.EditorAssetLibrary.does_directory_exist")], "BuildArt.py", "exec"))
build_precip()
