using UnrealBuildTool;

public class NexusAIEditor : ModuleRules
{
    public NexusAIEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine",
                "NexusAI",
                "NexusUtility",
                "NexusSpatial",
                "NexusAIRuntime",
                "NexusAITransport",
                "NexusRuntimeSupport",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AssetRegistry",
                "UnrealEd",
                "AssetDefinition",
                "AssetTools",
                "Projects",
                "PropertyEditor",
                "GraphEditor",
                "ApplicationCore",
                "DesktopPlatform",
                "Json",
                "JsonUtilities",
                "InputCore",
                "NavigationSystem",
                "Navmesh",
                "Slate",
                "SlateCore",
                "NexusFoliage",
                "NexusAttention",
                "MeshDescription",
                "StaticMeshDescription"
            }
        );
    }
}