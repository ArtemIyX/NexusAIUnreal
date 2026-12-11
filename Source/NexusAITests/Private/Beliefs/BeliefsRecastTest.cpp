#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST

#include "BeliefLiveWorld.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefTrack.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "Perception/Beliefs/BeliefHostSettings.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "Perception/Beliefs/NexusBeliefsHost.h"
#include "Perception/Beliefs/RecastBeliefNavigation.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Vision/Data/Structs/VisionObservation.h"

#include <array>

namespace Nexus::Perception::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsRecastTest, "NexusAI.Beliefs.LiveRecast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBeliefsRecastTest::RunTest(const FString& /*Parameters*/)
{
	using namespace Beliefs;
	FBeliefLiveWorld Fixture;
	if (!TestTrue(TEXT("Build transient Recast fixture outside the update"), Fixture.Build()))
	{
		return false;
	}
	UWorld& World = *Fixture.Get();
	FBeliefRecastRequest Request;
	Request.World = &World;
	Request.Revision = 1;
	Request.BoundsCm = FBox(FVector(-400, -400, -100), FVector(400, 400, 100));
	Request.SpacingCm = 100.0;
	FRecastBeliefNavigation Adapter;
	std::size_t RequiredBytes = 0;
	if (!TestTrue(TEXT("Preflight includes the retained graph and its shared control block"),
			Adapter.MeasurePreparation(Request, RequiredBytes) == EBeliefRecastStatus::Ready && RequiredBytes > 0))
	{
		return false;
	}
	Request.MaxPreparedBytes = RequiredBytes - 1;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		TestTrue(TEXT("One byte below the required footprint fails before allocation"),
			Adapter.Publish(Request) == EBeliefRecastStatus::CapacityExceeded);
	}
	Request.MaxPreparedBytes = RequiredBytes;
	const EBeliefRecastStatus PublishStatus = Adapter.Publish(Request);
	if (!TestTrue(
			TEXT("Publish copied Recast samples and traversable edges"), PublishStatus == EBeliefRecastStatus::Ready))
	{
		AddInfo(FString::Printf(TEXT("Publish status %u"), static_cast<unsigned>(PublishStatus)));
		return false;
	}
	const RuntimeSupport::TShared<const IBeliefNavigation> Lease = Adapter.Acquire(World, 1);
	FBeliefNavLocation Start;
	std::array<FBeliefNavLocation, 4> Adjacent{};
	if (!TestTrue(TEXT("Read projection on a live Recast floor in metres"),
			Lease && Lease->Project({0.0, 0.0, 0.0}, 2.0, Start) == EBeliefNavigationStatus::Available
				&& Lease->Neighbours(Start, Adjacent).Count != 0))
	{
		return false;
	}
	FBeliefNavLocation End;
	TestTrue(TEXT("Move along a validated edge at bounded speed"),
		Lease->Step(Start, Adjacent.front(), 0.5, End) == EBeliefNavigationStatus::Available
			&& End.Region == Start.Region && End.Destination != 0);

	FBeliefHostSettings Settings;
	Settings.Audience = 18;
	Settings.Listener = {41, 1};
	Settings.VisionEpoch = 1;
	Settings.Runtime.Filter.LostSigmaM = 2.0;
	FNexusBeliefsHost Host;
	const Vision::FVisionObservation Observation{2, Settings.Audience, Vision::EVisionStage::Glimpse, 1, true,
		Vision::FVisionPositionEstimate{{0.0, 0.0, 0.0}, 1, 1, 500'000}};
	if (!TestTrue(TEXT("A Lost track seeds hypotheses on the copied graph"),
			Host.Prepare(Settings) == EBeliefStatus::Ok
				&& Host.Update({1, {&Observation, 1}, {}, Settings.VisionEpoch, Lease.get()}) == EBeliefStatus::Ok
				&& Host.GetBeliefs().GetTracks().size() == 1))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Host.GetBeliefs().GetTracks().front().Handle;
	TestTrue(TEXT("Published hypotheses carry physical nav nodes"),
		!Host.GetBeliefs().GetModes(Handle).empty() && Host.GetBeliefs().GetModes(Handle).front().Node != 0);
	++Request.Revision;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		TestTrue(TEXT("Failed nav publication preserves the old revision"),
			Adapter.Publish(Request) == EBeliefRecastStatus::AllocationFailure && Adapter.Acquire(World, 1)
				&& !Adapter.Acquire(World, Request.Revision));
	}
	TestTrue(TEXT("Unknown replacement revision leaves a Gaussian mode"),
		Host.Update({2, {}, {}, 0, nullptr}) == EBeliefStatus::Ok && Host.GetBeliefs().GetModes(Handle).size() == 1
			&& Host.GetBeliefs().GetModes(Handle).front().Node == 0);
	std::span<const FBeliefNavLocation> Ordered;
	TestTrue(TEXT("A tight byte cap retains generic traversal without an adjacency cache"),
		!Lease->TryGetOrderedNeighbours(Start, Ordered) && Lease->Neighbours(Start, Adjacent).Count != 0);
	Request.MaxPreparedBytes = 4 * RequiredBytes;
	TestTrue(TEXT("Acquired nav snapshot stays alive after replacement"),
		Adapter.Publish(Request) == EBeliefRecastStatus::Ready && Lease->Revision() == 1
			&& Adapter.Acquire(World, Request.Revision) && !Adapter.Acquire(World, 1));
	const RuntimeSupport::TShared<const IBeliefNavigation> BeforeInvalidation =
		Adapter.Acquire(World, Request.Revision);
	TestTrue(TEXT("Prepared adjacency reuses the same ordered neighbours"),
		BeforeInvalidation && BeforeInvalidation->TryGetOrderedNeighbours(Start, Ordered)
			&& Ordered.size() == Lease->Neighbours(Start, Adjacent).Count && !Ordered.empty()
			&& Ordered.front().Node == Adjacent.front().Node);
	UNavigationSystemV1* const Navigation = UNavigationSystemV1::GetCurrent(&World);
	ARecastNavMesh* const Mesh =
		Navigation != nullptr
			? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
			: nullptr;
	if (!TestTrue(TEXT("Same native Recast object supplies its rebuild signal"), Mesh != nullptr && BeforeInvalidation))
	{
		return false;
	}
	Navigation->Build();
	constexpr float SetupDeltaSeconds = 1.0F / 60.0F;
	Navigation->Tick(SetupDeltaSeconds);
	TestTrue(TEXT("A native rebuild fences new leases while retaining acquired neighbour data"),
		Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) == Mesh
			&& !Adapter.Acquire(World, Request.Revision) && BeforeInvalidation->Revision() == Request.Revision
			&& BeforeInvalidation->Neighbours(Start, Adjacent).Count != 0);
	return true;
}
}

#endif
