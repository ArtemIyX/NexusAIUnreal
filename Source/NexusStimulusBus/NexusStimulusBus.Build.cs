using UnrealBuildTool;

public class NexusStimulusBus : ModuleRules
{
    public NexusStimulusBus(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("Core");

        // Use -NoUBTMakefiles when changing this setting.
        bool EnableInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSSTIMULUSBUS_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSSTIMULUSBUS_INSIGHTS=" + (EnableInsights ? "1" : "0"));

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSSTIMULUSBUS_SHARED=1");
            PrivateDefinitions.Add("NEXUSSTIMULUSBUS_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSSTIMULUSBUS_STATIC=1");
        }
    }
}
