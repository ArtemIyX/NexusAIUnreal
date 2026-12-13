using UnrealBuildTool;

public class NexusHTN : ModuleRules
{
    public NexusHTN(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");

        // Force rules reevaluation with -NoUBTMakefiles when changing this setting.
        string RequestedInsightsLevel = System.Environment.GetEnvironmentVariable("NEXUSHTN_INSIGHTS") ?? "0";
        string InsightsLevel = Target.Configuration != UnrealTargetConfiguration.Shipping
            && (RequestedInsightsLevel == "1" || RequestedInsightsLevel == "2")
            ? RequestedInsightsLevel
            : "0";
        PrivateDefinitions.Add("NEXUSHTN_INSIGHTS=" + InsightsLevel);
    }
}
