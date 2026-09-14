using UnrealBuildTool;

public class MassBattleUnitGallery : ModuleRules
{
	public MassBattleUnitGallery(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDefinitions.Add("MASSBATTLE_UNIT_GALLERY=1");

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"UMG",
			"DeveloperSettings",
			"AssetRegistry",
			"MassEntity",
			"MassCore",
			"MassAPI",
			"MassBattle",
			"MassBattleSingleTurretRuntime",
			"LandmarkSystem"
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Slate",
			"SlateCore"
		});
	}
}
