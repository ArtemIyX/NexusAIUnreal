#include "Bench/VisionBenchCase.h"
#include "VisionFixture.h"

#include "AttentionAllocationProbe.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>

namespace Nexus::Vision::Tests
{
class FVisionBenchmark
{
public:
	[[nodiscard]] static bool Run();

private:
	static constexpr FVisionTimeUs TickUs = 16'667;
	static constexpr std::size_t WarmSamples = 30;
	static constexpr std::size_t Samples = 300;
	using FTimings = std::array<std::uint64_t, Samples>;
	static void Configure(FVisionFixture& Fixture, const FVisionBenchCase& Work) noexcept;
	[[nodiscard]] static bool RunCase(const FVisionBenchCase& Work);
	static void ReportStage(
		const char* Label, const std::array<FVisionTiming, Samples>& Stages, std::uint64_t FVisionTiming::* Member);
	static void ReportPercentiles(const char* Label, FTimings Timings);
};

void FVisionBenchmark::Configure(FVisionFixture& Fixture, const FVisionBenchCase& Work) noexcept
{
	Fixture.Profile.Limits.MaxCandidateVisits = Work.VisitCap;
	Fixture.Profile.Limits.MaxRaysPerFrame = Work.RayCap;
	Fixture.Profile.Limits.EngagedReserve = Work.Reserve;
	Fixture.Profile.Limits.MaxPairs =
		Work.Near * Fixture.Profile.NearCandidates + (Work.Observers - Work.Near) * Fixture.Profile.FarCandidates;
	for (std::size_t Index = Work.Near; Index < Work.Observers; ++Index)
	{
		Fixture.Observers[Index].Tier = EVisionTier::Far;
	}
	for (FVisionObserver& Observer : Fixture.Observers)
	{
		if (Work.bIsEngaged)
		{
			Observer.Engaged = Observer.Nearby;
			Observer.Nearby = {};
		}
	}
	for (FVisionTarget& Target : Fixture.Targets)
	{
		Target.PointMask = 3;
		Target.bHasRecognitionCue = true;
		Target.AngularSize = 2.0;
	}
	Fixture.Port.SetRule({Work.Delay, 4, EVisionRayOutcome::Clear, Work.bHasScene, true});
}

bool FVisionBenchmark::RunCase(const FVisionBenchCase& Work)
{
	using FClock = std::chrono::steady_clock;
	using Nexus::Attention::Tests::FAttentionAllocationProbe;
	FVisionFixture Fixture(Work.Observers, Work.Targets);
	Configure(Fixture, Work);
	const FVisionBox Wall{{8.0, -10.0, -10.0}, {8.5, 10.0, 10.0}, {}, 1};
	Fixture.Port.SetScene({&Wall, 1});
	if (!Fixture.Prepare(Work.AdapterCapacity))
	{
		return false;
	}
	std::array<FVisionTiming, Samples> Stages{};
	FTimings Total{};
	FTimings RayCore{};
	std::uint64_t RayCoreSum = 0;
	FVisionCounters Sum;
	std::size_t MaxVisits = 0;
	std::size_t Backpressure = 0;
	const std::size_t Before = FAttentionAllocationProbe::GetCount();
	for (std::size_t Sample = 0; Sample < WarmSamples + Samples; ++Sample)
	{
		FVisionTiming Stage;
		const FClock::time_point Start = FClock::now();
		const EVisionStatus Status = Fixture.Tick(Sample * TickUs, &Stage);
		const std::chrono::nanoseconds Elapsed =
			std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start);
		if (Status != EVisionStatus::Ok && Status != EVisionStatus::Backpressure)
		{
			return false;
		}
		if (Sample < WarmSamples)
		{
			continue;
		}
		const std::size_t Index = Sample - WarmSamples;
		Stages[Index] = Stage;
		Total[Index] = static_cast<std::uint64_t>(Elapsed.count());
		RayCore[Index] = Stage.SchedulingNs + Stage.SubmissionNs + Stage.ResultsNs;
		RayCoreSum += RayCore[Index];
		const FVisionCounters WorkDone = Fixture.Vision.GetCounters();
		Sum.CandidateVisits += WorkDone.CandidateVisits;
		MaxVisits = std::max(MaxVisits, WorkDone.CandidateVisits);
		Sum.CandidateDeferred += WorkDone.CandidateDeferred;
		Sum.CandidateSelected = std::max(Sum.CandidateSelected, WorkDone.CandidateSelected);
		Sum.ActivePairs = std::max(Sum.ActivePairs, WorkDone.ActivePairs);
		Sum.OldestAppliedResultAgeUs = std::max(Sum.OldestAppliedResultAgeUs, WorkDone.OldestAppliedResultAgeUs);
		Sum.RaysScheduled += WorkDone.RaysScheduled;
		Sum.RaysDeferred += WorkDone.RaysDeferred;
		Sum.MissedDeadlines += WorkDone.MissedDeadlines;
		Sum.MissedEngagedDeadlines += WorkDone.MissedEngagedDeadlines;
		Sum.OldestDueAgeUs = std::max(Sum.OldestDueAgeUs, WorkDone.OldestDueAgeUs);
		Sum.StaleResults += WorkDone.StaleResults;
		Sum.InFlightHighWater = std::max(Sum.InFlightHighWater, WorkDone.InFlightHighWater);
		Backpressure += Status == EVisionStatus::Backpressure ? 1U : 0U;
	}
	while (Fixture.Vision.Shutdown(Fixture.Port) == EVisionStatus::Pending)
	{
	}
	const std::size_t Allocations = FAttentionAllocationProbe::GetCount() - Before;
	constexpr double NsPerUs = 1000.0;
	const double AverageRayCoreUs = static_cast<double>(RayCoreSum) / static_cast<double>(Samples) / NsPerUs;
	const double PeakRayCoreUs = static_cast<double>(*std::max_element(RayCore.begin(), RayCore.end())) / NsPerUs;
	std::cout << Work.Name << " near=" << Work.Near << " far=" << Work.Observers - Work.Near
			  << " targets=" << Work.Targets << " samples=" << Samples << " frame_us=" << TickUs
			  << " bytes=" << Fixture.Vision.GetReservedBytes() << " allocations=" << Allocations
			  << " candidate_visits=" << Sum.CandidateVisits << " max_candidate_visits=" << MaxVisits
			  << " candidate_deferred=" << Sum.CandidateDeferred << " rays_scheduled=" << Sum.RaysScheduled
			  << " rays_deferred=" << Sum.RaysDeferred << " missed=" << Sum.MissedDeadlines
			  << " missed_engaged=" << Sum.MissedEngagedDeadlines << " oldest_due_us=" << Sum.OldestDueAgeUs
			  << " stale=" << Sum.StaleResults << " in_flight_high_water=" << Sum.InFlightHighWater
			  << " backpressure_frames=" << Backpressure << " max_selected=" << Sum.CandidateSelected
			  << " max_active_pairs=" << Sum.ActivePairs
			  << " max_applied_result_age_us=" << Sum.OldestAppliedResultAgeUs
			  << " ray_core_avg_us=" << AverageRayCoreUs << " ray_core_peak_us=" << PeakRayCoreUs << '\n';
	std::cout << "stage,p50_us,p95_us,p99_us\n" << std::fixed << std::setprecision(3);
	ReportStage("gather", Stages, &FVisionTiming::GatherNs);
	ReportStage("select", Stages, &FVisionTiming::SelectionNs);
	ReportStage("schedule", Stages, &FVisionTiming::SchedulingNs);
	ReportStage("submit", Stages, &FVisionTiming::SubmissionNs);
	ReportStage("apply", Stages, &FVisionTiming::ResultsNs);
	ReportStage("detect", Stages, &FVisionTiming::DetectionNs);
	ReportStage("adapter", Stages, &FVisionTiming::AdapterNs);
	ReportPercentiles("ray_core", RayCore);
	ReportPercentiles("total", Total);
	return Allocations == 0;
}

