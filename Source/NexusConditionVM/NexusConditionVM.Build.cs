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
        PrivateDependencyModuleNames.Add("NexusRuntimeSupport");
        PublicDependencyModuleNames.Add("NexusBlackboard");

        // Use -NoUBTMakefiles when changing profiling or batch backend settings.
        string RequestedInsights = System.Environment.GetEnvironmentVariable("NEXUSCONDITIONVM_INSIGHTS") ?? "0";
        string Insights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && (RequestedInsights == "1" || RequestedInsights == "2")
            ? RequestedInsights : "0";
        string RequestedBatchMode = System.Environment.GetEnvironmentVariable("NEXUSCONDITIONVM_BATCH_MODE") ?? "2";
        string BatchMode = RequestedBatchMode == "0" || RequestedBatchMode == "1" ? RequestedBatchMode : "2";
        PrivateDefinitions.Add("NEXUSCONDITIONVM_INSIGHTS=" + Insights);
        PrivateDefinitions.Add("NEXUSCONDITIONVM_BATCH_MODE=" + BatchMode);
    }
}
