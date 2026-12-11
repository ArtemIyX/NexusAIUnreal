using UnrealBuildTool;

public class NexusUtility : ModuleRules
{
    public NexusUtility(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new[] { "Core", "NexusRuntimeSupport" });
    }
}