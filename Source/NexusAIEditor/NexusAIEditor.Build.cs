using UnrealBuildTool;

public class NexusAIEditor : ModuleRules
{
    public NexusAIEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "Engine",
                "Slate",
                "SlateCore",
                "NexusFoliage",
                "NexusRuntimeSupport",
                "MeshDescription",
                "StaticMeshDescription"
            }
        );
    }
}