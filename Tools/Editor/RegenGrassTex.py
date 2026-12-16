"""Overwrite procedural surface textures (in-place) so the new ground cover maps land in /Game/Textures."""
import unreal

n = unreal.ContactProcTexLibrary.generate_all_texture_assets(1024)
unreal.log("CONTACT: regenerated %d texture assets" % n)
