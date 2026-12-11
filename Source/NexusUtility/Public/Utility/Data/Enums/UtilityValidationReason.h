#pragma once

namespace Nexus::Utility
{
enum class EUtilityValidationReason
{
	DiagnosticsLength,
	BucketRankOrder,
	BucketThreshold,
	InertiaBonus,
	SwitchMargin,
	CandidateKeyOrder,
	BucketIndex,
	Weight,
	ConsiderationCount,
	ConsiderationBounds,
	CurveSampleCount,
	CurveSampleValue,
	PreparedProfileMissing,
	PreparedCandidateCount,
	PreparedValueCount,
	PreparedBucketLimit,
	PreparedCandidateLimit,
	PreparedCurveSampleLimit,
	PreparedByteLimit,
	PreparedAllocationFailure,
};
}
