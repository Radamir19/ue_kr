using UnrealBuildTool;

public class MageSurvivalEditor : ModuleRules
{
    public MageSurvivalEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "InputCore", "MageSurvival", "UnrealEd", "AssetRegistry",
            "AssetTools", "AnimGraph", "AnimGraphRuntime", "BlueprintGraph", "Kismet", "KismetCompiler"
        });
    }
}
