using UnrealBuildTool;

public class NexusFoliage : ModuleRules
{
    public NexusFoliage(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("Core");
        PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private", "Foliage"));

        bool EnableInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSFOLIAGE_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSFOLIAGE_INSIGHTS=" + (EnableInsights ? "1" : "0"));
        bool EnableDetailedInsights = EnableInsights
            && System.Environment.GetEnvironmentVariable("NEXUSFOLIAGE_DETAILED_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSFOLIAGE_DETAILED_INSIGHTS=" + (EnableDetailedInsights ? "1" : "0"));

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSFOLIAGE_SHARED=1");
            PrivateDefinitions.Add("NEXUSFOLIAGE_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSFOLIAGE_STATIC=1");
        }
    }
}
