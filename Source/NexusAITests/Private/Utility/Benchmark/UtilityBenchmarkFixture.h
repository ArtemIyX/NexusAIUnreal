#pragma once

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"
#include "Utility/Data/Structs/UtilityResult.h"

#include <array>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
class FUtilityBenchmarkFixture
{
public:
	static constexpr FUtilityIndex CandidateCount = 20;
	static constexpr FUtilityIndex ConsiderationCount = 4;
	static constexpr FUtilityIndex CurveSampleCount = 64;
	static constexpr FUtilityIndex EvaluationsPerBatch = 1000;

	FUtilityBenchmarkFixture(FUtilityIndex AgentCount, bool bUsesSampledCurves, bool bHasDiagnostics);
	FUtilityBenchmarkFixture(const FUtilityBenchmarkFixture&) = delete;
	FUtilityBenchmarkFixture& operator=(const FUtilityBenchmarkFixture&) = delete;

	[[nodiscard]] FUtilityResult EvaluateAgent(FUtilityIndex AgentIndex) const;
	[[nodiscard]] FUtilityIndex EvaluateBatch() const;
	[[nodiscard]] std::span<const FUtilityRequest> GetRequests() const { return Requests; }

private:
	void InitializeAgent(FUtilityIndex AgentIndex, bool bUsesSampledCurves, bool bHasDiagnostics);
	void InitializeCandidate(FUtilityIndex AgentIndex, FUtilityIndex CandidateIndex, bool bUsesSampledCurves);

	std::array<FUtilityBucket, 3> Buckets{{{3, 0.02}, {2, 0.04}, {1, 0.0}}};
	std::array<FUtilityValue, CurveSampleCount> CurveSamples;
	std::vector<FUtilityCandidate> Candidates;
	std::vector<FUtilityConsideration> Considerations;
	std::vector<FUtilityCandidateDiagnostic> Diagnostics;
	std::vector<FUtilityRequest> Requests;
};
}

#endif
