using UnrealBuildTool;

public class NexusAITransport : ModuleRules
{
    public NexusAITransport(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
    }
}
