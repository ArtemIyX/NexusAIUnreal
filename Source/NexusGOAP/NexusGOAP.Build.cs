using UnrealBuildTool;

public class NexusGOAP : ModuleRules
{
    public NexusGOAP(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.Add("NexusRuntimeSupport");

        // Use -NoUBTMakefiles when changing this setting so UBT reevaluates the module rules.
        string RequestedInsightsLevel = System.Environment.GetEnvironmentVariable("NEXUSGOAP_INSIGHTS") ?? "0";
        string InsightsLevel = Target.Configuration != UnrealTargetConfiguration.Shipping
            && (RequestedInsightsLevel == "1" || RequestedInsightsLevel == "2")
            ? RequestedInsightsLevel
            : "0";
        PrivateDefinitions.Add("NEXUSGOAP_INSIGHTS=" + InsightsLevel);
    }
}
