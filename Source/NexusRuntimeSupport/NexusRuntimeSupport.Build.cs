using UnrealBuildTool;

public class NexusRuntimeSupport : ModuleRules
{
    public NexusRuntimeSupport(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.Add("Core");
        PublicDefinitions.Add("NEXUS_RUNTIME_SUPPORT_UNREAL=1");
    }
}
