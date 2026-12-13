using UnrealBuildTool;
using System.Collections.Generic;

public class ATEMPORAL_EntrevistaEditorTarget : TargetRules
{
	public ATEMPORAL_EntrevistaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("ATEMPORAL_Entrevista");
	}
}
