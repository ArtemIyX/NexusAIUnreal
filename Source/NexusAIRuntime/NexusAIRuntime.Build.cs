using UnrealBuildTool;

public class NexusAIRuntime : ModuleRules
{
    public NexusAIRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.Add("NexusScheduler");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PublicDependencyModuleNames.Add("NexusAITransport");
        PublicDependencyModuleNames.Add("NexusUtility");
        PublicDependencyModuleNames.Add("NexusSpatial");
        PublicDependencyModuleNames.Add("NexusStimulusBus");
        PublicDependencyModuleNames.Add("NexusHearing");
        PublicDependencyModuleNames.Add("NexusFoliage");
        PublicDependencyModuleNames.Add("NexusVision");
        PublicDependencyModuleNames.Add("NexusAttention");
        PublicDependencyModuleNames.Add("NexusBeliefs");
    }
}
