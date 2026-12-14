#include "Foliage/Bake/FoliageBaker.h"
#include "Foliage/FoliageSnapshot.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "FoliageBenchmarkMedia.h"
#include "FoliageBenchmarkScenario.h"
#include "FoliageBenchmarkSolid.h"
#include "FoliageBushFixture.h"
#include "VisionFixture.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <string_view>

namespace Nexus::Foliage::Tests
{
using namespace Nexus::Vision;
using Nexus::Attention::Tests::FAttentionAllocationProbe;

class FFoliageBenchmark
{
public:
	[[nodiscard]] static bool Run(
		const FFoliageBenchmarkScenario& Scenario, FFoliageBenchmarkReplay* Replay, const bool bHasBatchReuse,
		const FVisionTimeUs InitialSpreadUs = 0)
	{
		Vision::Tests::FVisionFixture Fixture(Scenario.Near + Scenario.Far, TargetCount);
		Configure(Fixture, Scenario);
		Fixture.Profile.MaxInitialRefreshDelayUs = InitialSpreadUs;
		FFoliageBenchmarkSolid Solid(Fixture.Port);
		FFoliageBenchmarkMedia Media(Replay);
		FVisionTransmittancePort Port;
		FFoliageSnapshotHandle Snapshot;
		FGridTransmittanceConfig Provider;
		Provider.bHasBatchReuse = bHasBatchReuse;
		Provider.MaxOutstandingBatches = Fixture.Profile.Limits.MaxOutstandingBatches;
		Provider.MaxQueriesPerBatch = Fixture.Profile.Limits.MaxRaysPerFrame;
		if (Scenario.bIsSaturated)
		{
			Provider.BatchBudget.Cells = 400;
		}
		if (!PrepareSnapshot(Scenario, Snapshot) || !Fixture.Prepare()
			|| Media.Grid.Prepare(Provider) != EFoliageBuildStatus::Ready
			|| Media.Grid.Publish(Snapshot) != EFoliageBuildStatus::Ready
			|| Port.Prepare({Provider.MaxOutstandingBatches, Provider.MaxQueriesPerBatch}) != EVisionStatus::Ok
			|| Port.BindProviders(Solid, Media) != EVisionStatus::Ok)
		{
			return false;
		}

		FValues Values{};
		std::size_t Stale = 0;
		std::size_t Failed = 0;
		std::size_t Backpressure = 0;
		std::size_t Missed = 0;
		std::size_t Scheduled = 0;
		std::size_t Deferred = 0;
		FVisionTimeUs OldestDueUs = 0;
		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		for (std::size_t I = 0; I < SampleCount; ++I)
		{
			const FVisionFrameId Id = I + 1;
			const FVisionTimeUs Now = I * TickUs;
			FVisionTiming Timing;
			Port.SetAdmission({Id, Now, Snapshot->GetRevision()});
			Solid.Nanoseconds = 0;
			Media.Nanoseconds = 0;
			const FClock::time_point Start = FClock::now();
			const EVisionStatus Status =
				Fixture.Vision.Update({Id, Now, Fixture.Observers, Fixture.Targets, &Timing}, Port);
			const std::uint64_t Total = FFoliageBenchmarkClock::Elapsed(Start);
			if (Status != EVisionStatus::Ok && Status != EVisionStatus::Backpressure)
			{
				Drain(Fixture.Vision, Port);
				return false;
			}
			if (Replay != nullptr)
			{
				Replay->WriteVision(Fixture.Vision, Status);
			}
			const FVisionCounters Work = Fixture.Vision.GetCounters();
			Scheduled += Work.RaysScheduled;
			Deferred += Work.RaysDeferred;
			OldestDueUs = std::max(OldestDueUs, Work.OldestDueAgeUs);
			Stale += Work.StaleResults;
			Failed += Work.FailedResults;
			Missed += Work.MissedEngagedDeadlines;
			Backpressure += static_cast<std::size_t>(Status == EVisionStatus::Backpressure);
			const std::uint64_t Driver = Solid.Nanoseconds + Media.Nanoseconds;
			Values[0][I] = TimestepCore(Timing);
			Values[1][I] = Solid.Nanoseconds;
			Values[2][I] = Media.Nanoseconds;
			Values[3][I] = Timing.AdapterNs - std::min(Timing.AdapterNs, Driver);
			Values[4][I] = Timing.ResultsNs;
			Values[5][I] = Timing.DetectionNs;
			Values[6][I] = Total;
		}
		Drain(Fixture.Vision, Port);
		const std::size_t Allocations = FAttentionAllocationProbe::GetCount() - Before
									  + (RuntimeSupport::FFallibleAllocation::AllocationAttempts() - BeforeFallible);
		const FGridTransmittanceStats Work = Media.Grid.GetStats();
		const FVisionTransmittanceStats Join = Port.GetStats();
		const FFoliageSnapshotStats Storage = Snapshot->GetStats();
		const double PerTile = static_cast<double>(Storage.ReservedBytes + Storage.BuildScratchBytes
												   + Work.ReservedBytes + Join.ReservedBytes)
							 / static_cast<double>(Storage.Tiles);
		std::printf(
			"work,%s,cells,%llu,intersections,%llu,fields,%llu,fallback,%llu,budget,%llu,stale,%zu,failed,%zu,"
			"allocations,%zu,peak_revisions,%zu,tiles,%zu,snapshot_bytes,%zu,build_scratch_bytes,%zu,provider_bytes,%zu,"
			"join_bytes,%zu,amortized_bytes_per_tile,%.1f,backpressure,%zu,missed_engaged,%zu,reused,%llu\n",
			Scenario.Name, static_cast<unsigned long long>(Work.Work.Cells),
			static_cast<unsigned long long>(Work.Work.Intersections),
			static_cast<unsigned long long>(Work.Work.FieldSamples), static_cast<unsigned long long>(Work.Fallback),
			static_cast<unsigned long long>(Work.BudgetExhausted), Stale, Failed, Allocations,
			Work.PeakRetainedRevisions, Storage.Tiles, Storage.ReservedBytes, Storage.BuildScratchBytes,
			Work.ReservedBytes, Join.ReservedBytes, PerTile, Backpressure, Missed,
			static_cast<unsigned long long>(Work.ReusedQueries));
		std::printf("schedule,%s,rays,%zu,deferred,%zu,max_due_us,%llu,cold_grid_us,%.2f\n", Scenario.Name,
			Scheduled, Deferred, static_cast<unsigned long long>(OldestDueUs), Us(Values[2].front()));
		Report(Scenario.Name, Values);
		return Allocations == 0;
	}

private:
	static constexpr std::size_t SampleCount = 300;
	static constexpr std::size_t TargetCount = 20;
	static constexpr FVisionTimeUs TickUs = 16'667;
	static constexpr std::size_t StageCount = 7;
	using FClock = FFoliageBenchmarkClock::FClock;
	using FValues = std::array<std::array<std::uint64_t, SampleCount>, StageCount>;

