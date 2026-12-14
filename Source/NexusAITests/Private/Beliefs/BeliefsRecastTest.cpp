#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "BeliefLiveWorld.h"
#include "BeliefRuntimeFixture.h"
#include "Beliefs/Beliefs.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefUpdate.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include <array>
#include <thread>
namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsRecastTest, "NexusAI.Beliefs.LiveRecast", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsRecastTest::RunTest(const FString&)
{
	using namespace Beliefs;
	FBeliefLiveWorld World;
	if (!TestTrue(TEXT("Build physical Recast on the game thread"), World.Build())) { return false; }
	FBeliefRecastRequest Request; Request.World = World.Get(); Request.Key = {1, 1};
	Request.BoundsCm = FBox(FVector(-400, -400, -100), FVector(400, 400, 100)); Request.SpacingCm = 100;
	auto Adapter = RuntimeSupport::TryMakeUnique<FRecastBeliefNavigation>();
	std::size_t UpperBound = 0;
	if (!TestTrue(TEXT("Documented conservative candidate bound"), Adapter && Adapter->MeasurePreparation(Request, UpperBound) == EBeliefRecastStatus::Ready
		&& UpperBound == Request.MaxPreparedBytes && Adapter->Publish(Request) == EBeliefRecastStatus::Ready)) { return false; }
	FBeliefNavigationLease Lease;
	if (!TestTrue(TEXT("Acquire only the concrete immutable graph"), Adapter->Acquire(*World.Get(), 1, Lease) == EBeliefRecastStatus::Ready && Lease)) { return false; }
	const auto* Original = Lease.get();
	Request.Key.Revision = 2;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		TestTrue(TEXT("Failed candidate preserves the old publication"), Adapter->Publish(Request) == EBeliefRecastStatus::AllocationFailure);
	}
	TestTrue(TEXT("Failed acquire preserves the caller lease"), Adapter->Acquire(*World.Get(), 2, Lease) == EBeliefRecastStatus::Unknown && Lease.get() == Original);
	const auto Budget = Request.MaxPreparedBytes;
	const auto Stats = Lease->GetStats();
	const auto MandatoryPurePeak = Stats.ReservedBytes - Stats.OptionalCacheBytes + Stats.ColdScratchBytes;
	if (!TestTrue(TEXT("Measure actual mandatory pure snapshot peak independently of optional adjacency"), MandatoryPurePeak > 0)) { return false; }
	Request.MaxPreparedBytes = MandatoryPurePeak - 1;
	TestTrue(TEXT("A combined candidate budget below mandatory pure peak cannot replace active state"), Adapter->Publish(Request) == EBeliefRecastStatus::CapacityExceeded
		&& Adapter->Acquire(*World.Get(), 1, Lease) == EBeliefRecastStatus::Ready && Lease.get() == Original);
	Request.MaxPreparedBytes = Budget;
	if (!TestTrue(TEXT("Fresh revision replaces only the extractor publication"), Adapter->Publish(Request) == EBeliefRecastStatus::Ready && Lease->Revision() == 1)) { return false; }
	// The runtime also consumes this factory-owned graph, without retaining its native extractor.
	{
		FBeliefRuntimeFixture Runtime; AIRuntime::FRuntimeAudienceKey Audience;
		if (!TestTrue(TEXT("Select native graph through admitted runtime input"), Runtime.Prepare(FBeliefRuntimeFixture::Config())
			&& Runtime.Register(17, AIRuntime::EBeliefAbsenceAuthority::None, Audience) && Runtime.SelectNavigation(Audience, Lease)
			&& Runtime.Observe(Audience, {2.5, 2.5, 0}) && Runtime.Step(100) && Runtime.ReadFrame() && !Runtime.Frame().Modes.empty())) { return false; }
		TestTrue(TEXT("Explicit missing navigation keeps Gaussian memory"), Runtime.SelectNavigation(Audience, {}) && Runtime.ReadFrame()
			&& !Runtime.Frame().Tracks.empty() && Runtime.Frame().Modes.size() == 1 && Runtime.Frame().Modes.front().Node == 0);
	}
	{
		FBeliefNavigationLease Current;
		if (!TestTrue(TEXT("Acquire current publication before native rebuild"), Adapter->Acquire(*World.Get(), 2, Current) == EBeliefRecastStatus::Ready)) { return false; }
		UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World.Get());
		ARecastNavMesh* Mesh = Navigation != nullptr ? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
		if (!TestTrue(TEXT("Keep the real native navigation source"), Mesh != nullptr)) { return false; }
		const auto* BeforeInvalidation = Current.get();
		Navigation->Build(); Navigation->Tick(1.0F / 60.0F);
		TestTrue(TEXT("Actual native rebuild fences acquisition while preserving caller lease"), Adapter->Acquire(*World.Get(), 2, Current) == EBeliefRecastStatus::Unknown
			&& Current.get() == BeforeInvalidation && Current->Revision() == 2);
	}
	Adapter.reset(); World.Reset();
	struct FWorkerProof
	{
		bool bUnique = false;
		EBeliefNavigationStatus Project = EBeliefNavigationStatus::Unknown, Neighbours = EBeliefNavigationStatus::Unknown, Step = EBeliefNavigationStatus::Unknown;
		std::size_t NeighbourCount = 0;
		EBeliefStatus Prepared = EBeliefStatus::NotPrepared, Seeded = EBeliefStatus::NotPrepared, Lost = EBeliefStatus::NotPrepared, Predicted = EBeliefStatus::NotPrepared;
		EBeliefTrackState StateAfterLoss = EBeliefTrackState::None;
		std::uint64_t ParticleTracks = 0, ParticleWork = 0, NavQueries = 0;
	} Proof;
	bool ReleasedOnOtherThread = false;
	std::thread Worker([Retained = std::move(Lease), &Proof, &ReleasedOnOtherThread]() mutable
	{
		FBeliefNavLocation Start, End; std::array<FBeliefNavLocation, 4> Adjacent{};
		Proof.bUnique = Retained.IsUnique(); Proof.Project = Retained->Project({0, 0, 0}, 2, Start);
		if (Proof.Project == EBeliefNavigationStatus::Available)
		{
			const auto Neighbours = Retained->Neighbours(Start, Adjacent); Proof.Neighbours = Neighbours.Status; Proof.NeighbourCount = Neighbours.Count;
			if (Neighbours.Count != 0) { Proof.Step = Retained->Step(Start, Adjacent.front(), 2, End); }
		}
		FBeliefs Kernel; FBeliefSettings Settings;
		const FBeliefEvidence Report{17, {1, 1, 1}, 0, 0, EBeliefEvidenceKind::Report, FBeliefPosition{{0, 0, 0}, 2}};
		Proof.Prepared = Kernel.Prepare(17, Settings);
		if (Proof.Prepared == EBeliefStatus::Ok) { Proof.Seeded = Kernel.Update({0, std::span{&Report, std::size_t{1}}, Retained.get()}); }
		if (Proof.Seeded == EBeliefStatus::Ok)
		{
			Proof.Lost = Kernel.Update({Settings.Filter.LostAfterUs, {}, Retained.get()});
			if (Proof.Lost == EBeliefStatus::Ok && !Kernel.GetTracks().empty()) { Proof.StateAfterLoss = Kernel.GetTracks().front().State; }
			if (Proof.Lost == EBeliefStatus::Ok) { Proof.Predicted = Kernel.Update({Settings.Filter.LostAfterUs + Settings.Particles.IntervalUs, {}, Retained.get()}); }
			const auto Counters = Kernel.GetCounters(); Proof.ParticleTracks = Counters.ParticleTracks; Proof.ParticleWork = Counters.ParticleWork; Proof.NavQueries = Counters.NavQueries;
		}
		std::thread FinalRelease([Last = std::move(Retained), &ReleasedOnOtherThread]() mutable
		{
			ReleasedOnOtherThread = Last.IsUnique(); Last.reset();
		});
		FinalRelease.join();
	});
	Worker.join();
	AddInfo(FString::Printf(TEXT("Destroyed-world worker proof unique=%u project=%u neighbours=%u/%llu step=%u prepare=%u seed=%u lost=%u state=%u prediction=%u particle_tracks=%llu work=%llu nav_queries=%llu"),
		Proof.bUnique, static_cast<unsigned>(Proof.Project), static_cast<unsigned>(Proof.Neighbours), static_cast<unsigned long long>(Proof.NeighbourCount), static_cast<unsigned>(Proof.Step),
		static_cast<unsigned>(Proof.Prepared), static_cast<unsigned>(Proof.Seeded), static_cast<unsigned>(Proof.Lost), static_cast<unsigned>(Proof.StateAfterLoss), static_cast<unsigned>(Proof.Predicted),
		static_cast<unsigned long long>(Proof.ParticleTracks), static_cast<unsigned long long>(Proof.ParticleWork), static_cast<unsigned long long>(Proof.NavQueries)));
	TestTrue(TEXT("Destroyed extractor leaves unique pure worker ownership"), Proof.bUnique);
	TestTrue(TEXT("Pure projection remains available after actual world destruction"), Proof.Project == EBeliefNavigationStatus::Available);
	TestTrue(TEXT("Pure neighbour query retains copied traversable edges"), Proof.Neighbours == EBeliefNavigationStatus::Available && Proof.NeighbourCount != 0);
	TestTrue(TEXT("Pure step traverses copied geometry after world destruction"), Proof.Step == EBeliefNavigationStatus::Available);
	TestTrue(TEXT("Worker prepares the real belief kernel"), Proof.Prepared == EBeliefStatus::Ok);
	TestTrue(TEXT("Worker admits sampled report evidence"), Proof.Seeded == EBeliefStatus::Ok);
	TestTrue(TEXT("Real configured loss time admits particle hypotheses"), Proof.Lost == EBeliefStatus::Ok && Proof.StateAfterLoss == EBeliefTrackState::Lost);
	TestTrue(TEXT("A subsequent configured interval performs actual particle prediction and navigation queries"), Proof.Predicted == EBeliefStatus::Ok && Proof.ParticleTracks != 0 && Proof.ParticleWork != 0 && Proof.NavQueries != 0);
	TestTrue(TEXT("Last concrete lease releases on a different worker thread"), ReleasedOnOtherThread);
	return true;
}
}
#endif
