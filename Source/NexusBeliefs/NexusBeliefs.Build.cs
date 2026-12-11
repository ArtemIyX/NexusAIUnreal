using UnrealBuildTool;

public class NexusBeliefs : ModuleRules
{
    public NexusBeliefs(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");
        PrivateDependencyModuleNames.Add("Core");

        if (Target.LinkType == TargetLinkType.Modular)
        {
            PublicDefinitions.Add("NEXUSBELIEFS_SHARED=1");
            PrivateDefinitions.Add("NEXUSBELIEFS_EXPORTS=1");
        }
        else
        {
            PublicDefinitions.Add("NEXUSBELIEFS_STATIC=1");
        }
    }
}
