using UnrealBuildTool;

public class NexusFoliage : ModuleRules
{
    public NexusFoliage(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        bEnableExceptions = true;
        PrivateDependencyModuleNames.Add("Core");
        PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private", "Foliage"));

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
