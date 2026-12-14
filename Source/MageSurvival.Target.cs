using UnrealBuildTool;

public class MageSurvivalTarget : TargetRules
{
    public MageSurvivalTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("MageSurvival");
    }
}
