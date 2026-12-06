using UnrealBuildTool;

public class NexusHTN : ModuleRules
{
    public NexusHTN(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
    }
}
