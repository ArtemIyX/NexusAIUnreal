#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/SpatialCoverPeek.h"
#include "Misc/AutomationTest.h"
#include <array>

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeQueryTest, "NexusAI.Spatial.Native.StreamedQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeQueryTest::RunTest(const FString&)
{
	using namespace AIRuntime;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the streamed query fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	constexpr double LowWallHeightCm = 90.0;
	if (!TestTrue(TEXT("Start native query world with a low wall"),
		World.Start(LowWallHeightCm) && World.FindWallTile(XY) && World.StartRuntime()))
	{
		return false;
	}
	const auto Client = World.GetClientSession();
	FSpatialRevision Initial;
	if (!World.FindSourceRevision({1, World.GetTileId(XY)}, Initial)) { return false; }
	FSpatialClientTileToken Tile;
	FSpatialClientArtifactLease Original;
	if (!TestTrue(TEXT("Publish native cover revision"), World.PublishSource(Initial)
		&& Client->TryRegisterTile({Initial, World.GetCoverProviders()}, Tile).Status == ESpatialClientStatus::Queued
		&& World.WaitForPublication(Tile, ESpatialPublication::Cover, Initial, Original) == ESpatialStatus::Ready))
	{
		return false;
	}
	FSpatialCoverArtifactView CoverView;
	if (!Original->GetCoverView(CoverView)) { return false; }
	const FSpatialCoverPoint* Anchor = nullptr;
	for (const auto& Point : CoverView.Points)
	{
		if (Point.Peeks == static_cast<std::uint8_t>(ESpatialCoverPeek::Over) && Point.CoveredDirections != 0)
		{
			Anchor = &Point;
			break;
		}
	}
	if (!TestNotNull(TEXT("Low wall offers an actual over-peek"), Anchor)) { return false; }
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Excluded;
	std::size_t ExclusionCount = 0;
	for (const auto& Candidate : CoverView.Points)
	{
		if (Candidate.Key != Anchor->Key) { Excluded[ExclusionCount++] = Candidate.Key; }
	}
	constexpr std::uint64_t CoverDefinition = 701;
	constexpr std::uint64_t FiringDefinition = 702;
	constexpr double TargetDistance = 3.0;
	FSpatialRuntimeQueryRequest Request;
	Request.Revision = Initial;
	Request.Definition.Id = CoverDefinition;
	Request.Definition.ResultLimit = 1;
	Request.Origin = Anchor->Location;
	Request.Target = {Request.Origin.Position.X - Anchor->WalkableNormal.X * TargetDistance,
		Request.Origin.Position.Y - Anchor->WalkableNormal.Y * TargetDistance, Request.Origin.Position.Z + 0.65};
	Request.Excluded = std::span{Excluded}.first(ExclusionCount);
	Request.Providers = World.GetQueryProviders();
	FSpatialClientQueryToken CoverTicket;
	FSpatialClientQueryToken FiringTicket;
	if (!TestTrue(TEXT("Submit native FindCover through the pure client"),
		Client->TrySubmitQuery(Tile, Request, CoverTicket).Status == ESpatialClientStatus::Queued)) { return false; }
	Request.Definition.Id = FiringDefinition;
	Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	if (!TestTrue(TEXT("Submit native FindFiringPosition for the same observed origin"),
		Client->TrySubmitQuery(Tile, Request, FiringTicket).Status == ESpatialClientStatus::Queued)) { return false; }
	FSpatialQueryServiceStats Total;
	FSpatialClientArtifactLease CoverArtifact, FiringArtifact;
	const auto CoverStatus = World.WaitForQuery(CoverTicket, CoverArtifact, &Total);
	const auto FiringStatus = World.WaitForQuery(FiringTicket, FiringArtifact, &Total);
	FSpatialQueryArtifactView Cover, Firing;
	if (!TestTrue(TEXT("Both native queries return owned artifacts"),
		CoverStatus == ESpatialStatus::Ready && FiringStatus == ESpatialStatus::Ready
		&& CoverArtifact && FiringArtifact && CoverArtifact->GetQueryView(Cover) && FiringArtifact->GetQueryView(Firing)))
	{
		return false;
	}
	TestTrue(TEXT("Real native physics confirms cover and an elevated firing pose"),
		Cover.DefinitionId == CoverDefinition && Firing.DefinitionId == FiringDefinition
		&& Cover.Revision == Initial && Firing.Revision == Initial && Cover.Rows.size() == 1 && Firing.Rows.size() == 1
		&& Cover.Rows[0].Key.Point == Anchor->Key && Firing.Rows[0].Key.Point == Anchor->Key
		&& Cover.Rows[0].Pose == ESpatialQueryPose::Crouch && Firing.Rows[0].Pose == ESpatialQueryPose::PeekOver
		&& Firing.Rows[0].Eye.Z > Cover.Rows[0].Eye.Z);
	TestTrue(TEXT("Both queries share one nav destination and produce real native rays"),
		Total.Admissions == 2 && Total.NavigationSearches == 1 && Total.NavigationMembers == 2
		&& Total.NavigationDestinations == 1 && Total.RaysDispatched >= 4
		&& Total.PhysicsBatches >= 1 && Total.PhysicsMembers >= 2);
	static_cast<void>(Client->RequestReleaseQuery(CoverTicket));
	static_cast<void>(Client->RequestReleaseQuery(FiringTicket));

	FSpatialClientQueryToken Cancelled;
	TestTrue(TEXT("Queue a firing query for native cancellation"),
		Client->TrySubmitQuery(Tile, Request, Cancelled).Status == ESpatialClientStatus::Queued);
	if (!World.AdvanceRuntimeIO() || !World.AdvanceRuntimeIO()) { return false; }
	const auto Preserved = CoverArtifact;
	FSpatialClientArtifactLease CancelOutput = Preserved;
	TestTrue(TEXT("Cancel drains without replacing caller output"),
		Client->TryCancelQuery(Cancelled).Status == ESpatialClientStatus::Queued
		&& World.WaitForQuery(Cancelled, CancelOutput, &Total) == ESpatialStatus::Cancelled
		&& CancelOutput.get() == Preserved.get());
	static_cast<void>(Client->RequestReleaseQuery(Cancelled));

	FSpatialClientQueryToken Older;
	TestTrue(TEXT("Queue another query before advancing the collision revision"),
		Client->TrySubmitQuery(Tile, Request, Older).Status == ESpatialClientStatus::Queued);
	if (!World.AdvanceRuntimeIO() || !World.AdvanceRuntimeIO()) { return false; }
	FSpatialRevision Updated = Initial;
	++Updated.Collision;
	TestTrue(TEXT("New collision revision retains old owned cover"), World.PublishSource(Updated)
		&& Client->TryRequestRevision(Tile, Updated, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued
		&& CoverView.Revision == Initial);
	if (!World.PumpIO()) { return false; }
	FRuntimeAdvanceResult RevisionStep;
	if (World.AdvanceAI(1, RevisionStep) != ERuntimeStatus::Ready || !World.PumpIO()) { return false; }
	FSpatialRuntimeQueryRequest CurrentWithoutCover = Request;
	CurrentWithoutCover.Revision = Updated;
	FSpatialClientQueryToken MissingCover;
	if (Client->TrySubmitQuery(Tile, CurrentWithoutCover, MissingCover).Status != ESpatialClientStatus::Queued
		|| !World.PumpIO()) { return false; }
	if (World.AdvanceAI(1, RevisionStep) != ERuntimeStatus::Ready || !World.PumpIO()) { return false; }
	FSpatialClientArtifactLease UnavailableOutput = Preserved;
	TestTrue(TEXT("A newer query cannot silently reuse the older tactical artifact"),
		World.WaitForQuery(MissingCover, UnavailableOutput) == ESpatialStatus::Unavailable
		&& UnavailableOutput.get() == Preserved.get());
	static_cast<void>(Client->RequestReleaseQuery(MissingCover));
	FSpatialClientQueryToken OldRevision;
	TestTrue(TEXT("Old revision submission enters asynchronous validation"),
		Client->TrySubmitQuery(Tile, Request, OldRevision).Status == ESpatialClientStatus::Queued);
	FSpatialClientArtifactLease Untouched = Preserved;
	TestTrue(TEXT("Server rejects old revision without publishing output"),
		World.WaitForQuery(OldRevision, Untouched) == ESpatialStatus::StaleRevision && Untouched.get() == Preserved.get());
	static_cast<void>(Client->RequestReleaseQuery(OldRevision));
	Request.Revision = Updated;
	Request.Source = ESpatialQueryInputSource::NavigationFallback;
	Request.Definition.bAllowsNavFallback = true;
	Request.Definition.MinCoverage = 0.0;
	Request.Definition.Radius = 0.5;
	Request.Definition.Weights.Coverage = 0.0;
	Request.Excluded = {};
	Request.Origin.Position.X += Anchor->WalkableNormal.X * 0.65;
	Request.Origin.Position.Y += Anchor->WalkableNormal.Y * 0.65;
	Request.Target = {Request.Origin.Position.X + Anchor->WalkableNormal.X * TargetDistance,
		Request.Origin.Position.Y + Anchor->WalkableNormal.Y * TargetDistance, Request.Origin.Position.Z + 1.55};
	FSpatialClientQueryToken Fallback;
	if (!TestTrue(TEXT("Opt-in fallback acquires exact announced navigation revision"),
		Client->TrySubmitQuery(Tile, Request, Fallback).Status == ESpatialClientStatus::Queued)) { return false; }
	TestTrue(TEXT("Revision turnover fences old in-flight query before output publication"),
		World.WaitForQuery(Older, Untouched) == ESpatialStatus::StaleRevision && Untouched.get() == Preserved.get());
	FSpatialClientArtifactLease RingArtifact;
	FSpatialQueryArtifactView Ring;
	TestTrue(TEXT("Fallback completes using a ray-validated upright ring point on new revision"),
		World.WaitForQuery(Fallback, RingArtifact, &Total) == ESpatialStatus::Ready && RingArtifact
		&& RingArtifact->GetQueryView(Ring) && Ring.Revision == Updated && Ring.Rows.size() == 1
		&& Ring.Rows[0].Key.Source == ESpatialQuerySource::NavRing && Ring.Rows[0].Pose == ESpatialQueryPose::Upright
		&& Ring.Stats.NavSearches == 1 && Ring.Stats.RaysSubmitted > 0);
	World.Stop();
	TestTrue(TEXT("Previously acquired cover and result artifacts survive teardown"),
		CoverView.Revision == Initial && !Original->GetBytes().empty() && Cover.DefinitionId == CoverDefinition);
	return true;
}
}
#endif
