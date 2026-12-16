// CONTACT - ContactBody: human body simulation (stance ladder, gait, physiology, torso/head separation, movement prediction).

using UnrealBuildTool;

public class ContactBody : ModuleRules
{
	public ContactBody(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"AnimGraphRuntime",
			"ContactCore",
			"ContactCamera",
		});
	}
}
