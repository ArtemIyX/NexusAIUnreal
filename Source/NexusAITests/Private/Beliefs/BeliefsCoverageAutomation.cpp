#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST

#include "BeliefLiveWorld.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefTrack.h"
#include "Foliage/FoliageSnapshot.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "Perception/Beliefs/NexusBeliefsHost.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "Engine/World.h"
#include "Vision/Data/Structs/VisionObservation.h"

namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsCoverageAutomation, "NexusAI.Beliefs.LiveCoverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsCoverageAutomation::RunTest(const FString& /*Parameters*/)
{
	using namespace Beliefs;
	using namespace Foliage;
	FBeliefLiveWorld Fixture;
	if (!TestTrue(TEXT("Build transient world geometry"), Fixture.Build()))
	{
		return false;
	}
	FRecastBeliefNavigation Adapter;
	FBeliefRecastRequest NavRequest;
	NavRequest.World = Fixture.Get();
	NavRequest.Revision = 1;
	NavRequest.BoundsCm = FBox(FVector(0, 0, -100), FVector(600, 600, 100));
	NavRequest.SpacingCm = 100.0;
	if (!TestTrue(TEXT("Publish live navigation"), Adapter.Publish(NavRequest) == EBeliefRecastStatus::Ready))
	{
		return false;
	}
	const RuntimeSupport::TShared<const IBeliefNavigation> Nav = Adapter.Acquire(*Fixture.Get(), 1);
	FBeliefHostSettings Settings;
	Settings.Audience = 17;
	Settings.Listener = {41, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.Filter.LostSigmaM = 2.0;
	FNexusBeliefsHost Host;
	const Vision::FVisionObservation Observation{1, Settings.Audience, Vision::EVisionStage::Glimpse, 1, true,
		Vision::FVisionPositionEstimate{{2.5, 2.5, 0.0}, 1, 1, 500'000}};
	if (!TestTrue(TEXT("Seed distinct hypotheses on live geometry"),
			Nav && Host.Prepare(Settings) == EBeliefStatus::Ok
				&& Host.Update({1, {&Observation, 1}, {}, Settings.VisionEpoch, Nav.get()}) == EBeliefStatus::Ok
				&& Host.GetBeliefs().GetTracks().size() == 1))
	{
		return false;
	}
	const FBeliefTrackHandle Initial = Host.GetBeliefs().GetTracks().front().Handle;
	const std::span<const FBeliefMode> Modes = Host.GetBeliefs().GetModes(Initial);
	if (!TestTrue(TEXT("Obtain a sampled particle hypothesis"), !Modes.empty() && Modes.front().Node != 0))
	{
		return false;
	}
	const FBeliefMode Searched = Modes.front();
	const FFoliageTile Loaded{0, 0, true};
	const FFoliageTile Regional{0, 0, false, 0.01};
	const FFoliageMedium Smoke{1, {0.0, 0.0, -2.0}, {8.0, 8.0, 3.0}, 20.0};
	FFoliageSnapshotInput Input;
	Input.Revision = 1;
	Input.Tiles = {&Loaded, 1};
	FFoliageSnapshotHandle Clear;
	FFoliageSnapshotHandle Opaque;
	FFoliageSnapshotHandle Fallback;
	if (!TestTrue(TEXT("Build a clear measured tile"),
			FFoliageSnapshot::Build(Input, {}, Clear) == EFoliageBuildStatus::Ready))
	{
		return false;
	}
	Input.Revision = 2;
	Input.Environment.SmokeAndGas = {&Smoke, 1};
	if (!TestTrue(TEXT("Build a known opaque volume"),
			FFoliageSnapshot::Build(Input, {}, Opaque) == EFoliageBuildStatus::Ready))
	{
		return false;
	}
	Input.Revision = 3;
	Input.Environment.SmokeAndGas = {};
	Input.Tiles = {&Regional, 1};
	if (!TestTrue(TEXT("Build a regional fallback tile"),
			FFoliageSnapshot::Build(Input, {}, Fallback) == EFoliageBuildStatus::Ready))
	{
		return false;
	}

	FBeliefSearchSample Search{Fixture.Get(), Settings.Audience, {5, 1, 1}, Nav->Revision(), 1, 2,
		{Searched.PositionM, Searched.Node, Searched.Region}, FVector(40, 40, 120), false};
	TestTrue(TEXT("A clear ray without explicit absence is observation only"),
		FNexusBeliefCoverage::Capture(Search, Clear.get()).Kind == EBeliefCoverageKind::Observed);
	FNexusBeliefCoveragePhase Phase(*Fixture.Get(), Search.SampleUs, Search.NavigationRevision, Clear.get());
	const FBeliefCoverageSample Observed = Phase.Capture(Search);
	FBeliefSearchSample Second = Search;
	++Second.Audience;
	++Second.Key.Sequence;
	Second.bHasConfirmedAbsence = true;
	const FBeliefCoverageSample Reused = Phase.Capture(Second);
	TestTrue(TEXT("A reused physical solve preserves the receiving audience, cue key and absence authority"),
		Observed.Kind == EBeliefCoverageKind::Observed && Reused.Kind == EBeliefCoverageKind::ConfirmedEmpty
			&& Reused.Audience == Second.Audience && Reused.Key == Second.Key && Phase.GetReusedProbes() == 1);
	++Second.SampleUs;
	TestTrue(TEXT("A different sample time misses the phase cache"),
		Phase.Capture(Second).Kind == EBeliefCoverageKind::ConfirmedEmpty && Phase.GetReusedProbes() == 1);
	Search.bHasConfirmedAbsence = true;
	Search.FoliageRevision = 2;
	TestTrue(TEXT("A native clear solid ray through opaque media remains unknown"),
		FNexusBeliefCoverage::Capture(Search, Opaque.get()).Kind == EBeliefCoverageKind::Unknown);
	Search.FoliageRevision = 3;
	TestTrue(TEXT("Unloaded regional fallback cannot exclude a hypothesis"),
		FNexusBeliefCoverage::Capture(Search, Fallback.get()).Kind == EBeliefCoverageKind::Unknown);
	Search.FoliageRevision = 1;
	TestTrue(TEXT("Mismatched or missing media remains unknown"),
		FNexusBeliefCoverage::Capture(Search, Opaque.get()).Kind == EBeliefCoverageKind::Unknown
			&& FNexusBeliefCoverage::Capture(Search, nullptr).Kind == EBeliefCoverageKind::Unknown);
	const FWorldInitializationValues WithoutPhysics = FWorldInitializationValues()
														  .CreatePhysicsScene(false)
														  .CreateNavigation(false)
														  .CreateAISystem(false)
														  .AllowAudioPlayback(false)
														  .CreateFXSystem(false);
	UWorld* const NoPhysicsWorld = UWorld::CreateWorld(
		EWorldType::EditorPreview, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &WithoutPhysics);
	if (!TestTrue(TEXT("Create an initialized world without a physics scene"), NoPhysicsWorld != nullptr))
	{
		return false;
	}
	Search.World = NoPhysicsWorld;
	TestTrue(TEXT("A world with no physics scene cannot confirm a clear ray"),
		NoPhysicsWorld->GetPhysicsScene() == nullptr
			&& FNexusBeliefCoverage::Capture(Search, Clear.get()).Kind == EBeliefCoverageKind::Unknown);
	NoPhysicsWorld->DestroyWorld(false);
	Search.World = Fixture.Get();
	Search.ObserverEyeCm.Z = -60.0;
	TestTrue(TEXT("The real collision floor blocks search through it"),
		FNexusBeliefCoverage::Capture(Search, Clear.get()).Kind == EBeliefCoverageKind::Occluded);
	Search.ObserverEyeCm.Z = 120.0;
	const FBeliefCoverageSample Confirmed = FNexusBeliefCoverage::Capture(Search, Clear.get());
	if (!TestTrue(TEXT("Confirmed clear native observation excludes one sampled region"),
			Confirmed.Kind == EBeliefCoverageKind::ConfirmedEmpty
				&& Host.Update({2, {}, {}, 0, Nav.get(), {&Confirmed, 1}}) == EBeliefStatus::Ok
				&& Host.GetBeliefs().GetCounters().CoverageApplied == 1))
	{
		return false;
	}
	for (const FBeliefMode& Mode : Host.GetBeliefs().GetModes(Initial))
	{
		TestTrue(TEXT("Only unsearched native nodes retain modes"), Mode.Node != Searched.Node);
	}
	TestTrue(TEXT("Repeated coverage key does no further work"),
		Host.Update({2, {}, {}, 0, Nav.get(), {&Confirmed, 1}}) == EBeliefStatus::Ok
			&& Host.GetBeliefs().GetCounters().CoverageDuplicates == 1
			&& Host.GetBeliefs().GetCounters().CoverageApplied == 0);
	return true;
}
}

#endif
