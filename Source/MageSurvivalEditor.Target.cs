using UnrealBuildTool;

public class MageSurvivalEditorTarget : TargetRules
{
    public MageSurvivalEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.AddRange(new[] { "MageSurvival", "MageSurvivalEditor" });
    }
}
