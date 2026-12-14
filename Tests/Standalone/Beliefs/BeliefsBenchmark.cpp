#include "Beliefs/Beliefs.h"

#include "AttentionAllocationProbe.h"
#include "BeliefBenchmarkWorkload.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefCoverageSample.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTiming.h"
#include "Beliefs/BeliefUpdate.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <numeric>
#include <string_view>
#include <vector>

namespace Nexus::Beliefs::Tests
{
class FBenchmarkLane final : public IBeliefNavigation
{
public:
	explicit FBenchmarkLane(const bool bInMissingTiles) noexcept
		: bIsIncomplete(bInMissingTiles)
	{
	}
	[[nodiscard]] std::uint64_t Revision() const noexcept override { return 1; }
	[[nodiscard]] EBeliefNavigationStatus Project(
		const FBeliefVector& PositionM, double RadiusM, FBeliefNavLocation& Out) const noexcept override;
	[[nodiscard]] FBeliefNavNeighbours Neighbours(
		const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept override;
	[[nodiscard]] EBeliefNavigationStatus Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
		double MaxDistanceM, FBeliefNavLocation& Out) const noexcept override;

private:
	static constexpr double LimitM = 64.0;
	static constexpr double SpacingM = 0.5;
	static constexpr std::uint64_t LastNode = 257;
	[[nodiscard]] static FBeliefNavLocation Point(std::uint64_t Node) noexcept;
	bool bIsIncomplete;
};

FBeliefNavLocation FBenchmarkLane::Point(const std::uint64_t Node) noexcept
{
	return {{static_cast<double>(Node - 1) * SpacingM - LimitM, 0.0, 0.0}, Node, 1};
}

EBeliefNavigationStatus FBenchmarkLane::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	if ((bIsIncomplete && PositionM.X > 0.0) || std::abs(PositionM.X) > LimitM)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	const std::uint64_t Node = 1 + static_cast<std::uint64_t>(std::round((PositionM.X + LimitM) / SpacingM));
	const FBeliefNavLocation Location = Point(Node);
	if (std::hypot(PositionM.X - Location.PositionM.X, PositionM.Y, PositionM.Z) > RadiusM)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = Location;
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FBenchmarkLane::Neighbours(
	const FBeliefNavLocation& From, const std::span<FBeliefNavLocation> Out) const noexcept
{
	if (Out.size() < 2)
	{
		return {};
	}
	std::size_t Count = 0;
	if (From.Node > 1)
	{
		Out[Count++] = Point(From.Node - 1);
	}
	if (From.Node < LastNode)
	{
		Out[Count++] = Point(From.Node + 1);
	}
	return {EBeliefNavigationStatus::Available, Count};
}

EBeliefNavigationStatus FBenchmarkLane::Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
	const double MaxDistanceM, FBeliefNavLocation& Out) const noexcept
{
	if (bIsIncomplete && Toward.PositionM.X > 0.0)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	if (From.Region != Toward.Region || std::abs(From.PositionM.X - Toward.PositionM.X) > MaxDistanceM)
	{
		return EBeliefNavigationStatus::Blocked;
	}
	Out = Toward;
	return EBeliefNavigationStatus::Available;
}

class FBeliefsBenchmark final
{
public:
	[[nodiscard]] static bool Run();

private:
	static constexpr std::size_t NearCount = 100;
	static constexpr std::size_t FarCount = 500;
	static constexpr std::size_t SingleTierCount = 64;
	static constexpr std::size_t Frames = 120;
	static constexpr std::size_t MaxBatch = 16;
	static constexpr FBeliefTimeUs StepUs = 100'000;
	using FClock = std::chrono::steady_clock;
	using FSeries = std::array<std::uint64_t, Frames>;

	[[nodiscard]] static bool Measure(EBeliefBenchmarkWorkload Workload, std::string_view Name);
	[[nodiscard]] static FBeliefSettings Settings(EBeliefBenchmarkWorkload Workload, bool bIsNear) noexcept;
	[[nodiscard]] static std::size_t MakeRows(std::span<FBeliefEvidence> Rows, EBeliefBenchmarkWorkload Workload,
		FBeliefAudienceId Audience, std::size_t Frame) noexcept;

	static void Print(std::string_view Name, std::string_view Phase, FSeries Series);
};

