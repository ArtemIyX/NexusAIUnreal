#pragma once

#include "Utility/UtilityFitApplyStatus.h"
#include "Utility/UtilityFitResult.h"

class UNexusUtilityProfile;
class UNexusUtilityFixtureSet;

namespace Nexus::Utility
{
class NEXUSAIEDITOR_API FUtilityWeightFitter
{
public:
	static constexpr int32 MaxSets = 8;
	static constexpr int32 MaxScenarios = 64;
	static constexpr int32 MaxConstraints = 8192;
	static constexpr int64 MaxSteps = 8'000'000;

	// Game thread. Fit reads authoring and fixture data and never modifies either.
	[[nodiscard]] static FUtilityFitResult Fit(const UNexusUtilityProfile& Profile,
		TConstArrayView<const UNexusUtilityFixtureSet*> Sets, int64 StepLimit = MaxSteps);

	// Checks the same source assets and reruns the verified candidate before changing the profile.
	[[nodiscard]] static EUtilityFitApplyStatus Apply(UNexusUtilityProfile& Profile,
		TConstArrayView<const UNexusUtilityFixtureSet*> Sets, const FUtilityFitResult& Proposal);
};
}
