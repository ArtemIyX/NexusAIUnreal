using UnrealBuildTool;

public class NexusHearing : ModuleRules
{
    public NexusHearing(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        bEnableExceptions = true;
        PrivateDependencyModuleNames.Add("Core");

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSHEARING_SHARED=1");
            PrivateDefinitions.Add("NEXUSHEARING_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSHEARING_STATIC=1");
        }
    }
}
