#pragma once

#include "Utility/UtilityFixtureResult.h"

namespace Nexus::Utility
{
struct FUtilityFixtureReport
{
	int32 SetId = 0;
	std::uint32_t ProfileId = 0;
	EUtilityFixtureOutcome Outcome = EUtilityFixtureOutcome::Passed;
	FUtilityProfileError Error;
	TArray<FUtilityFixtureResult> Fixtures;
};
}
