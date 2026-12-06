using UnrealBuildTool;

public class NexusReservationsConsumer : ModuleRules
{
    public NexusReservationsConsumer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "NexusReservations" });
    }
}
