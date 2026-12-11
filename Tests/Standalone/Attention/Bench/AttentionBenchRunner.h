#pragma once

#include "AttentionBenchCase.h"
#include "AttentionBenchCounters.h"
#include "AttentionBenchTimings.h"
#include "Attention/Attention.h"
#include "Attention/AttentionListener.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <array>
#include <memory>
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <vector>

namespace Nexus::Attention::Tests
{
class FAttentionBenchRunner
{
public:
	[[nodiscard]] static bool Run(const FAttentionBenchCase& Case);

private:
	static constexpr FAttentionTimeUs TickUs = 16'667;
	static constexpr FAttentionTimeUs LateOffsetUs = 5'000;
	static constexpr std::size_t NearLaneCapacity = 16;
	static constexpr std::size_t MaxLaneCapacity = 64;
	static constexpr std::uint64_t DigestPrime = 1099511628211ULL;

	[[nodiscard]] bool Prepare(const FAttentionBenchCase& Case);
	[[nodiscard]] bool RunSample(const FAttentionBenchCase& Case, std::size_t Sample);
	void MakeInputs(const FAttentionBenchCase& Case, std::size_t Sample) noexcept;
	[[nodiscard]] bool Score(const FAttentionBenchCase& Case) noexcept;
	[[nodiscard]] bool Submit(const FAttentionBenchCase& Case) noexcept;
	void ExerciseQueuePushes(const FAttentionBenchCase& Case) noexcept;
	[[nodiscard]] bool Release(FAttentionTimeUs NowUs) noexcept;
	void Collect(const FAttentionBenchCase& Case) noexcept;
	void Report(const FAttentionBenchCase& Case) const;
	void AddDigest(std::uint64_t Value) noexcept;
	void DigestReleased(const FAttentionReflex& Record) noexcept;
	void DigestReleased(const FAttentionCognitive& Record) noexcept;

	[[nodiscard]] static double ElapsedUs(FAttentionBenchTimings::FClock::time_point Start) noexcept;
	[[nodiscard]] static std::size_t ReflexCapacity(const FAttentionBenchCase& Case, bool bIsNear) noexcept;
	[[nodiscard]] static std::size_t CognitiveCapacity(const FAttentionBenchCase& Case, bool bIsNear) noexcept;
	static void ReportStage(const char* Workload, const char* Stage, FAttentionBenchTimings::FSamples Samples);

	FAttention Attention;
	std::unique_ptr<FAttentionListener[]> Listeners;
	std::vector<FAttentionSnapshot> Snapshots;
	std::vector<FAttentionCue> Cues;
	std::vector<FAttentionScore> Scores;
	std::vector<FAttentionResult> Submitted;
	std::vector<FAttentionResult> Released;
	std::vector<std::array<FAttentionReflex, MaxLaneCapacity>> ReflexOutputs;
	std::vector<std::array<FAttentionCognitive, MaxLaneCapacity>> CognitiveOutputs;
	RuntimeSupport::FBuffer<FAttentionReflex> IsolatedReflex;
	RuntimeSupport::FBuffer<FAttentionCognitive> IsolatedCognitive;
	RuntimeSupport::FBuffer<std::size_t> IsolatedReflexIndex;
	RuntimeSupport::FBuffer<std::size_t> IsolatedCognitiveIndex;
	FAttentionBenchTimings Timings;
	FAttentionBenchCounters Counters;
};
}