	[[nodiscard]] static std::uint64_t TimestepCore(const FVisionTiming& Timing) noexcept
	{
		return Timing.GatherNs + Timing.SelectionNs + Timing.SchedulingNs + Timing.SubmissionNs;
	}

	static void Configure(Vision::Tests::FVisionFixture& F, const FFoliageBenchmarkScenario& S) noexcept
	{
		F.Profile.Limits = {};
		F.Profile.Limits.MaxObservers = S.Near + S.Far;
		F.Profile.Limits.MaxTargets = TargetCount;
		F.Port.SetRule({S.DelayPolls, 1, EVisionRayOutcome::Clear, false, true});
		for (std::size_t I = 0; I < F.Observers.size(); ++I)
		{
			FVisionObserver& Observer = F.Observers[I];
			Observer.Tier = I < S.Near ? EVisionTier::Near : EVisionTier::Far;
			constexpr double OriginSpanMetres = 0.875;
			Observer.Eye.Y = S.bHasUniqueOrigins
				? static_cast<double>(I) * OriginSpanMetres / static_cast<double>(F.Observers.size())
				: static_cast<double>(I % 8) * 0.125;
			if (S.DelayPolls > 0 && I < S.Near)
			{
				Observer.Engaged = std::span(F.References).first(1);
			}
		}
		for (FVisionTarget& Target : F.Targets)
		{
			Target.PointMask = 3;
		}
	}

	[[nodiscard]] static bool PrepareSnapshot(const FFoliageBenchmarkScenario& S, FFoliageSnapshotHandle& Snapshot)
	{
		const std::array<FFoliageBakeSample, 5> Fit = FFoliageBushFixture::FitSamples();
		const std::array<FFoliageBakeSample, 3> Holdout = FFoliageBushFixture::HoldoutSamples();
		const FFoliageBakeInput Input{FFoliageBushFixture::Profile(), Fit, Holdout, true, false, 0.02};
		FFoliageBakeResult Bake;
		const FClock::time_point BeginBake = FClock::now();
		const EFoliageBuildStatus Baked = FFoliageBaker::Fit(Input, Bake);
		const double BakeUs = Us(FFoliageBenchmarkClock::Elapsed(BeginBake));
		if (Baked != EFoliageBuildStatus::Ready || !Bake.bMeetsTolerance)
		{
			return false;
		}
		std::vector<FFoliagePlacement> Instances;
		Instances.reserve(S.Instances);
		for (std::size_t I = 0; I < S.Instances; ++I)
		{
			const double X = 2.0 + static_cast<double>(I % 27);
			const double Y = static_cast<double>((I / 3) % 8) * 0.25 - 0.5;
			Instances.push_back({I + 1, Bake.Profile.Key, {X, Y, 0.25}});
		}
		std::vector<FFoliageTile> Tiles;
		const std::int32_t TileCount = 1 + 16 / static_cast<std::int32_t>(S.TileSide);
		Tiles.reserve(static_cast<std::size_t>(2 * TileCount));
		for (std::int32_t X = 0; X < TileCount; ++X)
		{
			const bool bIsLoaded = !S.bIsStreaming || X % 2 == 0;
			Tiles.push_back({X, -1, bIsLoaded, 0.1});
			Tiles.push_back({X, 0, bIsLoaded, 0.1});
		}
		FFoliageGridConfig Config;
		Config.TileSideCells = S.TileSide;
		Config.bHasFarCellAverages = true;
		const FClock::time_point BeginBuild = FClock::now();
		const EFoliageBuildStatus Status =
			FFoliageSnapshot::Build({1, std::span(&Bake.Profile, 1), Instances, Tiles}, Config, Snapshot);
		const double BuildUs = Us(FFoliageBenchmarkClock::Elapsed(BeginBuild));
		std::printf("prepare,%s,bake_us,%.2f,grid_build_us,%.2f,holdout_mae,%.8f,holdout_max,%.8f\n", S.Name, BakeUs,
			BuildUs, Bake.MeanAbsoluteError, Bake.MaxAbsoluteError);
		return Status == EFoliageBuildStatus::Ready;
	}

