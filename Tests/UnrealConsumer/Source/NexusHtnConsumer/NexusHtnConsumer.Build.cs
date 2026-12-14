using UnrealBuildTool;

public class NexusHtnConsumer : ModuleRules
{
    public NexusHtnConsumer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "NexusHTN" });
    }
}
