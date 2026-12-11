using UnrealBuildTool;

public class NexusAttention : ModuleRules
{
    public NexusAttention(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("Core");

        // Use -NoUBTMakefiles when changing this setting.
        bool EnableInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSATTENTION_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSATTENTION_INSIGHTS=" + (EnableInsights ? "1" : "0"));

        bool EnableDetails = EnableInsights
            && System.Environment.GetEnvironmentVariable("NEXUSATTENTION_INSIGHTS_DETAIL") == "1";
        PrivateDefinitions.Add("NEXUSATTENTION_INSIGHTS_DETAIL=" + (EnableDetails ? "1" : "0"));

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSATTENTION_SHARED=1");
            PrivateDefinitions.Add("NEXUSATTENTION_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSATTENTION_STATIC=1");
        }
    }
}
