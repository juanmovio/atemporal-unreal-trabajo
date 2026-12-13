using UnrealBuildTool;

public class ATEMPORAL_Entrevista : ModuleRules
{
	public ATEMPORAL_Entrevista(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "LevelSequence", "MovieScene", "MovieSceneTracks", "Json" });
	}
}
