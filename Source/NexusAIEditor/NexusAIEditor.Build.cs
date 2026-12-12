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
                "CoreUObject",
                "Engine",
                "NexusAI",
                "NexusUtility",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AssetRegistry",
                "UnrealEd",
                "AssetDefinition",
                "PropertyEditor",
                "InputCore",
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