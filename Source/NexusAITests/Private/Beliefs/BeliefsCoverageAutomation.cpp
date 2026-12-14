#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "BeliefLiveWorld.h"
#include "BeliefRuntimeFixture.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/BeliefSearchSample.h"
#include "Perception/Beliefs/NexusBeliefCoveragePhase.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "Foliage/FoliageSnapshot.h"
#include "Engine/World.h"
namespace Nexus::Perception::Tests
{
using namespace AIRuntime;
using namespace Beliefs;
using namespace Foliage;
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsCoverageAutomation, "NexusAI.Beliefs.LiveCoverage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsCoverageAutomation::RunTest(const FString&)
{
	FBeliefLiveWorld World; FRecastBeliefNavigation Adapter;
	if (!TestTrue(TEXT("Build real collision and navigation fixture"), World.Build())) { return false; }
	FBeliefRecastRequest Request; Request.World = World.Get(); Request.Key = {1, 1};
	Request.BoundsCm = FBox(FVector(-400, -400, -100), FVector(400, 400, 100)); Request.SpacingCm = 100;
	FBeliefNavigationLease Nav;
	if (!TestTrue(TEXT("Capture concrete navigation"), Adapter.Publish(Request) == EBeliefRecastStatus::Ready
		&& Adapter.Acquire(*World.Get(), 1, Nav) == EBeliefRecastStatus::Ready)) { return false; }
	FBeliefRuntimeFixture Runtime; FRuntimeAudienceKey Audience, Unauthorised;
	if (!TestTrue(TEXT("Register separate absence authorities"), Runtime.Prepare(FBeliefRuntimeFixture::Config())
		&& Runtime.Register(17, EBeliefAbsenceAuthority::ConfirmedSearch, Audience) && Runtime.SelectNavigation(Audience, Nav)
		&& Runtime.Register(18, EBeliefAbsenceAuthority::None, Unauthorised) && Runtime.SelectNavigation(Unauthorised, Nav)
		&& Runtime.Observe(Audience, {2.5, 2.5, 0}) && Runtime.Step(100) && Runtime.ReadFrame() && !Runtime.Frame().Modes.empty())) { return false; }
	FBeliefMode Searched;
	for (const auto& Track : Runtime.Frame().Tracks)
	{
		if (Track.Audience == Audience && Track.ModeCount != 0) { Searched = Runtime.Frame().Modes[Track.ModeOffset]; }
	}
	if (!TestTrue(TEXT("A native hypothesis is available to search"), Searched.Node != 0)) { return false; }
	const FFoliageTile Loaded{0, 0, true}, Regional{0, 0, false, .01};
	const FFoliageMedium Smoke{1, {0, 0, -2}, {8, 8, 3}, 20};
	FFoliageSnapshotInput Input; Input.Revision = 1; Input.Tiles = std::span{&Loaded, std::size_t{1}};
	FFoliageSnapshotHandle Clear, Opaque, Fallback;
	if (!TestTrue(TEXT("Prepare exact measured clear medium"), FFoliageSnapshot::Build(Input, {}, Clear) == EFoliageBuildStatus::Ready)) { return false; }
	Input.Revision = 2; Input.Environment.SmokeAndGas = std::span{&Smoke, std::size_t{1}};
	if (!TestTrue(TEXT("Prepare opaque medium"), FFoliageSnapshot::Build(Input, {}, Opaque) == EFoliageBuildStatus::Ready)) { return false; }
	Input.Revision = 3; Input.Environment.SmokeAndGas = {}; Input.Tiles = std::span{&Regional, std::size_t{1}};
	if (!TestTrue(TEXT("Prepare unloaded regional fallback"), FFoliageSnapshot::Build(Input, {}, Fallback) == EFoliageBuildStatus::Ready)) { return false; }
	FBeliefSearchSample Search; Search.World = World.Get(); Search.Audience = Audience; Search.Key = {5, 1, 1}; Search.Navigation = Nav->GetKey();
	Search.FoliageRevision = 1; Search.SampleUs = Runtime.NextSampleUs(); Search.SearchedPoint = {Searched.PositionM, Searched.Node, Searched.Region}; Search.ObserverEyeCm = FVector(40, 40, 120);
	FNexusBeliefCoveragePhase Phase(*World.Get(), Search.SampleUs, Search.Navigation, Clear.get());
	const auto Observed = Phase.Capture(Search);
	const auto DuplicateProbe = Phase.Capture(Search);
	FBeliefSearchSample Other = Search; Other.Audience = Unauthorised; ++Other.Key.Sequence; Other.AbsenceClaim = EBeliefAbsenceClaim::ConfirmedSearch;
	const auto Reused = Phase.Capture(Other);
	TestTrue(TEXT("Cache reuses exact query identity and never retags another sequence"), Phase.GetReusedProbes() == 1
		&& Observed.Solid == EBeliefSolidFact::Clear && Observed.ActualMediaStatus == ETransmittanceStatus::Exact
		&& DuplicateProbe.ActualMediaSequence == Observed.ActualMediaSequence
		&& Observed.AbsenceClaim == EBeliefAbsenceClaim::None && Reused.Audience == Other.Audience && Reused.Evidence == Other.Key
		&& Reused.ActualMediaSequence == Other.Key.Sequence && Reused.AbsenceClaim == EBeliefAbsenceClaim::ConfirmedSearch);
	const auto Submit = [&](FRuntimeBeliefCoverageFact Fact)
	{
		FRuntimeBeliefsCommand Command; Command.Kind = ERuntimeBeliefsCommand::SubmitCoverage; Command.Audience = Fact.Audience; Command.Coverage = Fact;
		FRuntimeBeliefsReply Reply;
		return Runtime.Beliefs(Command, Reply) && Reply.Disposition == ECognitionDisposition::Ready && Runtime.ReadFrame();
	};
	if (!TestTrue(TEXT("Clear physical evidence alone remains observation"), Submit(Observed) && !Runtime.Frame().Audiences.empty() && Runtime.Frame().Audiences[0].Counters.CoverageApplied == 0)) { return false; }
	Other.SampleUs = Runtime.NextSampleUs(); ++Other.Key.Sequence;
	if (!TestTrue(TEXT("A raw claim cannot upgrade registered authority"), Submit(FNexusBeliefCoverage::Capture(Other, Clear.get())))) { return false; }
	for (const auto& State : Runtime.Frame().Audiences) { TestTrue(TEXT("Unauthorised absence does not exclude"), State.Counters.CoverageApplied == 0); }
	Search.AbsenceClaim = EBeliefAbsenceClaim::ConfirmedSearch;
	Search.SampleUs = Runtime.NextSampleUs(); ++Search.Key.Sequence; Search.FoliageRevision = 2;
	const auto OpaqueFact = FNexusBeliefCoverage::Capture(Search, Opaque.get());
	TestTrue(TEXT("Real opaque media is not fabricated as clear"), OpaqueFact.Solid == EBeliefSolidFact::Clear && OpaqueFact.Transmittance < .35);
	if (!TestTrue(TEXT("Opaque evidence cannot confirm absence"), Submit(OpaqueFact))) { return false; }
	Search.SampleUs = Runtime.NextSampleUs(); ++Search.Key.Sequence; Search.FoliageRevision = 3;
	const auto FallbackFact = FNexusBeliefCoverage::Capture(Search, Fallback.get());
	TestTrue(TEXT("Actual regional fallback status survives capture"), FallbackFact.ActualMediaStatus == ETransmittanceStatus::RegionalFallback);
	if (!TestTrue(TEXT("Regional fallback is conservatively unknown to runtime"), Submit(FallbackFact))) { return false; }
	Search.FoliageRevision = 1; Search.SampleUs = Runtime.NextSampleUs(); ++Search.Key.Sequence;
	const auto Missing = FNexusBeliefCoverage::Capture(Search, nullptr);
	const auto Mismatch = FNexusBeliefCoverage::Capture(Search, Opaque.get());
	TestTrue(TEXT("Missing and mismatched media preserve physical uncertainty"), Missing.ActualMediaStatus == ETransmittanceStatus::Unavailable && Mismatch.ActualMediaRevision != Mismatch.ExpectedMediaRevision);
	if (!TestTrue(TEXT("Missing media stays unknown after admission"), Submit(Missing))) { return false; }
	Search.SampleUs = Runtime.NextSampleUs(); ++Search.Key.Sequence;
	if (!TestTrue(TEXT("Mismatched media stays unknown after admission"), Submit(FNexusBeliefCoverage::Capture(Search, Opaque.get())))) { return false; }
	const FWorldInitializationValues WithoutPhysics = FWorldInitializationValues().CreatePhysicsScene(false).CreateNavigation(false)
		.AllowAudioPlayback(false).CreateAISystem(false).CreateFXSystem(false);
	UWorld* NoPhysicsWorld = UWorld::CreateWorld(EWorldType::Editor, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &WithoutPhysics);
	if (!TestTrue(TEXT("Build a native world without physics"), NoPhysicsWorld != nullptr)) { return false; }
	Search.World = NoPhysicsWorld;
	TestTrue(TEXT("Missing native physics never fabricates a clear solid ray"), FNexusBeliefCoverage::Capture(Search, Clear.get()).Solid == EBeliefSolidFact::Unknown);
	NoPhysicsWorld->DestroyWorld(false); Search.World = World.Get();
	Search.ObserverEyeCm.Z = -60;
	TestTrue(TEXT("Actual native collision blocks search through the floor"), FNexusBeliefCoverage::Capture(Search, Clear.get()).Solid == EBeliefSolidFact::Blocked);
	Search.ObserverEyeCm.Z = 120;
	const auto Stale = FNexusBeliefCoverage::Capture(Search, Clear.get());
	if (!TestTrue(TEXT("Delay a sampled physical fact"), Runtime.Step() && Submit(Stale))) { return false; }
	for (const auto& State : Runtime.Frame().Audiences) { TestTrue(TEXT("Old sample was not retimestamped"), State.Counters.CoverageApplied == 0); }
	Search.SampleUs = Runtime.NextSampleUs(); ++Search.Key.Sequence;
	if (!TestTrue(TEXT("Only registered explicit current exact search confirms absence"), Submit(FNexusBeliefCoverage::Capture(Search, Clear.get())))) { return false; }
	bool Applied = false;
	for (const auto& State : Runtime.Frame().Audiences) { if (State.Key == Audience) { Applied = State.Counters.CoverageApplied == 1; } }
	TestTrue(TEXT("Admitted exact physical coverage reaches the kernel once"), Applied);
	return true;
}
}
#endif
