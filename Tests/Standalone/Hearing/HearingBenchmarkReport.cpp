#include "HearingBenchmarkVariant.h"

#include "Hearing/Hearing.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <numeric>

namespace Nexus::Hearing::Tests
{
bool FHearingBenchmarkVariant::IsUnmeasured(const double Value) noexcept
{
	return Value == Unmeasured;
}

double FHearingBenchmarkVariant::Percentile(const std::span<const double> Sorted, const std::size_t Rank) noexcept
{
	constexpr std::size_t PercentBase = 100;
	return Sorted.empty() ? 0.0 : Sorted[(Sorted.size() * Rank + PercentBase - 1) / PercentBase - 1];
}

void FHearingBenchmarkVariant::Report(const std::string_view Scene, const double CellSizeM) const
{
	constexpr std::array<const char*, Stages> Names{"terrain-bake", "listener-bake", "terrain-index", "query",
		"propagate", "queue-push", "queue-release", "snapshot-select", "reception-evaluate", "pipeline-total"};
	const FHearingQueryStats& Query = Totals.Queries;
	const FHearingEvaluationStats& Eval = Totals.Evaluations;
	for (std::size_t Stage = 0; Stage < Stages; ++Stage)
	{
		FTimes Sorted = Times[Stage];
		const FTimes::iterator End = std::remove_if(Sorted.begin(), Sorted.end(), IsUnmeasured);
		std::sort(Sorted.begin(), End);
		const std::span<const double> Measured(Sorted.begin(), End);
		const double Mean =
			Measured.empty() ? 0.0 : std::accumulate(Measured.begin(), Measured.end(), 0.0) / Measured.size();
		const double Peak = Measured.empty() ? 0.0 : Measured.back();
		std::printf("%.*s,%.0f,%.*s,%s,%zu,%.4f,%.4f,%.4f,%.4f,%.4f,%zu,", static_cast<int>(Scene.size()), Scene.data(),
			CellSizeM, static_cast<int>(Label.size()), Label.data(), Names[Stage], Measured.size(), Mean,
			Percentile(Measured, 50), Percentile(Measured, 95), Percentile(Measured, 99), Peak,
			Snapshot.GetListeners().size());
		std::printf("%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",0,0,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
					",",
			Totals.Sounds, Query.EligiblePairs, Eval.Evaluated, Query.BudgetRejectedPairs, Totals.BudgetRejectedFrames,
			Query.ExactRangeChecks, Query.BucketsChecked, Query.BucketsCulled);
		std::printf("%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
					",%" PRIu64 ",",
			Query.CategoryLookups + Eval.CategoryLookups, Eval.TerrainLookups, Eval.Certified, Eval.Blocked,
			Eval.Missing, Eval.Fallback, Eval.Invalid, Eval.Produced, Query.OutOfRangePairs);
		std::printf("%zu,%zu,%zu,%zu,%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.4f,",
			Terrain.GetStoredProfileCount(), Terrain.GetStoredBytes(), Snapshot.GetStoredBytes(), Host.GetStoredBytes(),
			Results.capacity() * sizeof(FHearingPropagationResult), LookupHash, Totals.Checksum,
			Totals.ThresholdDisagreements, Totals.OcclusionDisagreements, Totals.MaxReceivedErrorDb);
		const std::uint64_t Invocations = Stage == static_cast<std::size_t>(EHearingBenchmarkStage::QueueRelease)
											? Totals.Reception.Releases
											: Measured.size();
		std::printf("frame-isolated,%" PRIu64 ",%" PRIu64 ",", FHearingBenchmarkClock::TicksPerSecond, Invocations);
		ReportReceptionCounters();
	}
}

void FHearingBenchmarkVariant::ReportReceptionCounters() const
{
	const FHearingBenchmarkReceptionCounts& Stats = Totals.Reception;
	std::printf(
		"%u,%zu,%zu,", Reception.GetQueueCapacity(), Reception.GetConfiguredQueueBytes(), Reception.GetScratchBytes());
	std::printf("%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%zu,", Stats.QueuePushes,
		Stats.QueuePushed, Stats.Releases, Stats.Ready, Stats.Stale, Stats.QueueOverflows, Stats.PeakDepth);
	std::printf("%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",", Stats.Heard,
		Stats.Masked, Stats.EnvironmentFallback, Stats.InvalidPropagation, Stats.NotArrived, Stats.InvalidSnapshot,
		Stats.MissingEnvironment);
	std::printf(
		"%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",", Stats.HeardComparisons, Stats.HeardDisagreements, Stats.Checksum);
	const char* const Range =
		bUseVectorRange ? (FHearing::HasNativeRangeBatch() ? "x64-sse2" : "scalar-batch") : "scalar";
	std::printf(
		"%s,%" PRIu64 ",%" PRIu64 "\n", Range, Totals.Queries.RangeBatchCalls, Totals.Queries.NativeRangePositions);
}
} // namespace Nexus::Hearing::Tests
