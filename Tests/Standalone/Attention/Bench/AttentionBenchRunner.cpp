#include "AttentionBenchRunner.h"

#include "AttentionAllocationProbe.h"
#include "AttentionFixture.h"

#include <array>
#include <cstdio>

namespace Nexus::Attention::Tests
{
bool FAttentionBenchRunner::Run(const FAttentionBenchCase& Case)
{
	FAttentionBenchRunner Runner;
	const FAttentionBenchTimings::FClock::time_point Start = FAttentionBenchTimings::FClock::now();
	if (!Runner.Prepare(Case))
	{
		std::fprintf(stderr, "benchmark preparation failed: %s\n", Case.Name);
		return false;
	}
	Runner.Timings.PrepareUs = ElapsedUs(Start);
	const std::size_t AfterPrepare = FAttentionAllocationProbe::GetCount();
	for (std::size_t Sample = 0; Sample < FAttentionBenchTimings::SampleCount; ++Sample)
	{
		if (!Runner.RunSample(Case, Sample))
		{
			std::fprintf(stderr, "benchmark runtime failed: %s sample %zu\n", Case.Name, Sample);
			return false;
		}
	}
	Runner.Counters.Allocations = FAttentionAllocationProbe::GetCount() - AfterPrepare;
	for (std::size_t Index = 0; Index < Runner.Snapshots.size(); ++Index)
	{
		Runner.AddDigest(Runner.Listeners[Index].GetStateDigest());
	}
	Runner.Report(Case);
	return Runner.Counters.Allocations == 0;
}

bool FAttentionBenchRunner::Prepare(const FAttentionBenchCase& Case)
{
	const std::array<FAttentionCategory, 3> Categories = FAttentionFixture::Categories();
	if (Attention.Prepare(FAttentionFixture::Profile(Categories)) != EAttentionStatus::Ok)
	{
		return false;
	}
	const std::size_t Count = Case.NearCount + Case.FarCount;
	Listeners = std::make_unique<FAttentionListener[]>(Count);
	Snapshots.resize(Count);
	Cues.resize(Count * Case.CueCount);
	Scores.resize(Cues.size());
	Submitted.resize(Count);
	Released.resize(Count);
	ReflexOutputs.resize(Count);
	CognitiveOutputs.resize(Count);
	if (!IsolatedReflex.TryReserve(MaxLaneCapacity) || !IsolatedCognitive.TryReserve(MaxLaneCapacity)
		|| !IsolatedReflexIndex.TryReserve(MaxLaneCapacity) || !IsolatedCognitiveIndex.TryReserve(MaxLaneCapacity))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const bool bIsNear = Index < Case.NearCount;
		const FAttentionListenerKey Listener{Index + 1U, 1};
		const FAttentionListenerConfig Config{
			Listener, Case.CueCount, ReflexCapacity(Case, bIsNear), CognitiveCapacity(Case, bIsNear)};
		if (Listeners[Index].Prepare(Attention, Config).Status != EAttentionStatus::Ok)
		{
			return false;
		}
		if (bIsNear)
		{
			Counters.NearBytesPerListener = Listeners[Index].GetReservedBytes();
		}
		else
		{
			Counters.FarBytesPerListener = Listeners[Index].GetReservedBytes();
		}
		Snapshots[Index].Binding = {Listener, Attention.GetRevision()};
		Snapshots[Index].Tier = bIsNear ? EAttentionTier::Near : EAttentionTier::Far;
	}
	return true;
}

bool FAttentionBenchRunner::RunSample(const FAttentionBenchCase& Case, const std::size_t Sample)
{
	using FClock = FAttentionBenchTimings::FClock;
	FClock::time_point Started = FClock::now();
	MakeInputs(Case, Sample);
	Timings.InputFixture[Sample] = ElapsedUs(Started);
	Started = FClock::now();
	const bool bIsScored = Score(Case);
	Timings.ScoreOnly[Sample] = ElapsedUs(Started);
	if (!bIsScored)
	{
		return false;
	}
	Started = FClock::now();
	ExerciseQueuePushes(Case);
	Timings.QueuePushOnly[Sample] = ElapsedUs(Started);
	Started = FClock::now();
	const bool bIsSubmitted = Submit(Case);
	Timings.SubmitInclusive[Sample] = ElapsedUs(Started);
	if (!bIsSubmitted)
	{
		return false;
	}
	Started = FClock::now();
	const bool bIsReleased = Release(Sample * TickUs);
	Timings.Release[Sample] = ElapsedUs(Started);
	if (bIsReleased)
	{
		Collect(Case);
	}
	return bIsReleased;
}

std::size_t FAttentionBenchRunner::ReflexCapacity(const FAttentionBenchCase& Case, const bool bIsNear) noexcept
{
	const std::size_t Capacity = Case.LaneCapacity != 0 ? Case.LaneCapacity : NearLaneCapacity;
	return bIsNear ? Capacity : 0U;
}

std::size_t FAttentionBenchRunner::CognitiveCapacity(const FAttentionBenchCase& Case, const bool bIsNear) noexcept
{
	constexpr std::size_t FarCapacity = 4;
	return Case.LaneCapacity != 0 ? Case.LaneCapacity : (bIsNear ? NearLaneCapacity : FarCapacity);
}

double FAttentionBenchRunner::ElapsedUs(const FAttentionBenchTimings::FClock::time_point Start) noexcept
{
	return std::chrono::duration<double, std::micro>(FAttentionBenchTimings::FClock::now() - Start).count();
}
}
