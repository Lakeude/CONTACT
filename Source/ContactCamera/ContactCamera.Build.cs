// CONTACT - ContactCamera: chest-mounted action-camera rig (physical mount dynamics, stabilization, lens FOV).
// Camera post-processing (lens, sensor, exposure, compression) is Phase 3 and will live in ContactCameraPost.

using UnrealBuildTool;

public class ContactCamera : ModuleRules
{
	public ContactCamera(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ContactCore",
		});
	}
}
