using UnrealBuildTool;

public class NexusAITests : ModuleRules
{
    public NexusAITests(ReadOnlyTargetRules Target) : base(Target)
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
                "NexusUtility",
                "NexusSpatial",
                "NexusGOAP",
                "NexusHFSM",
                "NexusHTN",
                "NexusBlackboard",
                "NexusConditionVM"
            }
        );
        PrivateDependencyModuleNames.Add("NexusAI");
        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.Add("NexusAIEditor");
            PrivateDependencyModuleNames.Add("UnrealEd");
            PrivateDependencyModuleNames.Add("AssetDefinition");
            PrivateDependencyModuleNames.Add("AssetRegistry");
            PrivateDependencyModuleNames.Add("ApplicationCore");
            PrivateDependencyModuleNames.Add("InputCore");
        }
        PrivateDependencyModuleNames.Add("NexusBeliefs");
        PrivateDependencyModuleNames.Add("NavigationSystem");
        PrivateDependencyModuleNames.Add("NexusReservations");
        PrivateDependencyModuleNames.Add("NexusScheduler");
        PrivateDependencyModuleNames.Add("NexusStimulusBus");
        PrivateDependencyModuleNames.Add("NexusHearing");
        PrivateDependencyModuleNames.Add("NexusAttention");
        PrivateDependencyModuleNames.Add("NexusVision");
        PrivateDependencyModuleNames.Add("NexusFoliage");
        PrivateDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("NexusAIRuntime");
        PrivateDependencyModuleNames.Add("NexusAITransport");
        PrivateIncludePaths.Add(System.IO.Path.GetFullPath(System.IO.Path.Combine(ModuleDirectory, "../../Examples/Portable")));
        bool EnableVisionInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSVISION_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSVISION_INSIGHTS=" + (EnableVisionInsights ? "1" : "0"));
        bool EnableBeliefsInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSBELIEFS_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSBELIEFS_INSIGHTS=" + (EnableBeliefsInsights ? "1" : "0"));
        bool EnableAttentionInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSATTENTION_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSATTENTION_INSIGHTS=" + (EnableAttentionInsights ? "1" : "0"));
        bool EnableStimulusBusInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSSTIMULUSBUS_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSSTIMULUSBUS_INSIGHTS=" + (EnableStimulusBusInsights ? "1" : "0"));
        bool EnableSpatialInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSSPATIAL_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSSPATIAL_INSIGHTS=" + (EnableSpatialInsights ? "1" : "0"));
    }
}
