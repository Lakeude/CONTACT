// CONTACT - ContactCore: shared types, math primitives and the zero-AI-combatant enforcement layer.

using UnrealBuildTool;

public class ContactCore : ModuleRules
{
	public ContactCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AIModule",
		});
	}
}
