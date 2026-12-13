using UnrealBuildTool;
using System.Collections.Generic;

public class ATEMPORAL_EntrevistaTarget : TargetRules
{
	public ATEMPORAL_EntrevistaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("ATEMPORAL_Entrevista");
	}
}
