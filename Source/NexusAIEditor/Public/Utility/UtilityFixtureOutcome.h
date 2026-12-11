#pragma once

#include "CoreTypes.h"

namespace Nexus::Utility
{
enum class EUtilityFixtureOutcome : uint8
{
	Passed,
	InvalidSet,
	InvalidFixture,
	InvalidProfile,
	InvalidFact,
	InvalidTarget,
	InvalidExpectation,
	ExpectationUnavailable,
	WinnerMismatch,
	OrderMismatch,
	Tie,
	Margin,
};
}
