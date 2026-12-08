using UnrealBuildTool;

public class NexusStimulusBus : ModuleRules
{
    public NexusStimulusBus(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        bEnableExceptions = true;
        PrivateDependencyModuleNames.Add("Core");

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
