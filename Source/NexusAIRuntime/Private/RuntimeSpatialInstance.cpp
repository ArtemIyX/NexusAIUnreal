#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FSpatialOperation
{
public:
	explicit FSpatialOperation(std::atomic_flag& InGate) noexcept : Gate(InGate), bHeld(!Gate.test_and_set(std::memory_order_acquire)) {}
	~FSpatialOperation() noexcept { if (bHeld) { Gate.clear(std::memory_order_release); } }
	[[nodiscard]] explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld;
};
}

ERuntimeStatus FRuntimeInstance::ReadSpatialServiceDiagnostics(FRuntimeOwner Owner, FSpatialServiceDiagnostics& Out) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	Out = State->Spatial->Diagnostics;
	return ERuntimeStatus::Ready;
}

FSpatialServiceResult FRuntimeInstance::RegisterSpatialTile(FRuntimeOwner Owner, FSpatialTileDefinition Definition, FSpatialTileHandle& Out) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	return State->Spatial->Register(*State, Definition, {}, Out);
}
FSpatialServiceResult FRuntimeInstance::RequestSpatialCoverRevision(FRuntimeOwner Owner, FSpatialTileHandle Handle,
	const Spatial::FSpatialRevision& Revision, FSpatialRequestProviders Providers) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialTile}; }
	return State->Spatial->Request(Index, Revision, Providers, State->Clock.Observe().Tick);
}
FSpatialServiceResult FRuntimeInstance::RetireSpatialTile(FRuntimeOwner Owner, FSpatialTileHandle Handle) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialTile}; }
	State->Spatial->Retire(Index, State->Clock.Observe().Tick);
	return {};
}
ERuntimeStatus FRuntimeInstance::ReadSpatialTile(FRuntimeOwner Owner, FSpatialTileHandle Handle, FSpatialTileObservation& Out) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return ERuntimeStatus::StaleSpatialTile; }
	Out = State->Spatial->Tiles[Index].Observation;
	return ERuntimeStatus::Ready;
}
FSpatialServiceResult FRuntimeInstance::AcquireSpatialCover(FRuntimeOwner Owner, FSpatialTileHandle Handle,
	const Spatial::FSpatialRevision& Expected, Spatial::FSpatialCoverLease& Out) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasHistoryOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialTile}; }
	const auto& Tile = State->Spatial->Tiles[Index];
	if (Expected != Tile.Observation.Requested || (Tile.Cover && Expected != Tile.Cover->GetRevision()))
	{
		return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision};
	}
	if (!Tile.Cover) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::Unavailable}; }
	Out = Tile.Cover;
	return {ERuntimeStatus::Ready, Tile.Observation.CoverStatus};
}
FSpatialServiceResult FRuntimeInstance::QueueSpatialTerrain(FRuntimeOwner Owner, FSpatialTileHandle Handle,
	const Spatial::FSpatialRevision& Revision, const Spatial::FSpatialTerrainGrid& Grid, std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialTile}; }
	return State->Spatial->QueueTerrain(Index, Revision, Grid, Samples);
}
FSpatialServiceResult FRuntimeInstance::AcquireSpatialTerrain(FRuntimeOwner Owner, FSpatialTileHandle Handle,
	const Spatial::FSpatialRevision& Expected, Spatial::FSpatialTerrainLease& Out) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasHistoryOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialTile}; }
	const auto& Tile = State->Spatial->Tiles[Index];
	if (Expected != Tile.Observation.Requested || (Tile.Terrain && Expected != Tile.Terrain->GetSource()))
	{
		return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision};
	}
	if (!Tile.Terrain) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::Unavailable}; }
	Out = Tile.Terrain;
	return {};
}
FSpatialServiceResult FRuntimeInstance::AttachSpatialProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor,
	AITransport::FProducerPort&& Outbound, FSpatialProviderHandle& Out) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	auto& Service = *State->Spatial;
	if (Owner.bHost || Service.IsManaged() || State->Clock.Observe().Tick != 0 || !State->Clock.Observe().bPaused) { return {ERuntimeStatus::InvalidTransition}; }
	AITransport::FProducerPortDescription Port;
	if (Outbound.Describe(Port) != AITransport::ETransportStatus::Success || Port.QueueSlots < Service.Config.LogicalCreditsPerLink
		|| Port.PayloadLimit < 4096 || Port.Destination.Id != Descriptor.Peer.Source || Port.Destination.Generation != Descriptor.Peer.Generation
		|| !ValidSpatialProvider(Descriptor, Port.QueueSlots, Service.Config.LogicalCreditsPerLink)
		|| Service.FindProvider(Descriptor.Id) != NoSpatialSlot) { return {ERuntimeStatus::InvalidConfiguration}; }
	bool Ingress = false;
	for (const auto& Stream : State->Admission.Streams)
	{
		if (Stream.bAttached && !Stream.bClosed && Stream.Binding.Requester.Id == Descriptor.Peer.Source
			&& Stream.Binding.Requester.Generation == Descriptor.Peer.Generation && Stream.Binding.Pair.Generation == Descriptor.Peer.Connection)
		{
			Ingress = true;
			break;
		}
	}
	if (!Ingress) { return {ERuntimeStatus::InvalidConfiguration}; }
	std::uint32_t Free = NoSpatialSlot;
	for (std::uint32_t Index = 0; Index < Service.Links.size(); ++Index) { if (!Service.Links[Index].bUsed) { Free = Index; break; } }
	if (Free == NoSpatialSlot) { return {ERuntimeStatus::CapacityExceeded}; }
	FProviderBinding Binding;
	const auto Bound = Service.Ledger.Bind(Descriptor, {}, Binding);
	if (Bound != EProviderStatus::Ready) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::InvalidInput, Bound}; }
	auto& Link = Service.Links[Free];
	Link.Descriptor = Descriptor; Link.Binding = Binding; Link.Outbound = std::move(Outbound); Link.QueueSlots = Port.QueueSlots; Link.bUsed = true; Link.bActive = true;
	Service.Setup.Links[Service.Setup.Providers++] = {Descriptor, Port.QueueSlots};
	FSpatialProviderHandle Handle;
	Handle.Instance = State->OwnerIdentity; Handle.Epoch = State->DirectoryEpoch; Handle.Generation = Free + 1; Handle.Slot = Free;
	Out = Handle;
	return {};
}
FSpatialServiceResult FRuntimeInstance::ActivateSpatialProvider(FRuntimeOwner Owner, FSpatialProviderHandle Handle, bool bActivate, bool bReplace) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial) { return {ERuntimeStatus::SpatialDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	if (Handle.Instance != State->OwnerIdentity || Handle.Epoch != State->DirectoryEpoch || Handle.Slot >= State->Spatial->Links.size()
		|| Handle.Generation != Handle.Slot + 1 || !State->Spatial->Links[Handle.Slot].bUsed) { return {ERuntimeStatus::StaleSpatialProvider}; }
	return State->Spatial->Activate(Handle.Slot, bActivate, bReplace, State->Clock.Observe().Tick);
}
ERuntimeStatus FRuntimeInstance::AcquireSpatialSourcePublisher(FRuntimeOwner Owner, FSpatialSourcePublisher& Out) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (State->Spatial->Mode == FRuntimeSpatialState::EMode::Replay) { return ERuntimeStatus::InvalidReplay; }
	Out = FSpatialSourceCatalogState::MakePublisher(State->Spatial->Catalog);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::BeginSpatialRecording(FRuntimeOwner Owner) noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (State->Config.Stimulus.bEnabled || State->Config.Hearing.bEnabled || State->Config.Vision.bEnabled || State->Config.Attention.bEnabled || State->Config.Beliefs.bEnabled || State->Config.Blackboard.bEnabled || State->Config.ConditionBundles.bEnabled || State->Config.Actions.bHfsmEnabled || State->Config.Actions.bReservationsEnabled || State->Config.HfsmPrograms.bEnabled || State->Config.Planning.bGoapEnabled || State->Config.Planning.bHtnEnabled || State->Config.PlanningPrograms.bEnabled) { return ERuntimeStatus::InvalidReplay; }
	auto& Service = *State->Spatial;
	if (Service.IsManaged() || State->Clock.Observe().Tick != 0 || State->Admission.Observe().bReplay
		|| State->Config.Admission.TraceRecordsPerStream == 0 || Service.Config.MaxDispatchTraceRecords == 0
		|| Service.CoverPool.HasNonUniqueAnchors() || Service.TerrainPool.HasNonUniqueAnchors()) { return ERuntimeStatus::InvalidTransition; }
	for (const auto& Tile : Service.Tiles) { if (Tile.bUsed) { return ERuntimeStatus::InvalidTransition; } }
	if (Service.Queries)
	{
		if (Service.Queries->Diagnostics.HasNonUniqueAnchors()) { return ERuntimeStatus::InvalidTransition; }
		for (const auto& Query : Service.Queries->Slots) { if (Query.bUsed) { return ERuntimeStatus::InvalidTransition; } }
	}
	const auto QuerySeed = Service.Queries ? Service.Queries->NextIncarnation : State->NextSpatialQueryIncarnation;
	if (QuerySeed == UINT64_MAX || State->NextSpatialTileIncarnation == UINT64_MAX || Service.NextPin == UINT64_MAX
		|| Service.Setup.InitialProviderIncarnation == UINT64_MAX) { return ERuntimeStatus::GenerationExhausted; }
	Service.Setup.InitialQueryIncarnation = QuerySeed;
	Service.Setup.InitialTileIncarnation = State->NextSpatialTileIncarnation;
	Service.Setup.InitialPinOrdinal = Service.NextPin;
	Service.Setup.Config = State->Config;
	Service.Mode = FRuntimeSpatialState::EMode::Recording;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::ReadSpatialReplaySetup(FRuntimeOwner Owner, FSpatialReplaySetup& Out) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || State->Spatial->Mode != FRuntimeSpatialState::EMode::Recording) { return ERuntimeStatus::InvalidTransition; }
	if (State->bRuntimeRecording || State->bRuntimeReplay) { return ERuntimeStatus::InvalidReplay; }
	if (State->Spatial->bDispatchMismatch) { return ERuntimeStatus::InvalidReplay; }
	FSpatialReplaySetup Candidate = State->Spatial->Setup;
	Candidate.ManifestCount = State->Spatial->Catalog->PublishedCount();
	Candidate.DispatchCount = State->Spatial->DispatchCount;
	Candidate.ExposureManifestCount = State->Spatial->Queries ? State->Spatial->Queries->Exposures->PublishedCount() : 0;
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopySpatialSourceRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || (State->Spatial->Mode != FRuntimeSpatialState::EMode::Recording && !State->bRuntimeReplay)) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten)})) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialSourceCatalogEntryView Entry;
	if (State->Spatial->Catalog->ReadEntry(Index, State->Spatial->Catalog->PublishedCount(), Entry) != ESpatialSourcePublicationStatus::Ready)
	{
		return ERuntimeStatus::Empty;
	}
	std::size_t Written = 0;
	const auto Status = Spatial::FSpatialNavSourceCodec::Write(*Entry.Lease.GetNav(), Bytes, Written);
	if (Status != Spatial::ESpatialStatus::Ready) { return Status == Spatial::ESpatialStatus::Capacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::SpatialFailure; }
	OutKey = Entry.Key; OutWritten = Written;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopySpatialSourceVisibility(FRuntimeOwner Owner, std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || (State->Spatial->Mode != FRuntimeSpatialState::EMode::Recording && !State->bRuntimeReplay)) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({std::as_bytes(Values), RuntimeReplayOutput::Bytes(OutCount)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (Values.size() < State->Spatial->VisibilityCount) { return ERuntimeStatus::CapacityExceeded; }
	std::copy_n(State->Spatial->Visibility.begin(), State->Spatial->VisibilityCount, Values.begin());
	OutCount = State->Spatial->VisibilityCount;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopySpatialDispatch(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	FSpatialOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial) { return ERuntimeStatus::SpatialDisabled; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || State->Spatial->Mode == FRuntimeSpatialState::EMode::Manual) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(Out), RuntimeReplayOutput::Bytes(OutWritten)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (Index >= State->Spatial->DispatchCount) { return ERuntimeStatus::UnknownSpatialDispatch; }
	const auto Record = State->Spatial->Dispatches[Index];
	if (Bytes.size() < Record.Bytes) { return ERuntimeStatus::CapacityExceeded; }
	std::copy_n(State->Spatial->DispatchBytes.begin() + State->Spatial->DispatchOffsets[Index], Record.Bytes, Bytes.begin());
	Out = Record; OutWritten = Record.Bytes;
	return ERuntimeStatus::Ready;
}
}
