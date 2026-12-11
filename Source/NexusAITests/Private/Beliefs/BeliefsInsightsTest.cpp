#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST

#include "BeliefLiveWorld.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefTiming.h"
#include "Foliage/FoliageSnapshot.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "Perception/Beliefs/BeliefHostCounters.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "Perception/Beliefs/NexusBeliefsHost.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "Vision/Data/Structs/VisionObservation.h"
#include "HAL/PlatformMisc.h"

#if NEXUSBELIEFS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <numeric>
#include <vector>

namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsInsightsWorkload, "NexusAI.Beliefs.Insights.Workload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FBeliefLiveBenchmark final
{
public:
	[[nodiscard]] static bool Run(FAutomationTestBase& Test);

private:
	static constexpr std::size_t NearCount = 100;
	static constexpr std::size_t FarCount = 500;
	static constexpr std::size_t Frames = 120;
	static constexpr std::size_t RefreshFrames = 4;
	static constexpr Beliefs::FBeliefTimeUs StepUs = 100'000;
	static constexpr double NsPerUs = 1000.0;
	using FClock = std::chrono::steady_clock;
	using FSeries = std::array<std::uint64_t, Frames>;

	[[nodiscard]] static FBeliefHostSettings HostSettings(std::size_t Index) noexcept;
	[[nodiscard]] static std::uint64_t Elapsed(FClock::time_point Start) noexcept;
	static void Print(FAutomationTestBase& Test, const TCHAR* Phase, FSeries Series);
};

