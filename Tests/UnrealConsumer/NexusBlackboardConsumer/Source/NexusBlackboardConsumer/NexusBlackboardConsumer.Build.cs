using UnrealBuildTool;

public class NexusBlackboardConsumer : ModuleRules
{
    public NexusBlackboardConsumer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "NexusBlackboard" });
    }
}
