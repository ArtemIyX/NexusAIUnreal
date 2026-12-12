#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Misc/AutomationTest.h"
#include <array>
#include <limits>

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativePhysicsTest, "NexusAI.Spatial.Native.Physics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativePhysicsTest::RunTest(const FString&)
{
	INexusSpatialPhysicsFactory* Factory = FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>();
	if (!Factory)
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable NexusPhysicsQueryUnreal to run the native trace fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	if (!TestTrue(TEXT("Create a collision-enabled game world"), World.Start()))
	{
		return false;
	}
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Physics;
	if (!TestTrue(TEXT("Create a world-local UE trace provider"),
		Factory->Create(*World.GetWorld(), Physics) == ESpatialStatus::Ready && Physics))
	{
		return false;
	}
	World.TrackPhysics(Physics);
	constexpr FSpatialRevision Revision{{1, 1}, 1, 1, 1};
	constexpr std::array<FSpatialRay, 2> Rays{{{{-2, 0, 1}, {2, 0, 1}}, {{-2, 0, 4}, {2, 0, 4}}}};
	const std::array<FSpatialRay, 2> Invalid{{Rays[0], {Rays[1].Start, Rays[1].Start}}};
	constexpr double Huge = std::numeric_limits<double>::max();
	const std::array<FSpatialRay, 2> HugeLastRay{{Rays[0], {Rays[1].Start, {Huge, 0, 0}}}};
	const std::array<FSpatialRay, 2> OutsideWorld{{Rays[0],
		{Rays[1].Start, {FSpatialUnrealCoordinates::MaxMetres + 1.0, 0, 0}}}};
	const FSpatialTicket Sentinel{3, 5};
	FSpatialTicket First = Sentinel;
	TestTrue(TEXT("Unannounced revision cannot publish a ticket"),
		Physics->SubmitRays({Revision, Rays}, First) == ESpatialStatus::StaleRevision && First == Sentinel);
	TestTrue(TEXT("Initial tile revision binds the provider world"),
		Physics->SetTileRevision(Revision.Key, &Revision) == ESpatialStatus::Ready);
	FSpatialRevision WrongWorld = Revision;
	++WrongWorld.Key.World;
	TestTrue(TEXT("A different portable world cannot update or submit work"),
		Physics->SetTileRevision(WrongWorld.Key, &WrongWorld) == ESpatialStatus::StaleRevision
			&& Physics->SubmitRays({WrongWorld, Rays}, First) == ESpatialStatus::StaleRevision && First == Sentinel);
	TestTrue(TEXT("Reject malformed and overflowing last rays before ticket publication"),
		Physics->SubmitRays({Revision, Invalid}, First) == ESpatialStatus::InvalidInput && First == Sentinel
			&& Physics->SubmitRays({Revision, HugeLastRay}, First) == ESpatialStatus::InvalidInput && First == Sentinel
			&& Physics->SubmitRays({Revision, OutsideWorld}, First) == ESpatialStatus::InvalidInput && First == Sentinel);
	if (!TestTrue(TEXT("Submit one packet with one hit and one miss"),
		Physics->SubmitRays({Revision, Rays}, First) == ESpatialStatus::Pending && First.IsValid()))
	{
		return false;
	}
	constexpr std::uint64_t SentinelObstacle = 999;
	std::array<FSpatialRayHit, Rays.size()> Hits;
	Hits[0].Obstacle = SentinelObstacle;
	TestTrue(TEXT("Pending leaves result identity unchanged"),
		Physics->PollRays(First, Hits).Status == ESpatialStatus::Pending && Hits[0].Obstacle == SentinelObstacle);
	World.Step(6);
	TestTrue(TEXT("Completed results outlive the native read window and short output preserves the ticket"),
		Physics->PollRays(First, std::span{Hits}.first(1)).Status == ESpatialStatus::Capacity
			&& Hits[0].Obstacle == SentinelObstacle);
	const FSpatialPoll Ready = Physics->PollRays(First, Hits);
	TestTrue(TEXT("UE returns ordered hit and miss with metre geometry"),
		Ready.Status == ESpatialStatus::Ready && Ready.Count == Rays.size() && Hits[0].bIsBlocking
			&& Hits[0].Obstacle != 0 && FMath::IsNearlyEqual(Hits[0].Position.X, -0.15, 0.02)
			&& FMath::IsNearlyEqual(Hits[0].Distance, 1.85, 0.02) && Hits[0].Normal.X < -0.9
			&& !Hits[1].bIsBlocking);
	const std::uint64_t Obstacle = Hits[0].Obstacle;
	FSpatialTicket Repeated;
	if (!TestTrue(TEXT("Reuse the slot with a new ticket generation"),
		Physics->SubmitRays({Revision, Rays}, Repeated) == ESpatialStatus::Pending && Repeated.Slot == First.Slot
			&& Repeated.Generation != First.Generation))
	{
		return false;
	}
	TestTrue(TEXT("Old generation cannot address replacement slot"), Physics->PollRays(First, Hits).Status == ESpatialStatus::InvalidInput);
	World.Step(2);
	TestTrue(TEXT("World-local obstacle identity is stable across captures"),
		Physics->PollRays(Repeated, Hits).Status == ESpatialStatus::Ready && Hits[0].Obstacle == Obstacle);
	FSpatialTicket Cancelled;
	TestTrue(TEXT("Queue a packet for cancellation"), Physics->SubmitRays({Revision, Rays}, Cancelled) == ESpatialStatus::Pending);
	World.Step();
	Physics->RequestCancel(Cancelled);
	Physics->RequestCancel(Cancelled);
	Hits[0].Obstacle = SentinelObstacle;
	TestTrue(TEXT("Cancel drains without touching output"),
		Physics->PollRays(Cancelled, Hits).Status == ESpatialStatus::Cancelled && Hits[0].Obstacle == SentinelObstacle
			&& Physics->PollRays(Cancelled, Hits).Status == ESpatialStatus::InvalidInput);
	FSpatialTicket Expired;
	TestTrue(TEXT("Dispatch a trace before missing its read window"), Physics->SubmitRays({Revision, Rays}, Expired) == ESpatialStatus::Pending);
	World.Step();
	World.PausePhysicsPump(true);
	World.Step(3);
	World.PausePhysicsPump(false);
	World.Step();
	TestTrue(TEXT("Missing a real trace read window fails without reporting a miss"),
		Physics->PollRays(Expired, Hits).Status == ESpatialStatus::Failed && Hits[0].Obstacle == SentinelObstacle);

	FSpatialTicket Dispatched;
	FSpatialTicket Completed;
	FSpatialTicket Queued;
	TestTrue(TEXT("Accept the first retained packet"), Physics->SubmitRays({Revision, Rays}, Completed) == ESpatialStatus::Pending);
	World.Step(2);
	TestTrue(TEXT("Accept and dispatch an older packet"), Physics->SubmitRays({Revision, Rays}, Dispatched) == ESpatialStatus::Pending);
	World.Step();
	TestTrue(TEXT("Accept another packet before native dispatch"), Physics->SubmitRays({Revision, Rays}, Queued) == ESpatialStatus::Pending);
	FSpatialRevision Updated = Revision;
	++Updated.Collision;
	TestTrue(TEXT("Advancing collision revision fences all three previously accepted packets"),
		Physics->SetTileRevision(Updated.Key, &Updated) == ESpatialStatus::Ready
			&& Physics->PollRays(Completed, Hits).Status == ESpatialStatus::StaleRevision
			&& Physics->PollRays(Queued, Hits).Status == ESpatialStatus::StaleRevision
			&& Physics->PollRays(Dispatched, Hits).Status == ESpatialStatus::Pending && Hits[0].Obstacle == SentinelObstacle);
	Physics->RequestCancel(Dispatched);
	World.Step();
	TestTrue(TEXT("A dispatched stale packet drains with no output writes"),
		Physics->PollRays(Dispatched, Hits).Status == ESpatialStatus::StaleRevision && Hits[0].Obstacle == SentinelObstacle);
	FSpatialTicket Retired;
	FSpatialTicket Retained;
	TestTrue(TEXT("Accept work before retiring the tile"),
		Physics->SubmitRays({Updated, Rays}, Retired) == ESpatialStatus::Pending);
	World.Step();
	TestTrue(TEXT("Accept another packet queued for dispatch"),
		Physics->SubmitRays({Updated, Rays}, Retained) == ESpatialStatus::Pending);
	TestTrue(TEXT("Retirement rejects resubmission and announcement of a lifetime still draining"),
		Physics->SetTileRevision(Updated.Key, nullptr) == ESpatialStatus::Ready
			&& Physics->SetTileRevision(Updated.Key, &Updated) == ESpatialStatus::StaleRevision
			&& Physics->SubmitRays({Updated, Rays}, Queued) == ESpatialStatus::StaleRevision
			&& Physics->PollRays(Retired, Hits).Status == ESpatialStatus::Pending);
	TestTrue(TEXT("Acknowledging one stale packet does not release the retired lifetime"),
		Physics->PollRays(Retained, Hits).Status == ESpatialStatus::StaleRevision
			&& Physics->SetTileRevision(Updated.Key, &Updated) == ESpatialStatus::StaleRevision
			&& Hits[0].Obstacle == SentinelObstacle);
	++Updated.Tile;
	FSpatialTicket Teardown;
	TestTrue(TEXT("A newer tile lifetime accepts work while the old ticket drains"),
		Physics->SetTileRevision(Updated.Key, &Updated) == ESpatialStatus::Ready
			&& Physics->SubmitRays({Updated, Rays}, Teardown) == ESpatialStatus::Pending);
	World.Step();
	TestTrue(TEXT("The retired packet acknowledges stale without touching output or the replacement ticket"),
		Physics->PollRays(Retired, Hits).Status == ESpatialStatus::StaleRevision
			&& Physics->PollRays(Teardown, Hits).Status == ESpatialStatus::Pending
			&& Hits[0].Obstacle == SentinelObstacle);
	World.Stop();
	TestTrue(TEXT("World teardown detaches the engine query and acknowledges its retained ticket"),
		Physics->PollRays(Teardown, Hits).Status == ESpatialStatus::Cancelled && Hits[0].Obstacle == SentinelObstacle);
	return true;
}
}
#endif
