#include "AttentionBenchRunner.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace Nexus::Attention::Tests
{
void FAttentionBenchRunner::ReportStage(
	const char* const Workload, const char* const Stage, FAttentionBenchTimings::FSamples Samples)
{
	std::sort(Samples.begin(), Samples.end());
	constexpr std::size_t Count = FAttentionBenchTimings::SampleCount;
	constexpr std::size_t Percent = 100;
	constexpr std::size_t P50 = (Count * 50 + Percent - 1) / Percent - 1;
	constexpr std::size_t P95 = (Count * 95 + Percent - 1) / Percent - 1;
	constexpr std::size_t P99 = (Count * 99 + Percent - 1) / Percent - 1;
	std::printf("timing,%s,%s,%zu,%.3f,%.3f,%.3f,%.3f\n", Workload, Stage, Count, Samples[P50], Samples[P95],
		Samples[P99], Samples.back());
}

void FAttentionBenchRunner::Report(const FAttentionBenchCase& Case) const
{
	ReportStage(Case.Name, "fixture_inputs", Timings.InputFixture);
	ReportStage(Case.Name, "unhabituated_score_only", Timings.ScoreOnly);
	ReportStage(Case.Name, "submit_with_scoring_habituation_admission_and_push", Timings.SubmitInclusive);
	ReportStage(Case.Name, "isolated_prescored_queue_push", Timings.QueuePushOnly);
	ReportStage(Case.Name, "release_both_lanes", Timings.Release);
	std::printf("workload,%s,near=%zu,far=%zu,cues_per_listener=%zu,near_reflex_cap=%zu,near_cognitive_cap=%zu,"
				"far_reflex_cap=%zu,far_cognitive_cap=%zu,prepare_us=%.3f,near_bytes=%zu,far_bytes=%zu,"
				"post_prepare_allocations=%zu,offered=%zu,inbox_dropped=%zu,late_inputs=%zu,late_releases=%zu,"
				"reflex_dropped=%zu,reflex_replaced=%zu,reflex_released=%zu,reflex_deferred_sum=%zu,"
				"cognitive_dropped=%zu,cognitive_replaced=%zu,cognitive_released=%zu,cognitive_deferred_sum=%zu,"
				"digest=%" PRIu64 "\n",
		Case.Name, Case.NearCount, Case.FarCount, Case.CueCount, ReflexCapacity(Case, true),
		CognitiveCapacity(Case, true), ReflexCapacity(Case, false), CognitiveCapacity(Case, false), Timings.PrepareUs,
		Counters.NearBytesPerListener, Counters.FarBytesPerListener, Counters.Allocations, Counters.Offered,
		Counters.InboxDropped, Counters.LateInputs, Counters.LateReleases, Counters.ReflexDropped,
		Counters.ReflexReplaced, Counters.ReflexReleased, Counters.ReflexDeferred, Counters.CognitiveDropped,
		Counters.CognitiveReplaced, Counters.CognitiveReleased, Counters.CognitiveDeferred, Counters.Digest);
}
}
