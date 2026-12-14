using UnrealBuildTool;

public class MageSurvival : ModuleRules
{
    public MageSurvival(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicIncludePaths.Add(ModuleDirectory);
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "InputCore", "AssetRegistry", "AnimGraphRuntime", "PhysicsCore"
        });
    }
}
