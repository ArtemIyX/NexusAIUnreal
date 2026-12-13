#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "BeliefLiveWorld.h"
#include "BeliefRuntimeFixture.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "Foliage/FoliageSnapshot.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformMisc.h"
#if NEXUSBELIEFS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <numeric>
namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsInsightsWorkload, "NexusAI.Beliefs.Insights.Workload", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsInsightsWorkload::RunTest(const FString&)
{
	using namespace AIRuntime;
	using FClock = std::chrono::steady_clock;
	constexpr std::size_t NearCount = 4, FarCount = 4, Frames = 120;
	using FSeries = std::array<std::uint64_t, Frames>;
	const auto Elapsed = [](FClock::time_point Start) { return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start).count()); };
	const auto SetupStart = FClock::now();
	FBeliefLiveWorld World;
	if (!TestTrue(TEXT("Build actual native world outside frame timing"), World.Build())) { return false; }
	const auto WorldSetupNs = Elapsed(SetupStart);
	FBeliefRecastRequest Request; Request.World = World.Get(); Request.Key = {1, 1};
	Request.BoundsCm = FBox(FVector(-400, -400, -100), FVector(400, 400, 100)); Request.SpacingCm = 100;
	FRecastBeliefNavigation Adapter; const auto ExtractStart = FClock::now();
	if (!TestTrue(TEXT("Extract concrete graph outside frame timing"), Adapter.Publish(Request) == EBeliefRecastStatus::Ready)) { return false; }
	const auto ExtractionNs = Elapsed(ExtractStart);
	Beliefs::FBeliefNavigationLease Nav;
	if (!TestTrue(TEXT("Acquire immutable physical graph"), Adapter.Acquire(*World.Get(), 1, Nav) == EBeliefRecastStatus::Ready)) { return false; }
	Beliefs::FBeliefNavLocation Point;
	if (!TestTrue(TEXT("Locate real search point"), Nav->Project({2.5, 2.5, 0}, 2, Point) == Beliefs::EBeliefNavigationStatus::Available)) { return false; }
	const Foliage::FFoliageTile Loaded{0, 0, true};
	Foliage::FFoliageSnapshotInput Input; Input.Revision = 1; Input.Tiles = std::span{&Loaded, std::size_t{1}};
	Foliage::FFoliageSnapshotHandle FoliageLease;
	if (!TestTrue(TEXT("Prepare exact clear foliage"), Foliage::FFoliageSnapshot::Build(Input, {}, FoliageLease) == Foliage::EFoliageBuildStatus::Ready)) { return false; }
	auto Settings = FBeliefRuntimeFixture::Config(); Settings.Attention.MaxAudiencesPerSource = NearCount + FarCount; Settings.Beliefs.MaxAudiencesPerSource = NearCount + FarCount;
	FBeliefRuntimeFixture Runtime; std::array<FRuntimeAudienceKey, NearCount + FarCount> Audiences;
	if (!TestTrue(TEXT("Prepare one bounded cognition owner"), Runtime.Prepare(Settings))) { return false; }
	for (std::size_t Index = 0; Index < Audiences.size(); ++Index)
	{
		if (!TestTrue(TEXT("Register and warm native/absent navigation audiences"), Runtime.Register(Index + 1, EBeliefAbsenceAuthority::ConfirmedSearch, Audiences[Index])
			&& Runtime.SelectNavigation(Audiences[Index], Index < NearCount ? Nav : Beliefs::FBeliefNavigationLease{})
			&& Runtime.Observe(Audiences[Index], {2.5, 2.5, 0}))) { return false; }
	}
	if (!TestTrue(TEXT("Warm retained memory before measurement"), Runtime.Step(100))) { return false; }
	const bool Unique = FPlatformMisc::GetEnvironmentVariable(TEXT("NEXUSBELIEFS_BENCH_UNIQUE_ORIGINS")) == TEXT("1");
	const bool DisableReuse = FPlatformMisc::GetEnvironmentVariable(TEXT("NEXUSBELIEFS_BENCH_DISABLE_REUSE")) == TEXT("1");
	FSeries Whole{}, Acquisition{}, Probe{}, RuntimeUpdate{};
	std::size_t Reused = 0; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Frame = 0; Frame < Frames; ++Frame)
	{
#if NEXUSBELIEFS_INSIGHTS
		TRACE_CPUPROFILER_EVENT_SCOPE(NexusBeliefsRuntimeWorkload_Frame);
#endif
		const auto Start = FClock::now();
		const auto AcquireStart = FClock::now(); Beliefs::FBeliefNavigationLease Current;
		if (!TestTrue(TEXT("Validate external native revision"), Adapter.Acquire(*World.Get(), 1, Current) == EBeliefRecastStatus::Ready)) { return false; }
		Acquisition[Frame] = Elapsed(AcquireStart);
		std::array<FRuntimeBeliefCoverageFact, NearCount> Facts;
		FNexusBeliefCoveragePhase Phase(*World.Get(), Runtime.NextSampleUs(), Current->GetKey(), FoliageLease.get());
		const auto ProbeStart = FClock::now();
		for (std::size_t Index = 0; Index < NearCount; ++Index)
		{
			FBeliefSearchSample Search; Search.World = World.Get(); Search.Audience = Audiences[Index]; Search.Key = {3, 1, Frame * NearCount + Index + 1};
			Search.Navigation = Current->GetKey(); Search.FoliageRevision = 1; Search.SampleUs = Runtime.NextSampleUs(); Search.SearchedPoint = Point;
			Search.ObserverEyeCm = FVector(Unique ? 40 + static_cast<double>(Index) : 40, 40, 120); Search.AbsenceClaim = EBeliefAbsenceClaim::ConfirmedSearch;
			Facts[Index] = DisableReuse ? FNexusBeliefCoverage::Capture(Search, FoliageLease.get()) : Phase.Capture(Search);
		}
		Probe[Frame] = Elapsed(ProbeStart); Reused += Phase.GetReusedProbes();
		const auto RuntimeStart = FClock::now();
		if (!TestTrue(TEXT("Admit the complete same-sample coverage batch and update all audiences"), Runtime.Coverage(Facts))) { return false; }
		RuntimeUpdate[Frame] = Elapsed(RuntimeStart); Whole[Frame] = Elapsed(Start);
	}
	FRuntimeObservation Observation; const auto MeasuredAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	if (!TestTrue(TEXT("Observe bounded owner reservation"), Runtime.Runtime().TryObserve(Observation) == ERuntimeStatus::Ready)) { return false; }
	AddInfo(FString::Printf(TEXT("NexusBeliefsPerf runtime near=%llu far=%llu frames=%llu reserved_bytes=%llu world_setup_us=%.3f extraction_us=%.3f runtime_allocations=%llu reused_probes=%llu unique=%u reuse_disabled=%u"),
		static_cast<unsigned long long>(NearCount), static_cast<unsigned long long>(FarCount), static_cast<unsigned long long>(Frames), static_cast<unsigned long long>(Observation.Capacity.ReservedBytes),
		static_cast<double>(WorldSetupNs) / 1000, static_cast<double>(ExtractionNs) / 1000, static_cast<unsigned long long>(MeasuredAttempts), static_cast<unsigned long long>(Reused), Unique, DisableReuse));
	const auto Print = [&](const TCHAR* Name, FSeries Values)
	{
		std::sort(Values.begin(), Values.end());
		const double Mean = std::accumulate(Values.begin(), Values.end(), 0.0) / static_cast<double>(Frames);
		AddInfo(FString::Printf(TEXT("NexusBeliefsPerf runtime phase=%s mean_us=%.3f p95_us=%.3f p99_us=%.3f max_us=%.3f"), Name, Mean / 1000,
			static_cast<double>(Values[(Frames * 95 + 99) / 100 - 1]) / 1000, static_cast<double>(Values[(Frames * 99 + 99) / 100 - 1]) / 1000, static_cast<double>(Values.back()) / 1000));
	};
	Print(TEXT("whole_update"), Whole); Print(TEXT("external_nav_validation"), Acquisition); Print(TEXT("physical_coverage"), Probe); Print(TEXT("admission_and_runtime"), RuntimeUpdate);
	AddInfo(TEXT("Evidence sequence is part of the physical cache identity; distinct audience requests perform separate solves. This 8-audience runtime workload is not comparable to the retired 600-host workload."));
	TestEqual(TEXT("Distinct query sequences never reuse or retag physical results"), Reused, std::size_t{0});
	TestEqual(TEXT("Prepared runtime performs no fallible hot allocation"), MeasuredAttempts, std::size_t{0});
	return true;
}
}
#endif
