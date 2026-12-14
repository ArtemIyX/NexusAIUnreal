using UnrealBuildTool;

public class NexusAIRuntime : ModuleRules
{
    public NexusAIRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivatePCHHeaderFile = "Private/NexusAIRuntimePch.h";
        FPSemantics = FPSemanticsMode.Precise;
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
        PublicDependencyModuleNames.Add("NexusBlackboard");
        PublicDependencyModuleNames.Add("NexusConditionVM");
        PublicDependencyModuleNames.Add("NexusHFSM");
        PublicDependencyModuleNames.Add("NexusReservations");
        PublicDependencyModuleNames.Add("NexusGOAP");
        PublicDependencyModuleNames.Add("NexusHTN");
    }
}
