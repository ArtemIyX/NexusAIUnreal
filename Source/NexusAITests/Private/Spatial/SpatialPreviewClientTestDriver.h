#pragma once

#include "AIRuntime/SpatialClientSession.h"
#include "Spatial/SpatialUnrealProviderClient.h"

namespace Nexus::Spatial::Tests
{
struct FSpatialPreviewClientTestDriver
{
	static constexpr std::size_t MaxSteps = 4096;
	template <typename TWorld>
	static bool Step(TWorld& World)
	{
		AIRuntime::FRuntimeAdvanceResult Result;
		if (!World.PumpIO() || World.AdvanceAI(1, Result) != AIRuntime::ERuntimeStatus::Ready) { return false; }
		World.Step();
		return World.PumpIO();
	}
	template <typename TWorld, typename TPredicate>
	static bool Until(TWorld& World, TPredicate Predicate)
	{
		for (std::size_t Count = 0; Count < MaxSteps; ++Count)
		{
			if (Predicate()) { return true; }
			if (!Step(World)) { return false; }
		}
		return false;
	}
	template <typename TWorld>
	static bool Register(TWorld& World, const FSpatialRevision& Revision, AIRuntime::FSpatialClientTileToken& Out)
	{
		if (!World.PublishSource(Revision)) { return false; }
		const auto Client = World.GetClientSession();
		return Client && Client->TryRegisterTile({Revision, World.GetCoverProviders()}, Out).Status == AIRuntime::ESpatialClientStatus::Queued;
	}
	template <typename TWorld>
	static bool Cover(TWorld& World, AIRuntime::FSpatialClientTileToken Tile, AIRuntime::FSpatialClientArtifactLease& Out,
		const FSpatialRevision& Expected)
	{
		const auto Client = World.GetClientSession();
		return Until(World, [&]()
		{
			AIRuntime::FSpatialClientTileMirror Mirror;
			if (Client->ReadTileMirror(Tile, Mirror).Status != AIRuntime::ESpatialClientStatus::Ready) { return false; }
			if (Mirror.Observation.Requested != Expected || Mirror.Observation.CoverRevision != Expected
				|| (Mirror.Observation.CoverStatus != ESpatialStatus::Ready && Mirror.Observation.CoverStatus != ESpatialStatus::Empty)) { return false; }
			AIRuntime::FSpatialClientArtifactLease Candidate;
			FSpatialCoverArtifactView View;
			if (Client->AcquireOwnedPublication(Tile, AIRuntime::ESpatialPublication::Cover, Candidate).Status == AIRuntime::ESpatialClientStatus::Ready
				&& Candidate->GetCoverView(View) && View.Revision == Expected)
			{
				Out = std::move(Candidate);
				return true;
			}
			(void)Client->TryReadPublication(Tile, AIRuntime::ESpatialPublication::Cover);
			return false;
		});
	}
	template <typename TWorld>
	static ESpatialStatus Query(TWorld& World, AIRuntime::FSpatialClientQueryToken Query, AIRuntime::FSpatialClientArtifactLease& Out)
	{
		const auto Client = World.GetClientSession();
		ESpatialStatus Status = ESpatialStatus::Pending;
		const bool Completed = Until(World, [&]()
		{
			(void)Client->TryReadQuery(Query);
			AIRuntime::FSpatialClientQueryMirror Mirror;
			if (Client->ReadQueryMirror(Query, Mirror).Status != AIRuntime::ESpatialClientStatus::Ready) { return false; }
			if (Mirror.LastResult.Status == AIRuntime::ESpatialClientStatus::RequestFailed)
			{
				Status = Mirror.LastResult.Server.Spatial;
				if (Status == ESpatialStatus::Ready) { Status = ESpatialStatus::Failed; }
				return true;
			}
			if (!Mirror.bSubmitted || Mirror.Observation.Status == ESpatialStatus::Pending) { return false; }
			Status = Mirror.Observation.Status;
			return (Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty)
				|| Client->AcquireOwnedResult(Query, Out).Status == AIRuntime::ESpatialClientStatus::Ready;
		});
		return Completed ? Status : ESpatialStatus::Failed;
	}
};
}
