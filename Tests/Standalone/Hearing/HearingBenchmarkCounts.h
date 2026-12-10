#pragma once

#include "HearingBenchmarkReceptionCounts.h"
#include "HearingEvaluationStats.h"
#include "HearingQueryStats.h"

namespace Nexus::Hearing::Tests
{
struct FHearingBenchmarkCounts
{
	FHearingQueryStats Queries;
	FHearingEvaluationStats Evaluations;
	FHearingBenchmarkReceptionCounts Reception;
	std::uint64_t Sounds = 0;
	std::uint64_t BudgetRejectedFrames = 0;
	std::uint64_t Checksum = 0;
	std::uint64_t ThresholdDisagreements = 0;
	std::uint64_t OcclusionDisagreements = 0;
	double MaxReceivedErrorDb = 0.0;
};
}
