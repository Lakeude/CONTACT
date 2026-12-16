// CONTACT - ContactSystems: medical, ballistics/weapons, weather & environment, squads, replay, server admin, radio, loadout,
// procedural textures, terrain streaming, vehicles, destruction, cloth, audio synthesis, video capture, menus and settings.

using UnrealBuildTool;

public class ContactSystems : ModuleRules
{
	public ContactSystems(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"NetCore",
			"ContactCore",
			"ContactCamera",
			"ContactBody",
			"ProceduralMeshComponent",
			"Slate",
			"SlateCore",
			"AudioExtensions",
			"Voice",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Sockets",
			"Networking",
			"Json",
			"PhysicsCore",
			"RenderCore",
			"RHI",
			"ImageWrapper",
			"ApplicationCore",
			"AudioMixer",
			"SignalProcessing",
			"AIModule",
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "AssetRegistry" });
		}
	}
}
