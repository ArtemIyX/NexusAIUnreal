#include "SpatialUnrealClientState.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#if WITH_RECAST
#include "Detour/DetourNavMesh.h"
#endif
#include <limits>

namespace Nexus::Spatial::UnrealClient
{
bool SourceCurrent(const FState& State, const FSource& Source) noexcept
{
	if (Source.Authority == ESpatialUnrealSourceAuthority::ProviderSnapshot)
	{
		return Source.Nav && State.Navigation && Source.NavigationEpoch == State.Links[0].Epoch;
	}
#if WITH_RECAST
	const ARecastNavMesh* Mesh = Source.Mesh.Get();
	if (!IsValid(Mesh) || !Source.Address.Revision.IsValid()) { return false; }
	int32 X = 0, Y = 0, Layer = 0;
	Mesh->BeginBatchQuery();
	const bool bCurrent = Mesh->GetRecastMesh() == Source.Native
		&& Mesh->GetNavMeshTileXY(FNavTileRef(Source.Address.Revision.Key.Tile), X, Y, Layer);
	Mesh->FinishBatchQuery();
	return bCurrent;
#else
	return false;
#endif
}
FSource* FindSource(FState& State, const FSpatialRevision& Revision) noexcept
{
	for (FSource& Source : State.Source)
	{
		if (Source.Address.Revision == Revision && Source.Nav && SourceCurrent(State, Source)) { return &Source; }
	}
	return nullptr;
}
ESpatialStatus ClassifySource(FState& State, const FSpatialRevision& Revision) noexcept
{
	for (const FSource& Source : State.Source)
	{
		if (Source.Address.Revision == Revision && Source.Nav)
		{
			return SourceCurrent(State, Source) ? ESpatialStatus::Ready : ESpatialStatus::StaleRevision;
		}
	}
	return ESpatialStatus::Unavailable;
}
ESpatialStatus ExtractSource(FState& State, const FVector& Position, FSpatialUnrealSourceAddress& Out) noexcept
{
#if WITH_RECAST
	UWorld* World = State.World.Get();
	if (!World || World->bIsTearingDown || Position.ContainsNaN()) { return ESpatialStatus::Unavailable; }
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(World);
	ARecastNavMesh* Mesh = Navigation ? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
	if (!IsValid(Mesh)) { return ESpatialStatus::Unavailable; }
	Mesh->BeginBatchQuery();
	const dtNavMesh* Native = Mesh->GetRecastMesh();
	int32 X = 0, Y = 0;
	bool bInRange = false;
	std::uint64_t Best = 0;
	double BestDistance = 0;
	if (Native && Mesh->CheckTileIndicesInValidRange(Position, bInRange) && bInRange && Mesh->GetNavMeshTileXY(Position, X, Y))
	{
		constexpr int32 MaxLayers = 64;
		const int32 Count = Native->getTileCountAt(X, Y);
		if (Count > MaxLayers) { Mesh->FinishBatchQuery(); return ESpatialStatus::Capacity; }
		std::array<const dtMeshTile*, MaxLayers> Layers;
		if (Count > 0 && Native->getTilesAt(X, Y, Layers.data(), Count) == Count)
		{
			for (const dtMeshTile* Layer : std::span{Layers}.first(Count))
			{
				const auto Id = Native->getTileRef(Layer);
				const auto Bounds = Mesh->GetNavMeshTileBounds(FNavTileRef(Id));
				const double Distance = FMath::Abs(Bounds.GetCenter().Z - Position.Z);
				if (Id != 0 && Bounds.IsValid && (Best == 0 || Distance < BestDistance || (Distance == BestDistance && Id < Best)))
				{
					Best = Id; BestDistance = Distance;
				}
			}
		}
	}
	Mesh->FinishBatchQuery();
	if (Best == 0) { return ESpatialStatus::Unavailable; }
	FSource* Empty = nullptr;
	for (FSource& Source : State.Source)
	{
		if (Source.Address.Revision.Key == FSpatialTileKey{State.Config.WorldIdentity, Best}
			&& Source.Authority != ESpatialUnrealSourceAuthority::Recast) { return ESpatialStatus::InvalidInput; }
		if (Source.Address.Revision.Key.Tile == Best && Source.Mesh.Get() == Mesh && Source.Native == Native)
		{
			Out = Source.Address; return ESpatialStatus::Ready;
		}
		if (!Source.Address.Revision.IsValid() && !Empty) { Empty = &Source; }
	}
	if (!Empty || State.NextStamp == UINT64_MAX) { return ESpatialStatus::Capacity; }
	const auto Stamp = State.NextStamp++;
	Empty->Address = {{{State.Config.WorldIdentity, Best}, Stamp, Stamp, Stamp}, Stamp};
	Empty->Mesh = Mesh; Empty->Native = Native;
	Out = Empty->Address;
	return ESpatialStatus::Ready;
#else
	return ESpatialStatus::Unavailable;
#endif
}
}

