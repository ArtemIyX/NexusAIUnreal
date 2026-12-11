#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "Vision/Vision.h"
#include "../Vision/VisionAutomationPort.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Vision/Data/Structs/VisionTiming.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <numeric>

#if defined(NEXUSVISION_INSIGHTS) && NEXUSVISION_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Traits/IsCharEncodingCompatibleWith.h"
#endif

namespace Nexus::Foliage
{
using namespace Nexus::Vision;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoliageInsightsWorkload, "NexusAI.Foliage.Insights.Workload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFoliageInsightsWorkload::RunTest(const FString& /*Parameters*/)
{
	const bool bIsDense = FParse::Param(FCommandLine::Get(), TEXT("NexusFoliageDense"));
	const bool bHasUniqueOrigins = FParse::Param(FCommandLine::Get(), TEXT("NexusFoliageUniqueOrigins"));
	const std::size_t NearCount = bIsDense ? 16 : 100;
	const std::size_t FarCount = bIsDense ? 16 : 500;
	const std::size_t ObserverCount = NearCount + FarCount;
	constexpr std::size_t TargetCount = 20;
	constexpr std::size_t Frames = 180;
	constexpr FVisionTimeUs TickUs = 16'667;
	const FFoliageProfile Density{1, 101, 1, {1.0, 0.75, 1.0}, 0.4, 1.7, 0.0};
	std::array<FFoliagePlacement, 120> PlacementStorage{};
	const std::span<FFoliagePlacement> Placements = std::span(PlacementStorage).first(bIsDense ? 120 : 24);
	for (std::size_t I = 0; I < Placements.size(); ++I)
	{
		const double X = 2.0 + static_cast<double>(bIsDense ? I % 27 : I);
		const double Y = bIsDense ? 0.5 + static_cast<double>((I / 3) % 8) * 0.25 : 1.0;
		Placements[I] = {I + 1, Density.Key, {X, Y, 0.25}};
	}
	std::array<FFoliageTile, 6> Tiles{};
	for (std::size_t I = 0; I < Tiles.size(); ++I)
	{
		Tiles[I] = {static_cast<std::int32_t>(I), 0, bIsDense || I % 2 == 0, 0.1};
	}
	FFoliageGridConfig Grid;
	Grid.TileSideCells = 4;
	Grid.bHasFarCellAverages = true;
	std::shared_ptr<const FFoliageSnapshot> Snapshot;
	std::shared_ptr<const FFoliageSnapshot> Replacement;
	FVisionProfile Profile;
	FVision Vision;
	Vision::Tests::FVisionAutomationPort Solid(Profile.Limits.MaxRaysPerFrame);
	FGridTransmittancePort Media;
	FVisionTransmittancePort Port;
	if (!TestTrue(TEXT("Prepare both backends and mixed workload"),
			FFoliageSnapshot::Build({1, std::span(&Density, 1), Placements, Tiles}, Grid, Snapshot)
					== EFoliageBuildStatus::Ready
				&& FFoliageSnapshot::Build({2, std::span(&Density, 1), Placements, Tiles}, Grid, Replacement)
					   == EFoliageBuildStatus::Ready
				&& Media.Prepare({1, Profile.Limits.MaxRaysPerFrame}) == EFoliageBuildStatus::Ready
				&& Media.Publish(Snapshot) == EFoliageBuildStatus::Ready
				&& Port.Prepare({1, Profile.Limits.MaxRaysPerFrame}) == EVisionStatus::Ok
				&& Port.BindProviders(Solid, Media) == EVisionStatus::Ok
				&& Vision.Prepare(Profile) == EVisionStatus::Ok))
	{
		return false;
	}

	std::array<FVisionTarget, TargetCount> Targets{};
	std::array<FVisionCandidateRef, TargetCount> References{};
	for (std::size_t I = 0; I < TargetCount; ++I)
	{
		Targets[I].Entity = {ObserverCount + I + 1, 1};
		Targets[I].Points[0] = {20.0 + static_cast<double>(I), 1.0, 0.0};
		Targets[I].Points[1] = {Targets[I].Points[0].X, 1.0, 0.6};
		Targets[I].PointMask = 3;
		Targets[I].AngularSize = 2.0;
		References[I] = {Targets[I].Entity, I};
	}
	std::vector<FVisionObserver> Observers(ObserverCount);
	for (std::size_t I = 0; I < ObserverCount; ++I)
	{
		Observers[I].Entity = {I + 1, 1};
		Observers[I].Audience = I + 1;
		constexpr double OriginSpanMetres = 0.75;
		Observers[I].Eye.Y =
			1.0 + (bHasUniqueOrigins ? OriginSpanMetres * static_cast<double>(I) / ObserverCount : 0.0);
		Observers[I].Tier = I < NearCount ? EVisionTier::Near : EVisionTier::Far;
		Observers[I].Nearby = References;
	}
	using FClock = std::chrono::steady_clock;
	std::array<double, Frames> UpdateUs{};
	std::size_t Scheduled = 0;
	std::size_t Failed = 0;
	std::size_t Stale = 0;
	bool bIsValid = true;
	FFoliageRevision ActiveRevision = Snapshot->GetRevision();
	for (std::size_t I = 0; I < Frames; ++I)
	{
#if defined(NEXUSVISION_INSIGHTS) && NEXUSVISION_INSIGHTS
		TRACE_CPUPROFILER_EVENT_SCOPE(NexusFoliage_MixedFrame);
#endif
		if (I >= Frames / 2 && ActiveRevision == Snapshot->GetRevision() && Media.GetStats().Outstanding != 0)
		{
			const bool bPublished = Media.Publish(Replacement) == EFoliageBuildStatus::Ready;
			bIsValid &= bPublished;
			if (bPublished)
			{
				ActiveRevision = Replacement->GetRevision();
			}
		}
		const FVisionTimeUs Now = I * TickUs;
		Port.SetAdmission({I + 1, Now, ActiveRevision});
		const FClock::time_point Start = FClock::now();
		const EVisionStatus Status = Vision.Update({I + 1, Now, Observers, Targets}, Port);
		UpdateUs[I] = std::chrono::duration<double, std::micro>(FClock::now() - Start).count();
		const FVisionCounters Work = Vision.GetCounters();
		Scheduled += Work.RaysScheduled;
		Failed += Work.FailedResults;
		Stale += Work.StaleResults;
		bIsValid &= Status == EVisionStatus::Ok && Work.RaysScheduled <= Profile.Limits.MaxRaysPerFrame;
	}
	const bool bIsClosed = Vision.Shutdown(Port) == EVisionStatus::Ok;
	const FGridTransmittanceStats Work = Media.GetStats();
	std::sort(UpdateUs.begin(), UpdateUs.end());
	const double Mean = std::accumulate(UpdateUs.begin(), UpdateUs.end(), 0.0) / static_cast<double>(Frames);
	UE_LOG(LogTemp, Display,
		TEXT(
			"NexusAI.Foliage mixed frames=%zu p50_us=%.2f p95_us=%.2f p99_us=%.2f mean_us=%.2f "
			"max_us=%.2f scheduled=%zu cells=%llu intersections=%llu fallback=%llu failed=%zu stale=%zu peak_revisions=%zu"),
		Frames, UpdateUs[89], UpdateUs[170], UpdateUs[178], Mean, UpdateUs.back(), Scheduled,
		static_cast<unsigned long long>(Work.Work.Cells), static_cast<unsigned long long>(Work.Work.Intersections),
		static_cast<unsigned long long>(Work.Fallback), Failed, Stale, Work.PeakRetainedRevisions);
	return TestTrue(TEXT("Respect ray cap, exercise streamed and analytic media, and drain"),
		bIsValid && bIsClosed && Scheduled > 0 && Failed == 0 && Work.Work.Intersections > 0
			&& (bIsDense || Work.Fallback > 0) && Port.GetStats().Outstanding == 0 && Work.Outstanding == 0
			&& ActiveRevision == Replacement->GetRevision() && Work.PeakRetainedRevisions == 2);
}
}
#endif
