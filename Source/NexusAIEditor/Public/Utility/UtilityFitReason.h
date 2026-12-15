#pragma once

#include "CoreTypes.h"

namespace Nexus::Utility
{
enum class EUtilityFitReason : uint8
{
	None,
	InvalidProfile,
	InvalidSet,
	InvalidFixture,
	MissingCandidate,
	GateOrMissingInput,
	Cooldown,
	ZeroCoefficient,
	LockedZero,
	RankOrder,
	Threshold,
	Commitment,
	ScoreMargin,
	ConflictingConstraints,
	WorkLimit,
	RuntimeVerification,
	AllocationFailure,
};
}
