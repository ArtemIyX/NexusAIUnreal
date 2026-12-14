using UnrealBuildTool;

public class NexusConditionVMConsumer : ModuleRules
{
    public NexusConditionVMConsumer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "NexusBlackboard", "NexusConditionVM" });
    }
}