	static void Drain(FVision& Vision, FVisionTransmittancePort& Port) noexcept
	{
		while (Vision.Shutdown(Port) == EVisionStatus::Pending)
		{
		}
	}

	static void Report(const char* Scenario, FValues& Values) noexcept
	{
		constexpr const char* Stages[StageCount]{"gather_select_schedule", "scripted_solid", "grid_provider",
			"composition_overhead", "apply", "detect", "update"};
		for (std::size_t I = 0; I < StageCount; ++I)
		{
			std::array<std::uint64_t, SampleCount>& S = Values[I];
			std::sort(S.begin(), S.end());
			const double Mean = std::accumulate(S.begin(), S.end(), 0.0) / static_cast<double>(SampleCount) / 1000.0;
			std::printf("timing,%s,%s,p50_us,%.3f,p95_us,%.3f,p99_us,%.3f,mean_us,%.3f,max_us,%.3f\n", Scenario,
				Stages[I], Us(S[149]), Us(S[284]), Us(S[296]), Mean, Us(S.back()));
		}
	}

	[[nodiscard]] static double Us(const std::uint64_t Ns) noexcept { return static_cast<double>(Ns) / 1000.0; }
};
}

int main(const int Argc, const char* const* const Argv)
{
	using namespace Nexus::Foliage::Tests;
	const bool bIsUniqueReplay = Argc == 3 && std::string_view(Argv[1]) == "--replay-unique";
	if ((Argc > 2 && !bIsUniqueReplay) || !FAttentionAllocationProbe::Calibrate())
	{
		return 1;
	}
	const std::string_view Mode = Argc == 2 ? std::string_view(Argv[1]) : std::string_view{};
	const bool bHasBatchReuse = Mode != "--no-batch-reuse";
	const bool bIsSpreading = Mode == "--spread-unique";
	const bool bHasReplay = Argc == 2 && bHasBatchReuse && !bIsSpreading;
	// Both runs use distinct observer origins to expose the scheduling change independently of reuse.
	constexpr FFoliageBenchmarkScenario Unique{"unique_100_near_500_far", 100, 500, 48, 4, false, false, 0, true};
	constexpr Nexus::Vision::FVisionTimeUs SpreadWindowUs = 200'000;
	if (bIsUniqueReplay)
	{
		std::ofstream Output(Argv[2], std::ios::binary);
		FFoliageBenchmarkReplay Replay(Output);
		const bool bIsComplete = Output && FFoliageBenchmark::Run(Unique, &Replay, false);
		Output.close();
		return bIsComplete && Output ? 0 : 1;
	}
	if (bIsSpreading)
	{
		return FFoliageBenchmark::Run(Unique, nullptr, false, SpreadWindowUs) ? 0 : 1;
	}
	std::ofstream ReplayFile;
	if (bHasReplay)
	{
		ReplayFile.open(Argv[1], std::ios::binary);
		if (!ReplayFile)
		{
			return 1;
		}
	}
	FFoliageBenchmarkReplay Replay(ReplayFile);
	constexpr FFoliageBenchmarkScenario Scenarios[]{{"empty"}, {"sparse", 16, 16, 8}, {"dense", 16, 16, 120},
		{"tile_seams", 16, 16, 48, 2}, {"streamed_fallback", 16, 16, 48, 2, true},
		{"saturated", 32, 32, 80, 2, false, true}, {"mixed_100_near_500_far", 100, 500, 48, 4},
		{"delayed_100_near_500_far", 100, 500, 48, 4, false, false, 5}, {"near_only", 100, 0, 48, 4},
		{"far_only", 0, 500, 48, 4}};
	for (const FFoliageBenchmarkScenario& S : Scenarios)
	{
		if (!FFoliageBenchmark::Run(S, bHasReplay ? &Replay : nullptr, bHasBatchReuse))
		{
			std::fprintf(stderr, "Benchmark failed: %s\n", S.Name);
			return 1;
		}
	}
	if (bHasReplay)
	{
		ReplayFile.close();
		return ReplayFile ? 0 : 1;
	}
	return FFoliageBenchmark::Run(Unique, nullptr, bHasBatchReuse) ? 0 : 1;
}
