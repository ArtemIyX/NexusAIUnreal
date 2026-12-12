using UnrealBuildTool;

public class NexusBlackboard : ModuleRules
{
    public NexusBlackboard(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
    }
}
