using UnrealBuildTool;

public class NexusHFSM : ModuleRules
{
    public NexusHFSM(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");

        // Force rules reevaluation with -NoUBTMakefiles when changing this setting.
        string RequestedInsightsLevel = System.Environment.GetEnvironmentVariable("NEXUSHFSM_INSIGHTS") ?? "0";
        string InsightsLevel = Target.Configuration != UnrealTargetConfiguration.Shipping
            && (RequestedInsightsLevel == "1" || RequestedInsightsLevel == "2")
            ? RequestedInsightsLevel
            : "0";
        PrivateDefinitions.Add("NEXUSHFSM_INSIGHTS=" + InsightsLevel);
    }
}