FBeliefSettings FBeliefsBenchmark::Settings(const EBeliefBenchmarkWorkload Workload, const bool bIsNear) noexcept
{
	FBeliefSettings Result;
	Result.MaxLatenessUs = 1'000'000;
	Result.MaxTracks = bIsNear ? 16 : 4;
	Result.MaxRetainedEvidence = bIsNear ? 256 : 32;
	Result.Filter.LostSigmaM = 2.0;
	Result.Particles.MaxParticles = bIsNear ? 64 : 0;
	Result.Particles.ProjectionRadiusM = 3.0;
	Result.Coverage.MaxRetainedSamples = bIsNear ? 64 : 0;
	Result.Coverage.MaxSamplesPerUpdate = bIsNear ? 8 : 0;
	if (Workload == EBeliefBenchmarkWorkload::Saturated)
	{
		Result.MaxTracks = 4;
		Result.Particles.MaxParticles = 16;
	}
	return Result;
}

std::size_t FBeliefsBenchmark::MakeRows(const std::span<FBeliefEvidence> Rows, const EBeliefBenchmarkWorkload Workload,
	const FBeliefAudienceId Audience, const std::size_t Frame) noexcept
{
	const FBeliefTimeUs Now = Frame * StepUs;
	std::size_t Count = 1;
	if (Workload == EBeliefBenchmarkWorkload::Dense || Workload == EBeliefBenchmarkWorkload::Saturated)
	{
		Count = Workload == EBeliefBenchmarkWorkload::Dense ? MaxBatch : MaxBatch / 2;
	}
	else if (Workload == EBeliefBenchmarkWorkload::Delayed)
	{
		Count = 2;
	}
	else if ((Workload == EBeliefBenchmarkWorkload::Mixed || Workload == EBeliefBenchmarkWorkload::MissingTiles)
			 && Frame % 4 != 0)
	{
		return 0;
	}

	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const std::uint64_t Sequence = Frame * MaxBatch + Index + 1;
		const FBeliefTimeUs Age = Workload == EBeliefBenchmarkWorkload::Delayed && Index != 0
									? (std::min)(Frame, std::size_t{2}) * StepUs
									: 0;
		const bool bIsStrong =
			Workload == EBeliefBenchmarkWorkload::Steady || Workload == EBeliefBenchmarkWorkload::Delayed;
		const double X = static_cast<double>(Index) * 0.8;
		Rows[Index] = {Audience, {1, 1, Sequence}, Now - Age, Now,
			bIsStrong ? EBeliefEvidenceKind::Identified : EBeliefEvidenceKind::Glimpse,
			FBeliefPosition{{X, 0.0, 0.0}, bIsStrong ? 0.25 : 3.0}};
		Rows[Index].VisualSample = {Index + 1, Sequence};
	}
	return Count;
}

