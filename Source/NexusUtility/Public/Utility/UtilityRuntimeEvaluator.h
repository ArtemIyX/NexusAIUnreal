#pragma once

#include "Utility/UtilityRuntimeInput.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "Utility/UtilityRuntimeResult.h"
#include "Utility/UtilityRuntimeRow.h"
#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityCommitment.h"

namespace Nexus::Utility
{
class NEXUSUTILITY_API FUtilityRuntimeEvaluator
{
public:
	static constexpr FUtilityIndex MaxTargets = 4;
	static constexpr FUtilityIndex MaxRows = FUtilityProfileLimits::MaxOptions * MaxTargets;

	// An evaluator's scratch is serialized by its caller. Diagnostic views are valid until the next evaluation.
	[[nodiscard]] FUtilityProfileError Evaluate(const FUtilityRuntimeProfile& Profile, const FUtilityRuntimeInput& Input,
		FUtilityRuntimeResult& Out, bool bExplain = false) noexcept;

	[[nodiscard]] std::span<const FUtilityRuntimeRow> GetRows() const noexcept { return std::span{Rows}.first(RowCount); }
	[[nodiscard]] std::span<const FUtilityCandidateDiagnostic> GetDiagnostics() const noexcept
	{
		return std::span{Diagnostics}.first(DiagnosticCount);
	}

private:
	[[nodiscard]] FUtilityProfileError CheckInput(const FUtilityCookedProfile& Cooked, const FUtilityRuntimeInput& Input) const;
	[[nodiscard]] FUtilityProfileError BuildRows(const FUtilityRuntimeProfile& Profile, const FUtilityRuntimeInput& Input);
	void AddRow(const FUtilityCookedProfile& Cooked, const FUtilityRuntimeInput& Input, FUtilityIndex OptionIndex,
		const FUtilityRuntimeTarget* Target, EUtilityRejection Rejection);
	[[nodiscard]] static std::optional<double> ReadValue(const FUtilityCookedProfile& Cooked,
		const FUtilityProfileFact& Fact, const FUtilityRuntimeInput& Input, const FUtilityRuntimeTarget* Target) noexcept;
	[[nodiscard]] std::optional<FUtilityCommitment> ResolveCommitment(const FUtilityCookedProfile& Cooked,
		const FUtilityRuntimeInput& Input) const noexcept;

	std::array<FUtilityBucket, FUtilityProfileLimits::MaxBuckets> Buckets;
	std::array<FUtilityCandidate, MaxRows> Candidates;
	std::array<FUtilityCandidateState, MaxRows> CandidateStates;
	std::array<FUtilityValue, MaxRows * FUtilityProfileLimits::MaxConsiderations> Values;
	std::array<FUtilityRuntimeRow, MaxRows> Rows;
	std::array<FUtilityCandidateDiagnostic, MaxRows> Diagnostics;
	std::array<FUtilityConsideration, MaxRows * FUtilityProfileLimits::MaxConsiderations> Considerations;
	FUtilityIndex RowCount = 0;
	FUtilityIndex ConsiderationCount = 0;
	FUtilityIndex DiagnosticCount = 0;
};
}
