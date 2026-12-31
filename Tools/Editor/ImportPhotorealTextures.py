"""Import fact-checked Poly Haven surface maps over /Game/Textures/T_<Kind>_{BC,N,ORM}.

Reads ExternalAssets/photoreal/surfaces/<Kind>/{BC,N,ORM}.jpg written by
Tools/Assets/Fetch-PhotorealSurfaces.ps1, then refreshes MI_* instances so gameplay
surfaces and terrain pick up the photoscanned look.

Run (editor closed):
  UnrealEditor-Cmd.exe CONTACT.uproject -nullrhi -unattended -ExecutePythonScript=Tools/Editor/ImportPhotorealTextures.py
"""
import os
import unreal

KINDS = [
	"Grass", "Soil", "Sand", "Gravel", "Concrete", "Asphalt", "Wood", "Metal",
	"Rock", "Snow", "Mud", "Plaster", "GunMetal", "Polymer", "Fabric", "Rubber",
]
_only = os.environ.get("CONTACT_ONLY_KINDS", "").strip()
if _only:
	_want = {k.strip() for k in _only.split(",") if k.strip()}
	KINDS = [k for k in KINDS if k in _want]

project = unreal.Paths.project_dir()
src_root = os.path.join(project, "ExternalAssets", "photoreal", "surfaces")
tex_dir = "/Game/Textures"
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
task_list = []


def import_one(kind, suffix, src_path):
	asset_name = "T_%s_%s" % (kind, suffix)
	dest = tex_dir + "/" + asset_name
	task = unreal.AssetImportTask()
	task.set_editor_property("filename", src_path.replace("\\", "/"))
	task.set_editor_property("destination_path", tex_dir)
	task.set_editor_property("destination_name", asset_name)
	task.set_editor_property("replace_existing", True)
	task.set_editor_property("automated", True)
	task.set_editor_property("save", True)
	task_list.append((task, kind, suffix, dest))


def configure_texture(asset_path, suffix):
	tex = unreal.load_asset(asset_path)
	if not tex:
		return False
	if suffix == "BC":
		tex.set_editor_property("srgb", True)
		tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
	elif suffix == "N":
		tex.set_editor_property("srgb", False)
		tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
	else:  # ORM
		tex.set_editor_property("srgb", False)
		tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
	unreal.EditorAssetLibrary.save_loaded_asset(tex)
	return True


imported = 0
missing = 0
for kind in KINDS:
	kind_dir = os.path.join(src_root, kind)
	ok = True
	for suffix, file_name in (("BC", "BC.jpg"), ("N", "N.jpg"), ("ORM", "ORM.jpg")):
		src = os.path.join(kind_dir, file_name)
		if not os.path.isfile(src):
			unreal.log_warning("CONTACT photoreal: missing %s" % src)
			ok = False
			continue
		import_one(kind, suffix, src)
	if not ok:
		missing += 1

if task_list:
	tasks = [t[0] for t in task_list]
	tools.import_asset_tasks(tasks)
	for task, kind, suffix, dest in task_list:
		if configure_texture(dest, suffix):
			imported += 1
			unreal.log("CONTACT photoreal: imported %s" % dest)

# Refresh material instances so they point at the new textures.
master = unreal.load_asset("/Game/Materials/M_ContactSurface")
if master:
	for kind in KINDS:
		bc = unreal.load_asset("%s/T_%s_BC" % (tex_dir, kind))
		n = unreal.load_asset("%s/T_%s_N" % (tex_dir, kind))
		orm = unreal.load_asset("%s/T_%s_ORM" % (tex_dir, kind))
		if not (bc and n and orm):
			continue
		mi_path = "/Game/Materials/MI_%s" % kind
		mi = unreal.load_asset(mi_path)
		if not mi:
			continue
		mel.set_material_instance_texture_parameter_value(mi, "BaseTex", bc)
		mel.set_material_instance_texture_parameter_value(mi, "NormalTex", n)
		mel.set_material_instance_texture_parameter_value(mi, "ORMTex", orm)
		# Photoscans already carry real colour — do not keep the old procedural grass olive tint.
		mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(1, 1, 1, 1))
		mel.update_material_instance(mi)
		unreal.EditorAssetLibrary.save_loaded_asset(mi)
		unreal.log("CONTACT photoreal: refreshed MI_%s" % kind)

# Terrain master samples Grass/Soil/Rock texture objects by parameter name — re-point them.
terrain = unreal.load_asset("/Game/Materials/M_ContactTerrain")
if terrain:
	# Instances are not used; the master has TextureObjectParameters. Rebuild via BuildArt is safer
	# if expressions need new defaults; here we only log that Grass/Soil/Rock textures changed on disk.
	unreal.log("CONTACT photoreal: T_Grass/Soil/Rock updated — re-open levels; M_ContactTerrain samples those assets by path.")

unreal.log("CONTACT photoreal: done. imported_maps=%d kinds_missing_files=%d" % (imported, missing))
