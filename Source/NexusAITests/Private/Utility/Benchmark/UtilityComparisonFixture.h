#pragma once

#include "UtilityBenchmarkFixture.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"

#if WITH_DEV_AUTOMATION_TESTS

class FAutomationTestBase;

namespace Nexus::Utility::Tests
{
class FUtilityComparisonFixture
{
public:
	explicit FUtilityComparisonFixture(const FUtilityBenchmarkFixture& Reference);

	[[nodiscard]] bool CheckParity(FAutomationTestBase& Test) const;
	[[nodiscard]] FUtilityIndex MeasureScalarBatch() const;
	[[nodiscard]] FUtilityIndex MeasureSimdBatch();

private:
	void InitializeAgent(const FUtilityRequest& Request, FUtilityIndex AgentIndex);
	[[nodiscard]] bool CompareAgent(
		FAutomationTestBase& Test, FUtilityIndex AgentIndex, const FUtilityResult& SimdResult) const;
	[[nodiscard]] static bool Matches(const FUtilityResult& Expected, const FUtilityResult& Actual);

	const FUtilityBenchmarkFixture& Reference;
	std::vector<FUtilityCandidateState> Candidates;
	std::vector<FUtilityValue> Values;
	std::vector<FUtilityCandidateDiagnostic> Diagnostics;
	std::vector<FUtilityPreparedInput> Inputs;
	std::vector<FUtilityResult> SimdResults;
	FUtilityPreparedProfile Profile;
	std::optional<FUtilityValidationFailure> PrepareFailure;
};
}
#endif
