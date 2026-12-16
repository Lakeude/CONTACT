// CONTACT - primary game module ("CoreGame"): game mode, game state, player controller, development test range.
// Feature code lives in the ContactCore / ContactCamera / ContactBody modules.

using UnrealBuildTool;

public class CONTACT : ModuleRules
{
	public CONTACT(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"PhysicsCore",
			"Sockets",
			"ImageWrapper",
			"ContactCore",
			"ContactCamera",
			"ContactBody",
			"ContactSystems",
			"ProceduralMeshComponent",
			"Slate",
			"SlateCore",
			"RHI",
			"AudioMixer",
			"ApplicationCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.Add(ModuleDirectory);
	}
}