void FVisionBenchmark::ReportPercentiles(const char* const Label, FTimings Timings)
{
	std::sort(Timings.begin(), Timings.end());
	constexpr double NsPerUs = 1000.0;
	constexpr std::array<std::size_t, 3> Percentiles{50, 95, 99};
	std::cout << Label;
	for (const std::size_t Percentile : Percentiles)
	{
		const std::size_t Index = (Timings.size() * Percentile + 99) / 100 - 1;
		std::cout << ',' << static_cast<double>(Timings[Index]) / NsPerUs;
	}
	std::cout << '\n';
}

void FVisionBenchmark::ReportStage(const char* const Label, const std::array<FVisionTiming, Samples>& Stages,
	std::uint64_t FVisionTiming::* const Member)
{
	FTimings Timings{};
	for (std::size_t Index = 0; Index < Timings.size(); ++Index)
	{
		Timings[Index] = Stages[Index].*Member;
	}
	ReportPercentiles(Label, Timings);
}

bool FVisionBenchmark::Run()
{
	using Nexus::Attention::Tests::FAttentionAllocationProbe;
	if (!FAttentionAllocationProbe::Calibrate())
	{
		return false;
	}
	constexpr std::array<FVisionBenchCase, 6> Scenarios{{{"sparse_open", 8, 4, 8, 32, 128, 32, 0, 0, false, false},
		{"dense_crowd", 80, 80, 80, 6000, 1500, 400, 0, 0, false, false},
		{"solid_occlusion", 40, 24, 40, 960, 1500, 400, 0, 0, false, true},
		{"engaged_overload", 100, 24, 100, 2400, 400, 300, 0, 0, true, false},
		{"delayed_backpressure", 40, 32, 40, 1280, 600, 300, 10, 2, true, false},
		{"mixed_100_near_500_far", 600, 20, 100, 12'000, 1500, 600, 0, 0, false, false}}};
	bool bIsClean = true;
	for (const FVisionBenchCase& Work : Scenarios)
	{
		bIsClean &= RunCase(Work);
	}
	return bIsClean;
}
}

int main()
{
	return Nexus::Vision::Tests::FVisionBenchmark::Run() ? 0 : 1;
}
