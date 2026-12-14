#include "RuntimeSpatialQueryState.h"
#include "RuntimeInstanceState.h"
#include "RuntimeSpatialQueryWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"

namespace Nexus::AIRuntime
{
namespace
{
FSpatialServiceResult QueryFailure(Spatial::ESpatialStatus Status) noexcept { return {ERuntimeStatus::SpatialFailure, Status}; }
Spatial::FSpatialQueryWorkConfig WorkConfig(const FRuntimeConfig& Runtime) noexcept
{
	const auto& Config = Runtime.Spatial.Queries;
	return {Config.MaxQueries, Runtime.Spatial.MaxTiles, Config.MaxQueries, Config.MaxQueriesPerSource, static_cast<std::size_t>(Config.MaxReservedBytes)};
}
}
ERuntimeStatus FRuntimeSpatialQueryState::Measure(const FRuntimeConfig& Runtime, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	const auto& Config = Runtime.Spatial.Queries;
	if (!Config.bEnabled || Config.MaxQueries == 0) { Out = 0; return ERuntimeStatus::Ready; }
	if (Config.MaxQueries > 16 || Config.MaxQueriesPerSource == 0 || Config.MaxQueriesPerSource > Config.MaxQueries
		|| Config.AdmissionsPerStep > Config.MaxQueries || Config.NavigationSearchesPerStep > Config.MaxQueries
		|| Config.ProjectionsPerStep > std::uint64_t(Config.MaxQueries) * Spatial::FSpatialQueryLimits::MaxCandidates
		|| Config.DiagnosticsSlots > 256 || Config.DefaultLifetimeTicks == 0 || Config.DefaultLifetimeTicks > Config.MaxLifetimeTicks
		|| Config.MaxLifetimeTicks == UINT64_MAX || Runtime.Admission.MaxSnapshotBytes < SpatialQueryMaxResultBytes
		|| EffectiveSpatialProviderConfig(Runtime.Spatial).MaxResultBytes < SpatialQueryMaxResultBytes || Config.RaysPerStep > SpatialQueryMaxDispatchRays
		|| Config.DispatchTraceBytes > UINT32_MAX || Config.DispatchTraceBytes < SpatialQueryMaxRequestBytes) { return ERuntimeStatus::InvalidConfiguration; }
	Spatial::FSpatialQueryWorkPreparation WorkSize;
	Spatial::FSpatialQueryDiagnosticsPoolPreparation DiagnosticsSize;
	FSpatialExposureCatalogCapacity ExposureSize;
	if (Spatial::FSpatialQueryWork::Measure(WorkConfig(Runtime), WorkSize) != Spatial::ESpatialStatus::Ready
		|| (Config.DiagnosticsSlots != 0 && Spatial::FSpatialQueryDiagnosticsPublicationPool::Measure({Config.DiagnosticsSlots, static_cast<std::size_t>(Config.MaxReservedBytes)}, DiagnosticsSize) != Spatial::ESpatialStatus::Ready)
		|| FSpatialExposureCatalogState::Measure(Config.Exposures, ExposureSize) != ESpatialExposurePublicationStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Limit = (std::min)({Budget, Config.MaxReservedBytes, static_cast<std::uint64_t>(PTRDIFF_MAX)});
	std::uint64_t Bytes = 0;
	const auto Add = [&](std::uint64_t Count, std::uint64_t Size) -> bool
	{
		if (Size != 0 && Count > (Limit - Bytes) / Size) { return false; } Bytes += Count * Size; return true;
	};
	const auto ReplyCount = std::uint64_t(Runtime.Admission.MaxStreams) * Runtime.Admission.MaxPendingPerStream;
	if (!Add(1, sizeof(FRuntimeSpatialQueryState)) || !Add(Config.MaxQueries, sizeof(FRuntimeSpatialQuerySlot))
		|| !Add(ReplyCount, sizeof(FRuntimeSpatialQueryReply)) || !Add(1, WorkSize.ReservedBytes - sizeof(Spatial::FSpatialQueryWork))
		|| !Add(1, DiagnosticsSize.ReservedBytes == 0 ? 0 : DiagnosticsSize.ReservedBytes - sizeof(Spatial::FSpatialQueryDiagnosticsPublicationPool))
		|| !Add(1, ExposureSize.ReservedBytes) || !Add(1, Config.MaxRetainedPortBytes)) { return ERuntimeStatus::CapacityExceeded; }
	Out = Bytes; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeSpatialQueryState::Prepare(const FRuntimeConfig& Runtime) noexcept
{
	Config = Runtime.Spatial.Queries;
	if (!Slots.TryResize(Config.MaxQueries) || !Replies.TryResize(std::size_t(Runtime.Admission.MaxStreams) * Runtime.Admission.MaxPendingPerStream)) { return ERuntimeStatus::AllocationFailure; }
	const auto WorkStatus = Work.Prepare(WorkConfig(Runtime));
	const auto DiagnosticStatus = Config.DiagnosticsSlots == 0 ? Spatial::ESpatialStatus::Ready
		: Diagnostics.Prepare({Config.DiagnosticsSlots, static_cast<std::size_t>(Config.MaxReservedBytes)});
	const auto ExposureStatus = FSpatialExposureCatalogState::Prepare(Config.Exposures, Exposures);
	if (WorkStatus == Spatial::ESpatialStatus::AllocationFailure || DiagnosticStatus == Spatial::ESpatialStatus::AllocationFailure
		|| ExposureStatus == ESpatialExposurePublicationStatus::AllocationFailure) { return ERuntimeStatus::AllocationFailure; }
	return WorkStatus == Spatial::ESpatialStatus::Ready && DiagnosticStatus == Spatial::ESpatialStatus::Ready
		&& ExposureStatus == ESpatialExposurePublicationStatus::Ready ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidConfiguration;
}
bool FRuntimeSpatialQueryState::HasExternalReferences() const noexcept
{
	return !Exposures.IsUnique() || Diagnostics.HasNonUniqueAnchors();
}
std::uint32_t FRuntimeSpatialQueryState::Find(FSpatialQueryHandle Handle, const FInstanceState& Instance) const noexcept
{
	if (Handle.Instance != Instance.OwnerIdentity || Handle.Epoch != Instance.DirectoryEpoch || Handle.Slot >= Slots.size()) { return NoSpatialSlot; }
	const auto& Slot = Slots[Handle.Slot];
	return Slot.bUsed && !Slot.bReleased && Slot.Observation.Incarnation == Handle.Incarnation ? Handle.Slot : NoSpatialSlot;
}
std::uint32_t FRuntimeSpatialQueryState::Find(std::uint64_t Incarnation, FProviderPeerKey Owner) const noexcept
{
	for (std::uint32_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bUsed && !Slots[Index].bReleased && Slots[Index].Observation.Incarnation == Incarnation && Slots[Index].Owner == Owner) { return Index; }
	}
	return NoSpatialSlot;
}
FSpatialServiceResult FRuntimeSpatialQueryState::Submit(FRuntimeSpatialState& SpatialState, FInstanceState& Instance, FProviderPeerKey Owner,
	const FSpatialRuntimeQueryRequest& Request, std::uint64_t Tick, FSpatialQueryHandle& Out) noexcept
{
	if (!QueryWire::ValidRequest(Request)) { return QueryFailure(Spatial::ESpatialStatus::InvalidInput); }
	const auto Lifetime = Request.LifetimeTicks == 0 ? Config.DefaultLifetimeTicks : Request.LifetimeTicks;
	if (Lifetime > Config.MaxLifetimeTicks || Tick > UINT64_MAX - Lifetime || NextIncarnation == UINT64_MAX) { return {ERuntimeStatus::GenerationExhausted}; }
	std::uint32_t Free = NoSpatialSlot, Owned = 0;
	for (std::uint32_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bUsed && Slots[Index].Owner == Owner)
		{
			++Owned; if (Slots[Index].Observation.Sequence == Request.Sequence) { return QueryFailure(Spatial::ESpatialStatus::InvalidInput); }
		}
		if (!Slots[Index].bUsed && Free == NoSpatialSlot) { Free = Index; }
	}
	if (Free == NoSpatialSlot || Owned >= Config.MaxQueriesPerSource) { return {ERuntimeStatus::CapacityExceeded, Spatial::ESpatialStatus::Capacity}; }
	const std::uint64_t Tags[]{Request.Providers.Projection, Request.Providers.Navigation, Request.Providers.Rays};
	const std::uint64_t Caps[]{Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection),
		Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability), Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays)};
	for (unsigned Index = 0; Index < 3; ++Index)
	{
		const auto Link = SpatialState.FindProvider(Tags[Index]);
		if (Link == NoSpatialSlot || !SpatialState.Links[Link].bLarge || !SpatialState.Links[Link].bActive
			|| (SpatialState.Links[Link].Descriptor.Capabilities & Caps[Index]) == 0) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
	}
	FSpatialSourceLease Source;
	if (SpatialState.Catalog->Find({Request.Revision}, SpatialState.VisiblePrefix, Source) != ESpatialSourcePublicationStatus::Ready) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
	FSpatialExposureCatalogLease Exposure;
	if (Request.Exposure.PublicationId != 0 && Exposures->Find(Request.Exposure, VisibleExposurePrefix, Exposure) != ESpatialExposurePublicationStatus::Ready) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
	Spatial::FSpatialQueryPreparedRequest Prepared;
	auto& Query = Prepared.Request.Query;
	Query.Definition = Request.Overwatch ? QueryWire::IgnoredDefinition() : Request.Definition; Query.Revision = Request.Revision; Query.Origin = Request.Origin; Query.Target = Request.Overwatch ? Spatial::FSpatialPoint{} : Request.Target;
	Query.TargetObstacle = Request.Overwatch ? 0 : Request.TargetObstacle; Query.ExcludedCover = Request.Excluded; Query.bCollectDiagnostics = Request.bCollectDiagnostics;
	Query.Path.Profile = Request.Path; Query.Path.Exposure = Exposure.GetExposure(); Query.Navigation = Source.GetNav();
	if (Request.Source == ESpatialQueryInputSource::Tile || Request.Overwatch)
	{
		const FRuntimeSpatialTile* Tile = nullptr;
		for (const auto& Candidate : SpatialState.Tiles)
		{
			if (Candidate.bUsed && Candidate.Observation.Key == Request.Tile && Candidate.Observation.Incarnation == Request.TileIncarnation) { Tile = &Candidate; break; }
		}
		if (!Tile) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
		if (Tile->Observation.Requested != Request.Revision) { return QueryFailure(Spatial::ESpatialStatus::StaleRevision); }
		if (Request.Overwatch)
		{
			if (Request.Source == ESpatialQueryInputSource::Tile && Tile->Cover && Tile->Cover->GetRevision() == Request.Revision) { Query.Cover = Tile->Cover; }
			Spatial::FSpatialTerrainLease Terrain;
			if (Tile->Terrain && Tile->Terrain->GetSource() == Request.Revision) { Terrain = Tile->Terrain; }
			if (!Query.Cover && !Terrain) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
			Query.Overwatch = Spatial::FSpatialOverwatchRequest{Request.Overwatch->Definition, Request.Overwatch->Samples, std::move(Terrain)};
		}
		else
		{
			if (!Tile->Cover || Tile->Cover->GetRevision() != Request.Revision) { return QueryFailure(Spatial::ESpatialStatus::Unavailable); }
			Query.Cover = Tile->Cover;
		}
	}
	Prepared.Request.Requester = Owner.Source; Prepared.Request.Sequence = Request.Sequence; Prepared.Request.Priority = Request.Priority;
	Prepared.Providers = {Tags[0], Tags[1], Tags[2]}; Prepared.Source = {Owner.Source, Owner.Generation, Owner.Connection}; Prepared.ExpiryTick = Tick + Lifetime;
	Prepared.ExposurePublicationId = Request.Exposure.PublicationId; Prepared.bProjectOrigin = Request.bProjectOrigin; Prepared.OriginProjectionDistance = Request.OriginProjectionDistance;
	const auto Validation = Work.CanSubmitPrepared(Tick, Prepared);
	if (Validation != Spatial::ESpatialStatus::Ready) { return QueryFailure(Validation); }
	if (Request.bCollectDiagnostics && Config.DiagnosticsSlots == 0) { return QueryFailure(Spatial::ESpatialStatus::Capacity); }
	Spatial::FSpatialQueryDefinitionValue Definition;
	const auto Cooked = Spatial::FSpatialQueryDefinitionCodec::Cook(Query.Definition, Definition);
	if (Cooked != Spatial::ESpatialStatus::Ready) { return QueryFailure(Cooked); }
	Spatial::FSpatialOverwatchDefinitionValue OverwatchDefinition;
	if (Request.Overwatch && Spatial::FSpatialOverwatchDefinitionCodec::Cook(Request.Overwatch->Definition, OverwatchDefinition) != Spatial::ESpatialStatus::Ready) { return QueryFailure(Spatial::ESpatialStatus::InvalidInput); }
	Spatial::FSpatialQueryTicket Ticket;
	const auto Accepted = Request.bCollectDiagnostics ? Work.SubmitPrepared(Tick, Prepared, Diagnostics, Ticket) : Work.SubmitPrepared(Tick, Prepared, Ticket);
	if (Accepted != Spatial::ESpatialStatus::Pending) { return QueryFailure(Accepted); }
	auto& Slot = Slots[Free]; Slot = {}; Slot.bUsed = true; Slot.Owner = Owner; Slot.Providers = Request.Providers; Slot.Ticket = Ticket; Slot.Source = std::move(Source); Slot.Exposure = std::move(Exposure); Slot.Definition = Definition;
	Slot.DefinitionKind = Request.Overwatch ? ESpatialQueryDefinitionKind::Overwatch : ESpatialQueryDefinitionKind::Ordinary; Slot.OverwatchDefinition = OverwatchDefinition;
	auto& Observation = Slot.Observation;
	Observation.Incarnation = NextIncarnation++; Observation.Sequence = Request.Sequence; Observation.DefinitionId = Request.Overwatch ? OverwatchDefinition.Definition.Id : Definition.Definition.Id; Observation.DefinitionRevision = Request.Overwatch ? OverwatchDefinition.Revision : Definition.Revision;
	Observation.AcceptedTick = Tick; Observation.Tick = Tick; Observation.ExpiryTick = Prepared.ExpiryTick; Observation.Revision = Request.Revision; Observation.Exposure = Request.Exposure;
	if (Query.Overwatch && Query.Overwatch->Terrain) { Observation.TerrainRevision = Query.Overwatch->Terrain->GetSource(); }
	FSpatialQueryHandle Handle; Handle.Instance = Instance.OwnerIdentity; Handle.Epoch = Instance.DirectoryEpoch; Handle.Incarnation = Observation.Incarnation; Handle.Slot = Free;
	Out = Handle; return {ERuntimeStatus::Ready, Spatial::ESpatialStatus::Pending};
}
void FRuntimeSpatialQueryState::Collect(std::uint64_t Tick) noexcept
{
	for (auto& Slot : Slots)
	{
		if (!Slot.bUsed || Slot.Observation.Status != Spatial::ESpatialStatus::Pending) { continue; }
		Spatial::FSpatialQueryWorkObservation Observation;
		static_cast<void>(Work.Observe(Slot.Ticket, Observation)); Slot.Observation.Stats = Observation.Stats; Slot.Observation.Tick = Tick;
		Spatial::FSpatialQueryResult Result;
		const auto Status = Work.Poll(Slot.Ticket, Result);
		if (Status == Spatial::ESpatialStatus::Pending) { continue; }
		Slot.Observation.Status = Status; Slot.Source = {}; Slot.Exposure = {};
		if (Status == Spatial::ESpatialStatus::Ready || Status == Spatial::ESpatialStatus::Empty)
		{
			Slot.Result.Value = std::move(Result); Slot.Result.DefinitionKind = Slot.DefinitionKind; Slot.Result.DefinitionRevision = Slot.Observation.DefinitionRevision; Slot.Result.Exposure = Slot.Observation.Exposure;
			std::size_t Written = 0;
			if (EncodeSpatialQueryArtifact(Slot.Result, Slot.Artifact, Written) != ERuntimeStatus::Ready) { Slot.Observation.Status = Spatial::ESpatialStatus::Failed; }
			else { Slot.ArtifactBytes = static_cast<std::uint32_t>(Written); }
		}
	}
}
void FRuntimeSpatialQueryState::Cancel(std::uint32_t Index, std::uint64_t Tick) noexcept
{
	auto& Slot = Slots[Index];
	if (Slot.Observation.Status == Spatial::ESpatialStatus::Pending) { static_cast<void>(Work.RequestCancel(Tick, Slot.Ticket)); Collect(Tick); }
}
void FRuntimeSpatialQueryState::Release(std::uint32_t Index, std::uint64_t Tick) noexcept
{
	Cancel(Index, Tick); Slots[Index].bReleased = true;
	if (Slots[Index].Pins == 0) { Slots[Index] = {}; }
}
void FRuntimeSpatialQueryState::ClosePeer(FProviderPeerKey Peer, std::uint64_t Tick) noexcept
{
	for (std::uint32_t Index = 0; Index < Slots.size(); ++Index) { if (Slots[Index].bUsed && Slots[Index].Owner == Peer) { Release(Index, Tick); } }
}
void FRuntimeSpatialQueryState::Stop(std::uint64_t Tick) noexcept
{
	if (Exposures) { Exposures->Close(); }
	static_cast<void>(Work.DetachAll(Tick)); Collect(Tick);
	for (auto& Slot : Slots) { Slot = {}; }
}
}
