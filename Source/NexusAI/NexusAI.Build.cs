// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class NexusAI : ModuleRules
{
	public NexusAI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;
		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"NexusUtility",
				"NexusSpatial",
				"NexusBeliefs",
				"NexusVision",
				"NexusAttention",
				"NexusFoliage",
				"NexusRuntimeSupport",
				"NexusAIRuntime",
				"NexusAITransport",
				// ... add other public dependencies that you statically link with here ...
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"NexusBlackboard",
				"NexusConditionVM",
				"NexusHFSM",
				"NexusScheduler",
				"Slate",
				"SlateCore",
				// ... add private dependencies that you statically link with here ...	
			}
			);
		
		
		PrivateDependencyModuleNames.Add("NexusHearing");
		PrivateDependencyModuleNames.Add("NavigationSystem");

		bool EnableBeliefInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
			&& System.Environment.GetEnvironmentVariable("NEXUSBELIEFS_INSIGHTS") == "1";
		PrivateDefinitions.Add("NEXUSBELIEFS_INSIGHTS=" + (EnableBeliefInsights ? "1" : "0"));

		bool EnableUtilityInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
			&& System.Environment.GetEnvironmentVariable("NEXUSUTILITY_INSIGHTS") == "1";
		PrivateDefinitions.Add("NEXUSUTILITY_INSIGHTS=" + (EnableUtilityInsights ? "1" : "0"));

		bool EnableSpatialInsights = Target.Configuration != UnrealTargetConfiguration.Shipping
			&& System.Environment.GetEnvironmentVariable("NEXUSSPATIAL_INSIGHTS") == "1";
		PrivateDefinitions.Add("NEXUSSPATIAL_INSIGHTS=" + (EnableSpatialInsights ? "1" : "0"));

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
