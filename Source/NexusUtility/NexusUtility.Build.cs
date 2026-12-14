using UnrealBuildTool;

public class NexusUtility : ModuleRules
{
    public NexusUtility(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "NexusRuntimeSupport" });
        PrivateDependencyModuleNames.AddRange(new[] { "NexusBlackboard", "NexusConditionVM" });
    }
}