#pragma once

#include "Utility/Data/Structs/UtilityValidationFailure.h"

#include <optional>

namespace Nexus::Utility
{
struct FUtilityCandidate;
struct FUtilityCommitment;
struct FUtilityConsideration;
struct FUtilityRequest;

class FUtilityRequestValidator
{
public:
	[[nodiscard]] static std::optional<FUtilityValidationFailure> Validate(const FUtilityRequest& Request);
	[[nodiscard]] static std::optional<FUtilityValidationFailure> ValidateCommitment(
		const FUtilityCommitment* Commitment);

private:
	[[nodiscard]] static std::optional<FUtilityValidationFailure> ValidateBuckets(const FUtilityRequest& Request);
	[[nodiscard]] static std::optional<FUtilityValidationFailure> ValidateCandidates(const FUtilityRequest& Request);
	[[nodiscard]] static std::optional<FUtilityValidationFailure> ValidateConsiderations(
		const FUtilityCandidate& Candidate, FUtilityIndex CandidateIndex);
	[[nodiscard]] static std::optional<FUtilityValidationFailure> ValidateConsideration(
		const FUtilityConsideration& Consideration, FUtilityIndex CandidateIndex, FUtilityIndex ConsiderationIndex);
};
}
