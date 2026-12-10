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
                "NexusGOAP",
                "NexusHFSM",
                "NexusHTN",
                "NexusBlackboard",
                "NexusConditionVM"
            }
        );
        PrivateDependencyModuleNames.Add("NexusReservations");
        PrivateDependencyModuleNames.Add("NexusScheduler");
        PrivateDependencyModuleNames.Add("NexusStimulusBus");
        PrivateDependencyModuleNames.Add("NexusHearing");
        PrivateDependencyModuleNames.Add("NexusAttention");
        bool EnableStimulusBusInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSSTIMULUSBUS_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSSTIMULUSBUS_INSIGHTS=" + (EnableStimulusBusInsights ? "1" : "0"));
    }
}
