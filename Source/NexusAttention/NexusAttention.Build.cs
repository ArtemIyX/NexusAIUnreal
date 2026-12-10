using UnrealBuildTool;

public class NexusAttention : ModuleRules
{
    public NexusAttention(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        bEnableExceptions = true;
        PrivateDependencyModuleNames.Add("Core");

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