namespace Nexus::Spatial
{
using namespace UnrealClient;
ESpatialStatus FindSpatialUnrealSource(FSpatialUnrealClientHandle Client, const FVector& Position,
	FSpatialUnrealSourceAddress& Out) noexcept
{
	auto State = Find(Client);
	if (!State || State->bClosing) { return ESpatialStatus::Unavailable; }
	if (State->NativeDepth != 0) { return ESpatialStatus::Busy; }
	return ExtractSource(*State, Position, Out);
}
ESpatialStatus FindSpatialUnrealSource(FSpatialUnrealClientHandle Client, const FSpatialRevision& Revision,
	FSpatialUnrealSourceAddress& Out) noexcept
{
	auto State = Find(Client);
	if (!State || State->bClosing) { return ESpatialStatus::Unavailable; }
	const auto Status = ClassifySource(*State, Revision);
	if (Status != ESpatialStatus::Ready) { return Status; }
	const FSource* Source = FindSource(*State, Revision);
	if (!Source) { return ESpatialStatus::StaleRevision; }
	Out = Source->Address; return ESpatialStatus::Ready;
}
bool IsSpatialUnrealSourceCurrent(FSpatialUnrealClientHandle Client, const FSpatialUnrealSourceAddress& Address) noexcept
{
	auto State = Find(Client);
	if (!State || State->bClosing) { return false; }
	for (const FSource& Source : State->Source)
	{
		if (Source.Address == Address) { return SourceCurrent(*State, Source); }
	}
	return false;
}
ESpatialStatus PublishSpatialUnrealSource(FSpatialUnrealClientHandle Client, const FSpatialRevision& Revision,
	AIRuntime::FSpatialSourceKey& Out, ESpatialUnrealSourceAuthority Authority) noexcept
{
	auto State = Find(Client);
	if (!State || State->bClosing || !State->Navigation) { return ESpatialStatus::Unavailable; }
	if (State->NativeDepth != 0) { return ESpatialStatus::Busy; }
	if (!Revision.IsValid() || Revision.Key.World != State->Config.WorldIdentity
		|| (Authority != ESpatialUnrealSourceAuthority::Recast && Authority != ESpatialUnrealSourceAuthority::ProviderSnapshot))
	{
		return ESpatialStatus::InvalidInput;
	}
	FSource* Target = nullptr;
	FSource* Empty = nullptr;
	for (FSource& Source : State->Source)
	{
		if (!Source.Address.Revision.IsValid() && !Empty) { Empty = &Source; }
		if (Source.Address.Revision.Key != Revision.Key) { continue; }
		if (Source.Authority != Authority) { return ESpatialStatus::InvalidInput; }
		if (Revision.CanFollow(Source.Address.Revision)
			&& (Authority == ESpatialUnrealSourceAuthority::ProviderSnapshot || SourceCurrent(*State, Source)))
		{
			Target = &Source; break;
		}
	}
	if (!Target)
	{
		if (Authority == ESpatialUnrealSourceAuthority::Recast) { return ESpatialStatus::StaleRevision; }
		for (const FSource& Source : State->Source)
		{
			if (Source.Address.Revision.Key == Revision.Key) { return ESpatialStatus::StaleRevision; }
		}
		Target = Empty;
		if (!Target) { return ESpatialStatus::Capacity; }
	}
	const bool bNewStamp = Authority == ESpatialUnrealSourceAuthority::ProviderSnapshot
		&& (!Target->Nav || Target->Address.Revision != Revision || Target->NavigationEpoch != State->Links[0].Epoch);
	if (bNewStamp && State->NextStamp == UINT64_MAX) { return ESpatialStatus::Capacity; }
	FSpatialNavLease Candidate;
	const auto Epoch = State->Links[0].Epoch;
	ESpatialStatus Status;
	{
		FNativeCall Call(*State);
		auto Provider = State->Navigation;
		Status = Provider->AcquireTile(Revision, Candidate);
	}
	if (Status != ESpatialStatus::Ready || State->bClosing) { return State->bClosing ? ESpatialStatus::Cancelled : Status; }
	if (Epoch != State->Links[0].Epoch) { return ESpatialStatus::StaleRevision; }
	if (!Candidate || Candidate->GetRevision() != Revision) { return ESpatialStatus::InvalidInput; }
	AIRuntime::FSpatialSourceKey Key;
	const auto Published = State->Sources.TryPublish(Candidate, Key);
	if (Published != AIRuntime::ESpatialSourcePublicationStatus::Ready)
	{
		switch (Published)
		{
		case AIRuntime::ESpatialSourcePublicationStatus::Busy: return ESpatialStatus::Busy;
		case AIRuntime::ESpatialSourcePublicationStatus::Closed: return ESpatialStatus::Unavailable;
		case AIRuntime::ESpatialSourcePublicationStatus::AllocationFailure: return ESpatialStatus::AllocationFailure;
		case AIRuntime::ESpatialSourcePublicationStatus::IdentityConflict:
		case AIRuntime::ESpatialSourcePublicationStatus::InvalidSource: return ESpatialStatus::InvalidInput;
		default: return ESpatialStatus::Capacity;
		}
	}
	Target->Address.Revision = Revision; Target->Nav = std::move(Candidate);
	Target->Authority = Authority; Target->NavigationEpoch = Epoch;
	if (bNewStamp) { Target->Address.Stamp = State->NextStamp++; }
	if (State->Physics)
	{
		FNativeCall Call(*State);
		auto Provider = State->Physics;
		Status = Provider->SetTileRevision(Revision.Key, &Revision);
		if (Status != ESpatialStatus::Ready) { State->PhysicsStatus = Status; }
	}
	Out = Key; return ESpatialStatus::Ready;
}
ESpatialStatus PublishSpatialUnrealExposure(FSpatialUnrealClientHandle Client, std::uint64_t PublicationId,
	const FSpatialExposureLease& Exposure, AIRuntime::FSpatialExposureKey& Out) noexcept
{
	auto State = Find(Client);
	if (!State || State->bClosing) { return ESpatialStatus::Unavailable; }
	if (!Exposure || !FindSource(*State, Exposure->GetSource())) { return ESpatialStatus::StaleRevision; }
	const auto Status = State->Exposures.TryPublish(PublicationId, Exposure, Out);
	return Status == AIRuntime::ESpatialExposurePublicationStatus::Ready ? ESpatialStatus::Ready
		: Status == AIRuntime::ESpatialExposurePublicationStatus::Busy ? ESpatialStatus::Busy : ESpatialStatus::Capacity;
}
}