FBeliefHostSettings FBeliefLiveBenchmark::HostSettings(const std::size_t Index) noexcept
{
	FBeliefHostSettings Settings;
	Settings.Audience = Index + 1;
	Settings.Listener = {Index + 1, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.Filter.LostSigmaM = 2.0;
	Settings.Runtime.MaxLatenessUs = 1'000'000;
	Settings.Runtime.MaxRetainedEvidence = 32;
	Settings.Runtime.MaxEvidencePerUpdate = 8;
	Settings.MaxHearingCues = 4;
	Settings.MaxVisionRoutes = 8;
	Settings.Runtime.Particles.MaxParticles = 48;
	Settings.Runtime.Coverage.MaxRetainedSamples = 32;
	Settings.Runtime.Coverage.MaxSamplesPerUpdate = 8;
	if (Index >= NearCount)
	{
		Settings.Runtime.MaxTracks = 4;
		Settings.Runtime.Particles.MaxParticles = 0;
		Settings.Runtime.Coverage.MaxRetainedSamples = 0;
		Settings.Runtime.Coverage.MaxSamplesPerUpdate = 0;
	}
	return Settings;
}

std::uint64_t FBeliefLiveBenchmark::Elapsed(const FClock::time_point Start) noexcept
{
	return static_cast<std::uint64_t>(
		std::chrono::duration_cast<std::chrono::nanoseconds>(FClock::now() - Start).count());
}

bool FBeliefLiveBenchmark::Run(FAutomationTestBase& Test)
{
	using namespace Beliefs;
	using namespace Foliage;

	const FClock::time_point SetupStart = FClock::now();
	FBeliefLiveWorld Fixture;
	if (!Test.TestTrue(TEXT("Generate the transient world before measuring"), Fixture.Build()))
	{
		return false;
	}
	const std::uint64_t WorldSetup = Elapsed(SetupStart);
	const FClock::time_point ExtractStart = FClock::now();
	FRecastBeliefNavigation Adapter;
	FBeliefRecastRequest NavRequest;
	NavRequest.World = Fixture.Get();
	NavRequest.Revision = 1;
	NavRequest.BoundsCm = FBox(FVector(0, 0, -100), FVector(600, 600, 100));
	NavRequest.SpacingCm = 100.0;
	if (!Test.TestTrue(TEXT("Extract real Recast geometry outside frame timing"),
			Adapter.Publish(NavRequest) == EBeliefRecastStatus::Ready))
	{
		return false;
	}
	const std::uint64_t Extraction = Elapsed(ExtractStart);
	const RuntimeSupport::TShared<const IBeliefNavigation> Initial = Adapter.Acquire(*Fixture.Get(), 1);
	FBeliefNavLocation SearchPoint;
	if (!Test.TestTrue(TEXT("Find a projected live sampling point"),
			Initial && Initial->Project({2.5, 2.5, 0.0}, 2.0, SearchPoint) == EBeliefNavigationStatus::Available))
	{
		return false;
	}
	const FFoliageTile Loaded{0, 0, true};
	FFoliageSnapshotInput Input;
	Input.Revision = 1;
	Input.Tiles = {&Loaded, 1};
	FFoliageSnapshotHandle Foliage;
	if (!Test.TestTrue(TEXT("Cook a loaded Foliage snapshot outside frame timing"),
			FFoliageSnapshot::Build(Input, {}, Foliage) == EFoliageBuildStatus::Ready))
	{
		return false;
	}

	std::vector<std::unique_ptr<FNexusBeliefsHost>> Hosts;
	Hosts.reserve(NearCount + FarCount);
	std::size_t PreparedBytes = 0;
	for (std::size_t Index = 0; Index < NearCount + FarCount; ++Index)
	{
		std::unique_ptr<FNexusBeliefsHost> Host = std::make_unique<FNexusBeliefsHost>();
		if (Host->Prepare(HostSettings(Index)) != EBeliefStatus::Ok)
		{
			return Test.TestTrue(TEXT("Prepare bounded mixed population"), false);
		}
		PreparedBytes += Host->GetCounters().PreparedBytes;
		Hosts.push_back(std::move(Host));
	}

	FSeries Whole{}, Acquisition{}, Probe{}, HostOther{}, Association{}, Gaussian{}, Prediction{}, Coverage{};
	std::size_t Visits = 0;
	std::size_t NavCalls = 0;
	std::size_t Checked = 0;
	std::size_t Qualified = 0;
	std::size_t Reused = 0;
	const bool bUseUniqueOrigins =
		FPlatformMisc::GetEnvironmentVariable(TEXT("NEXUSBELIEFS_BENCH_UNIQUE_ORIGINS")) == TEXT("1");
	const bool bDisableReuse =
		FPlatformMisc::GetEnvironmentVariable(TEXT("NEXUSBELIEFS_BENCH_DISABLE_REUSE")) == TEXT("1");
	const std::size_t AllocationsBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Frame = 0; Frame < Frames; ++Frame)
	{
#if NEXUSBELIEFS_INSIGHTS
		TRACE_CPUPROFILER_EVENT_SCOPE(NexusBeliefsWorkload_Frame);
#endif
		const FClock::time_point Start = FClock::now();
		const RuntimeSupport::TShared<const IBeliefNavigation> Nav = Adapter.Acquire(*Fixture.Get(), 1);
		Acquisition[Frame] = Elapsed(Start);
		if (!Nav)
		{
			return Test.TestTrue(TEXT("Recast lease stays available during measurement"), false);
		}
		const FBeliefTimeUs Now = Frame * StepUs;
		FNexusBeliefCoveragePhase CoveragePhase(*Fixture.Get(), Now, Nav->Revision(), Foliage.get());
		for (std::size_t Index = 0; Index < Hosts.size(); ++Index)
		{
			const bool bIsNear = Index < NearCount;
			const FBeliefAudienceId Audience = Index + 1;
			const Vision::FVisionObservation Observation{1, Audience, Vision::EVisionStage::Glimpse, Now, true,
				Vision::FVisionPositionEstimate{{2.5, 2.5, 0.0}, Frame + 1, Now, Now + StepUs}};
			const bool bHasVision = Frame % RefreshFrames == 0;
			const std::span<const Vision::FVisionObservation> Sightings =
				bHasVision ? std::span<const Vision::FVisionObservation>{&Observation, 1}
						   : std::span<const Vision::FVisionObservation>{};
			FBeliefCoverageSample Observed;
			const bool bHasProbe = bIsNear && !bHasVision;
			if (bHasProbe)
			{
				const FClock::time_point ProbeStart = FClock::now();
				const FBeliefSearchSample Search{Fixture.Get(), Audience, {3, 1, Frame}, Nav->Revision(),
					Foliage->GetRevision(), Now, SearchPoint,
					FVector(bUseUniqueOrigins ? 40.0 + static_cast<double>(Index) : 40.0, 40.0, 120.0), true};
				Observed = bDisableReuse ? FNexusBeliefCoverage::Capture(Search, Foliage.get())
										 : CoveragePhase.Capture(Search);
				Probe[Frame] += Elapsed(ProbeStart);
				Qualified += Observed.Kind == EBeliefCoverageKind::ConfirmedEmpty ? 1 : 0;
			}
			const std::span<const FBeliefCoverageSample> Samples =
				bHasProbe ? std::span<const FBeliefCoverageSample>{&Observed, 1}
						  : std::span<const FBeliefCoverageSample>{};
			FBeliefTiming Timing;
			const FClock::time_point HostStart = FClock::now();
			if (Hosts[Index]->Update({Now, Sightings, {}, 1, bIsNear ? Nav.get() : nullptr, Samples, &Timing})
				!= EBeliefStatus::Ok)
			{
				return Test.TestTrue(TEXT("Live mixed update respects the prepared bound"), false);
			}
			const std::uint64_t HostElapsed = Elapsed(HostStart);
			HostOther[Frame] += HostElapsed > Timing.UpdateNs ? HostElapsed - Timing.UpdateNs : 0;
			Association[Frame] += Timing.AssociationNs;
			Gaussian[Frame] += Timing.GaussianNs;
			Prediction[Frame] += Timing.PredictionNs;
			Coverage[Frame] += Timing.CoverageNs;
			const FBeliefCounters Work = Hosts[Index]->GetBeliefs().GetCounters();
			Visits += Work.AssociationCandidates;
			NavCalls += Work.NavQueries;
			Checked += Work.CoverageChecks;
		}
		Reused += CoveragePhase.GetReusedProbes();
		Whole[Frame] = Elapsed(Start);
	}
	const std::size_t Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - AllocationsBefore;
	Test.AddInfo(FString::Printf(
		TEXT("NexusBeliefsPerf live: near=%llu far=%llu frames=%llu prepared_bytes=%llu "
			 "world_setup_us=%.3f recast_extract_us=%.3f association_visits=%llu nav_queries=%llu coverage_checks=%llu "
			 "confirmed_probes=%llu runtime_allocations=%llu reused_probes=%llu"),
		static_cast<unsigned long long>(NearCount), static_cast<unsigned long long>(FarCount),
		static_cast<unsigned long long>(Frames), static_cast<unsigned long long>(PreparedBytes),
		static_cast<double>(WorldSetup) / NsPerUs, static_cast<double>(Extraction) / NsPerUs,
		static_cast<unsigned long long>(Visits), static_cast<unsigned long long>(NavCalls),
		static_cast<unsigned long long>(Checked), static_cast<unsigned long long>(Qualified),
		static_cast<unsigned long long>(Allocations), static_cast<unsigned long long>(Reused)));
	const std::size_t ExpectedReuse =
		bUseUniqueOrigins || bDisableReuse ? 0 : (Frames - Frames / RefreshFrames) * (NearCount - 1);
	if (!Test.TestEqual(TEXT("Only exact phase-local duplicate probes are reused"), Reused, ExpectedReuse))
	{
		return false;
	}
	Print(Test, TEXT("whole"), Whole);
	Print(Test, TEXT("recast acquire"), Acquisition);
	Print(Test, TEXT("solid and foliage"), Probe);
	Print(Test, TEXT("host outside core"), HostOther);
	Print(Test, TEXT("association"), Association);
	Print(Test, TEXT("gaussian"), Gaussian);
	Print(Test, TEXT("prediction"), Prediction);
	Print(Test, TEXT("coverage"), Coverage);
	return Test.TestTrue(TEXT("Measured live physical work and no runtime allocation"),
		Visits > 0 && NavCalls > 0 && Checked > 0 && Qualified > 0 && Allocations == 0);
}

void FBeliefLiveBenchmark::Print(FAutomationTestBase& Test, const TCHAR* const Phase, FSeries Series)
{
	std::sort(Series.begin(), Series.end());
	constexpr std::size_t P95Index = (Frames * 95 + 99) / 100 - 1;
	constexpr std::size_t P99Index = (Frames * 99 + 99) / 100 - 1;
	const double Mean = std::accumulate(Series.begin(), Series.end(), 0.0) / static_cast<double>(Frames);
	Test.AddInfo(
		FString::Printf(TEXT("NexusBeliefsPerf live phase=%s mean_us=%.3f p95_us=%.3f p99_us=%.3f max_us=%.3f"), Phase,
			Mean / NsPerUs, static_cast<double>(Series[P95Index]) / NsPerUs,
			static_cast<double>(Series[P99Index]) / NsPerUs, static_cast<double>(Series.back()) / NsPerUs));
}

bool FBeliefsInsightsWorkload::RunTest(const FString& /*Parameters*/)
{
	return FBeliefLiveBenchmark::Run(*this);
}
}

#endif