bool FBeliefsBenchmark::Measure(const EBeliefBenchmarkWorkload Workload, const std::string_view Name)
{
	using Nexus::Attention::Tests::FAttentionAllocationProbe;
	const std::size_t Population = Workload == EBeliefBenchmarkWorkload::Mixed ? NearCount + FarCount : SingleTierCount;
	const FBenchmarkLane Navigation(Workload == EBeliefBenchmarkWorkload::MissingTiles);
	std::vector<std::unique_ptr<FBeliefs>> Simulations;
	Simulations.reserve(Population);
	std::size_t Bytes = 0;
	for (std::size_t Index = 0; Index < Population; ++Index)
	{
		std::unique_ptr<FBeliefs> Runtime = std::make_unique<FBeliefs>();
		if (Runtime->Prepare(Index + 1, Settings(Workload, Index < NearCount)) != EBeliefStatus::Ok)
		{
			return false;
		}
		Bytes += Runtime->GetCounters().PreparedBytes;
		Simulations.push_back(std::move(Runtime));
	}
	FSeries Whole{}, Association{}, Gaussian{}, Prediction{}, Coverage{}, Modes{};
	std::size_t Visits = 0;
	std::size_t ParticleWork = 0;
	std::size_t Checks = 0;
	std::size_t NavCalls = 0;
	std::size_t Fallbacks = 0;
	const std::size_t RegularBefore = FAttentionAllocationProbe::GetCount();
	const std::size_t FallibleBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Frame = 0; Frame < Frames; ++Frame)
	{
		const FClock::time_point Start = FClock::now();
		const FBeliefTimeUs Now = Frame * StepUs;
		for (std::size_t Index = 0; Index < Population; ++Index)
		{
			FBeliefs& Runtime = *Simulations[Index];
			std::array<FBeliefEvidence, MaxBatch> Rows{};
			const std::size_t Count = MakeRows(Rows, Workload, Index + 1, Frame);
			const bool bHasNavigation = Index < NearCount && Workload != EBeliefBenchmarkWorkload::Steady
									 && Workload != EBeliefBenchmarkWorkload::Delayed;
			const FBeliefCoverageSample Sample{Index + 1, {2, 1, Frame}, Navigation.Revision(), 0, 0, Now,
				{-0.75, 0.0, 0.0}, 0.4, 0.2, EBeliefCoverageKind::ConfirmedEmpty};
			const std::span<const FBeliefCoverageSample> CoverageBatch =
				bHasNavigation && Count == 0 ? std::span<const FBeliefCoverageSample>{&Sample, 1}
											 : std::span<const FBeliefCoverageSample>{};
			FBeliefTiming Timing;
			if (Runtime.Update(
					{Now, std::span{Rows}.first(Count), bHasNavigation ? &Navigation : nullptr, CoverageBatch, &Timing})
				!= EBeliefStatus::Ok)
			{
				return false;
			}
			Association[Frame] += Timing.AssociationNs;
			Gaussian[Frame] += Timing.GaussianNs;
			Prediction[Frame] += Timing.PredictionNs;
			Coverage[Frame] += Timing.CoverageNs;
			Modes[Frame] += Timing.ModeNs;
			const FBeliefCounters Work = Runtime.GetCounters();
			Visits += Work.AssociationCandidates;
			ParticleWork += Work.ParticleWork;
			Checks += Work.CoverageChecks;
			NavCalls += Work.NavQueries;
			Fallbacks += Work.NavFallbacks + Work.ParticlePoolFallbacks;
		}
		Whole[Frame] = static_cast<std::uint64_t>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start).count());
	}
	const std::size_t Regular = FAttentionAllocationProbe::GetCount() - RegularBefore;
	const std::size_t Fallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - FallibleBefore;
	std::cout << "synthetic," << Name << ",population=" << Population << ",frames=" << Frames
			  << ",prepared_bytes=" << Bytes << ",association_visits=" << Visits << ",particle_work=" << ParticleWork
			  << ",coverage_checks=" << Checks << ",nav_queries=" << NavCalls << ",fallbacks=" << Fallbacks
			  << ",regular_allocations=" << Regular << ",fallible_allocations=" << Fallible << '\n';
	Print(Name, "whole", Whole);
	Print(Name, "association", Association);
	Print(Name, "gaussian", Gaussian);
	Print(Name, "prediction", Prediction);
	Print(Name, "coverage", Coverage);
	Print(Name, "modes", Modes);
	return Regular == 0 && Fallible == 0;
}

void FBeliefsBenchmark::Print(const std::string_view Name, const std::string_view Phase, FSeries Series)
{
	std::sort(Series.begin(), Series.end());
	constexpr double NanosecondsPerMicrosecond = 1000.0;
	constexpr std::size_t P95Index = (Frames * 95 + 99) / 100 - 1;
	constexpr std::size_t P99Index = (Frames * 99 + 99) / 100 - 1;
	const double Mean = std::accumulate(Series.begin(), Series.end(), 0.0) / static_cast<double>(Frames);
	std::cout << "synthetic," << Name << ',' << Phase << ",mean_us=" << Mean / NanosecondsPerMicrosecond
			  << ",p95_us=" << static_cast<double>(Series[P95Index]) / NanosecondsPerMicrosecond
			  << ",p99_us=" << static_cast<double>(Series[P99Index]) / NanosecondsPerMicrosecond
			  << ",max_us=" << static_cast<double>(Series.back()) / NanosecondsPerMicrosecond << '\n';
}

bool FBeliefsBenchmark::Run()
{
	return Nexus::Attention::Tests::FAttentionAllocationProbe::Calibrate()
		&& Measure(EBeliefBenchmarkWorkload::Steady, "steady")
		&& Measure(EBeliefBenchmarkWorkload::Delayed, "delayed/reordered")
		&& Measure(EBeliefBenchmarkWorkload::Dense, "anonymous dense")
		&& Measure(EBeliefBenchmarkWorkload::Saturated, "pool saturation")
		&& Measure(EBeliefBenchmarkWorkload::MissingTiles, "missing tiles")
		&& Measure(EBeliefBenchmarkWorkload::Mixed, "100 near / 500 far");
}
}

int main()
{
	return Nexus::Beliefs::Tests::FBeliefsBenchmark::Run() ? 0 : 1;
}
