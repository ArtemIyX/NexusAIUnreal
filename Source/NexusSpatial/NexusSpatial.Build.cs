using UnrealBuildTool;

public class NexusSpatial : ModuleRules
{
    public NexusSpatial(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("Core");
        PublicDependencyModuleNames.Add("NexusRuntimeSupport");

        bool EnableSpatialInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
            && System.Environment.GetEnvironmentVariable("NEXUSSPATIAL_INSIGHTS") == "1";
        PrivateDefinitions.Add("NEXUSSPATIAL_INSIGHTS=" + (EnableSpatialInsights ? "1" : "0"));
    }
}
