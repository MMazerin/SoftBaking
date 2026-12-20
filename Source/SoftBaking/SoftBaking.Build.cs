using UnrealBuildTool;

public class SoftBaking : ModuleRules
{
    public SoftBaking(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "ToolMenus", "Slate",
            "SlateCore", "AssetRegistry", "MaterialEditor", "RenderCore", "RHI", "MaterialBaking"
        });
    }
}
