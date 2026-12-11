using UnrealBuildTool;

public class NexusReservations : ModuleRules
{
    public NexusReservations(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.Add("NexusRuntimeSupport");

        // Use -NoUBTMakefiles when changing profiling settings.
        bool Insights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSRESERVATIONS_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSRESERVATIONS_INSIGHTS=" + (Insights ? "1" : "0"));
    }
}
