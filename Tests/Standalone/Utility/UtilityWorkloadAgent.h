#pragma once

#include "UtilityWorkloadProfile.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityPreparedInput.h"
#include "Utility/Data/Structs/UtilityRequest.h"

namespace Nexus::Utility::Tests
{
class FUtilityWorkloadAgent
{
public:
	void Initialize(const FUtilityWorkloadProfile& Profile, FUtilityIndex Ordinal, bool bIsReplay) noexcept;

	[[nodiscard]] FUtilityRequest Direct(const FUtilityWorkloadProfile& Profile, bool bUseDiagnostics) noexcept;
	[[nodiscard]] FUtilityPreparedInput Prepared(bool bUseDiagnostics) noexcept;
	[[nodiscard]] std::span<const FUtilityCandidateDiagnostic> ReadDiagnostics() const noexcept { return Diagnostics; }

private:
	void SetCandidate(const FUtilityWorkloadProfile& Profile, FUtilityIndex Index, FUtilityIndex Ordinal,
		bool bIsReplay) noexcept;

	std::array<FUtilityCandidate, FUtilityWorkloadProfile::CandidateCount> Candidates{};
	std::array<FUtilityCandidateState, FUtilityWorkloadProfile::CandidateCount> States{};
	std::array<FUtilityConsideration, FUtilityWorkloadProfile::ValueCount> Considerations{};
	std::array<FUtilityValue, FUtilityWorkloadProfile::ValueCount> Values{};
	std::array<FUtilityCandidateDiagnostic, FUtilityWorkloadProfile::CandidateCount> Diagnostics{};
	std::optional<FUtilityCommitment> Commitment;
	FUtilityIndex ValueCount = 0;
};
}
