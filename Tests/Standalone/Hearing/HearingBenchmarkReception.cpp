#include "HearingBenchmarkReception.h"

#include "Hearing/Reception/HearingReception.h"

namespace Nexus::Hearing::Tests
{
void FHearingBenchmarkReception::Prepare(const FHearingCount InCapacity)
{
	Queue.Prepare(InCapacity);
	Capacity = InCapacity;
	Arrivals.resize(InCapacity);
	Batches.reserve(InCapacity);
	Snapshots.resize(InCapacity);
	Results.resize(InCapacity);
}

void FHearingBenchmarkReception::BeginFrame() noexcept
{
	ReadyCount = 0;
	Pushed = 0;
	Releases = 0;
	Stale = 0;
	bIsEnqueued = false;
	Batches.clear();
}

bool FHearingBenchmarkReception::Enqueue(
	const std::span<const FHearingWork> Work, const std::span<const FHearingPropagationResult> Propagations) noexcept
{
	if (Queue.GetSize() != 0 || Queue.Push(Work, Propagations) != EHearingFixtureStatus::Ok)
	{
		return false;
	}
	Pushed = Queue.GetSize();
	bIsEnqueued = true;
	return true;
}

bool FHearingBenchmarkReception::Drain(
	const FHearingTimeUs DispatchAvailableUs, const FHearingListenerSnapshot& Listeners) noexcept
{
	using FClock = FHearingBenchmarkClock;
	const std::span<FHearingArrival> Storage(Arrivals);
	for (FClock::FTick Tick = FClock::FirstAtOrAfter(DispatchAvailableUs); Queue.GetSize() != 0; ++Tick)
	{
		FHearingTimeUs Now = 0;
		FHearingArrivalStats Stats;
		if (Releases == MaxReleaseTicks || !FClock::TryGetTime(Tick, Now)
			|| Queue.Release(Now, Listeners, Storage.subspan(ReadyCount), Stats) != EHearingFixtureStatus::Ok)
		{
			return false;
		}
		if (Stats.Released != 0)
		{
			Batches.push_back({ReadyCount, ReadyCount + Stats.Released, Tick, Now});
			ReadyCount += Stats.Released;
		}
		Stale += Stats.Stale;
		++Releases;
	}
	return ReadyCount + Stale == Pushed;
}

FHearingReceptionSnapshot FHearingBenchmarkReception::MakeSnapshot(
	const FHearingListenerKey& Listener, const FHearingBenchmarkRelease& Release) noexcept
{
	// Pure recorded-input fixture: neither sound order nor an earlier
	// reception decision can change the supplied listener floors.
	constexpr std::uint32_t QuietPattern = 4;
	constexpr std::uint32_t MissingPattern = 11;
	constexpr std::uint64_t NoisePeriod = 13;
	const std::uint64_t PositionInCycle = (Release.Tick + Listener.Id + Listener.Generation) % NoisePeriod;
	const bool bIsQuiet = Listener.Id % QuietPattern != 0;
	FHearingReceptionSnapshot Snapshot;
	Snapshot.SampleTimeUs = Release.Time;
	if (Listener.Id % MissingPattern != 0)
	{
		Snapshot.EnvironmentDb = (bIsQuiet ? 26.0 : 44.0) + static_cast<double>(PositionInCycle % 4U);
	}
	if (PositionInCycle < 4U)
	{
		Snapshot.AmbientSourcesDb = 39.0;
	}
	else if (PositionInCycle < 6U)
	{
		Snapshot.RecentSoundsDb = 47.0;
	}
	else if (PositionInCycle < 8U)
	{
		Snapshot.OwnActionsDb = 53.0;
	}
	Snapshot.BandModifierDb = {-1.5, 0.0, bIsQuiet ? 2.0 : 5.0};
	Snapshot.ThresholdDb = bIsQuiet ? 5.0 : 8.0;
	return Snapshot;
}

void FHearingBenchmarkReception::SelectSnapshots() noexcept
{
	for (const FHearingBenchmarkRelease& Batch : Batches)
	{
		for (std::size_t Index = Batch.Begin; Index < Batch.End; ++Index)
		{
			Snapshots[Index] = MakeSnapshot(Arrivals[Index].Key.Listener, Batch);
		}
	}
}

void FHearingBenchmarkReception::Evaluate() noexcept
{
	constexpr double AuthorizedFallbackFloorDb = 32.0;
	constexpr FHearingReceptionConfig Config{AuthorizedFallbackFloorDb};
	for (std::size_t Index = 0; Index < ReadyCount; ++Index)
	{
		Results[Index] = FHearingReception::Evaluate(Arrivals[Index].Result, Snapshots[Index], Config);
	}
}

FHearingBenchmarkReceptionSignature FHearingBenchmarkReception::GetSignature(const std::size_t Index) const noexcept
{
	return {Arrivals[Index].Key, Arrivals[Index].Result.ArrivalUs, Snapshots[Index].SampleTimeUs, Results[Index]};
}

std::size_t FHearingBenchmarkReception::GetConfiguredQueueBytes() const noexcept
{
	return Capacity * sizeof(FHearingArrival);
}

std::size_t FHearingBenchmarkReception::GetScratchBytes() const noexcept
{
	return Arrivals.capacity() * sizeof(FHearingArrival) + Batches.capacity() * sizeof(FHearingBenchmarkRelease)
		 + Snapshots.capacity() * sizeof(FHearingReceptionSnapshot)
		 + Results.capacity() * sizeof(FHearingReceptionResult);
}
} // namespace Nexus::Hearing::Tests
