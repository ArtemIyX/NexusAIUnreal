using UnrealBuildTool;

public class NexusConditionVM : ModuleRules
{
    public NexusConditionVM(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivatePCHHeaderFile = "Private/NexusConditionVMPch.h";
        CppStandard = CppStandardVersion.Cpp20;
        FPSemantics = FPSemanticsMode.Precise;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusBlackboard");
    }
}
