using UnrealBuildTool;

public class NexusVision : ModuleRules
{
    public NexusVision(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.Add("NexusFoliage");
        PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private", "Vision"));

        // Use -NoUBTMakefiles when changing this setting.
        bool EnableInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSVISION_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSVISION_INSIGHTS=" + (EnableInsights ? "1" : "0"));

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSVISION_SHARED=1");
            PrivateDefinitions.Add("NEXUSVISION_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSVISION_STATIC=1");
        }
    }
}
