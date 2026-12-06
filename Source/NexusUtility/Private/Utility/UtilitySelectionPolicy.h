#pragma once

namespace Nexus::Utility
{
struct FUtilityCommitment;
struct FUtilitySelection;
enum class EUtilitySelectionReason;

class FUtilitySelectionPolicy
{
public:
	[[nodiscard]] static bool IsBetter(const FUtilitySelection& Candidate, const FUtilitySelection& CurrentBest);
	[[nodiscard]] static FUtilitySelection ApplyCommitment(
		const FUtilitySelection& Best, const FUtilitySelection& Incumbent, const FUtilityCommitment& Commitment);

private:
	[[nodiscard]] static FUtilitySelection WithReason(
		const FUtilitySelection& Selection, EUtilitySelectionReason Reason);
};
}
