#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialExposureCodec.h"

namespace Nexus::AIRuntime
{
namespace
{
class FQueryOperation
{
public:
	explicit FQueryOperation(std::atomic_flag& In) noexcept : Gate(In), bHeld(!Gate.test_and_set(std::memory_order_acquire)) {}
	~FQueryOperation() noexcept { if (bHeld) { Gate.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld;
};
}
FSpatialServiceResult FRuntimeInstance::AttachSpatialQueryProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor,
	AITransport::FOwnedMessageProducer&& Outbound, FSpatialProviderHandle& Out) noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial || !State->Spatial->Queries) { return {ERuntimeStatus::SpatialQueriesDisabled}; }
	auto& Service = *State->Spatial; auto& Queries = *Service.Queries;
	if (Owner.bHost || Service.IsManaged() || State->Clock.Observe().Tick != 0 || !State->Clock.Observe().bPaused) { return {ERuntimeStatus::InvalidTransition}; }
	AITransport::FOwnedMessageLaneDescription Port;
	constexpr auto Capabilities = Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection)
		| Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability) | Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays);
	if (Outbound.Describe(Port) != AITransport::ETransportStatus::Success || Outbound.HasPublished() || Outbound.IsClosed()
		|| !Port.LaneId.IsValid() || Port.QueueSlots < Service.Config.LogicalCreditsPerLink || Port.MaxPayloadBytes < SpatialQueryMaxRequestBytes
		|| Port.Destination.Id != Descriptor.Peer.Source || Port.Destination.Generation != Descriptor.Peer.Generation
		|| Descriptor.Id == 0 || Descriptor.Mode != EProviderMode::ExternalAsync || Descriptor.Units != EProviderUnits::Metres
		|| Descriptor.Capabilities == 0 || (Descriptor.Capabilities & ~Capabilities) != 0 || Descriptor.MaxInFlight == 0
		|| Descriptor.MaxInFlight > Service.Config.LogicalCreditsPerLink || Descriptor.Peer.Connection == 0
		|| Descriptor.RequestSchema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest)
		|| Descriptor.ResultSchema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult)
		|| Service.FindProvider(Descriptor.Id) != NoSpatialSlot) { return {ERuntimeStatus::InvalidConfiguration}; }
	bool Ingress = false, Retained = false;
	std::uint32_t Free = NoSpatialSlot;
	for (const auto& Stream : State->Admission.Streams)
	{
		if (Stream.bAttached && !Stream.bClosed && Stream.Binding.Requester.Id == Descriptor.Peer.Source
			&& Stream.Binding.Requester.Generation == Descriptor.Peer.Generation && Stream.Binding.Pair.Generation == Descriptor.Peer.Connection) { Ingress = true; break; }
	}
	for (std::uint32_t Index = 0; Index < Service.Links.size(); ++Index)
	{
		const auto& Link = Service.Links[Index];
		if (!Link.bUsed && Free == NoSpatialSlot) { Free = Index; }
		if (Link.bUsed && Link.bLarge && Link.LargeDescription.LaneId == Port.LaneId) { Retained = true; }
	}
	if (!Ingress) { return {ERuntimeStatus::InvalidConfiguration}; }
	if (Free == NoSpatialSlot || (!Retained && Port.RetainedStorageBytes > Queries.Config.MaxRetainedPortBytes - Queries.RetainedPortBytes)) { return {ERuntimeStatus::CapacityExceeded}; }
	FProviderBinding Binding;
	const auto Bound = Service.Ledger.Bind(Descriptor, {}, Binding);
	if (Bound != EProviderStatus::Ready) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::InvalidInput, Bound}; }
	auto& Link = Service.Links[Free];
	Link.Descriptor = Descriptor; Link.Binding = Binding; Link.LargeDescription = Port; Link.QueueSlots = Port.QueueSlots;
	Link.bLarge = true; Link.bUsed = true; Link.bActive = true; Link.LargeOutbound = std::move(Outbound);
	if (!Retained) { Queries.RetainedPortBytes += Port.RetainedStorageBytes; }
	Service.Setup.Links[Service.Setup.Providers++] = {Descriptor, Port.QueueSlots, true, Port.RetainedStorageBytes};
	FSpatialProviderHandle Handle; Handle.Instance = State->OwnerIdentity; Handle.Epoch = State->DirectoryEpoch; Handle.Generation = Free + 1; Handle.Slot = Free;
	Out = Handle; return {};
}
ERuntimeStatus FRuntimeInstance::CopySpatialExposureRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal) const noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial || !State->Spatial->Queries) { return ERuntimeStatus::SpatialQueriesDisabled; }
	if (Lifecycle != ERuntimeLifecycle::Stopped || (State->Spatial->Mode != FRuntimeSpatialState::EMode::Recording && !State->bRuntimeReplay)) { return ERuntimeStatus::InvalidTransition; }
	const auto OrdinalBytes = OutStorageOrdinal ? RuntimeReplayOutput::Bytes(*OutStorageOrdinal) : std::span<const std::byte>{};
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten), OrdinalBytes}))
	{ return ERuntimeStatus::InvalidConfiguration; }
	const auto& Catalog = State->Spatial->Queries->Exposures;
	FSpatialExposureCatalogEntryView Entry;
	if (Catalog->ReadEntry(Index, Catalog->PublishedCount(), Entry) != ESpatialExposurePublicationStatus::Ready) { return ERuntimeStatus::Empty; }
	std::size_t Written = 0;
	const auto Status = Spatial::FSpatialExposureCodec::Write(*Entry.Lease.GetExposure(), Bytes, Written);
	if (Status != Spatial::ESpatialStatus::Ready) { return Status == Spatial::ESpatialStatus::Capacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::SpatialFailure; }
	std::uint32_t Alias = UINT32_MAX;
	for (std::uint32_t Earlier = 0; Earlier < Index; ++Earlier)
	{
		FSpatialExposureCatalogEntryView Previous;
		if (Catalog->ReadEntry(Earlier, Catalog->PublishedCount(), Previous) == ESpatialExposurePublicationStatus::Ready
			&& Previous.Lease.GetExposure().get() == Entry.Lease.GetExposure().get()) { Alias = Earlier; break; }
	}
	OutKey = Entry.Key; OutWritten = Written; if (OutStorageOrdinal) { *OutStorageOrdinal = Alias; } return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::AcquireSpatialExposurePublisher(FRuntimeOwner Owner, FSpatialExposurePublisher& Out) noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial || !State->Spatial->Queries) { return ERuntimeStatus::SpatialQueriesDisabled; }
	if (State->Spatial->Mode == FRuntimeSpatialState::EMode::Replay) { return ERuntimeStatus::InvalidReplay; }
	Out = FSpatialExposureCatalogState::MakePublisher(State->Spatial->Queries->Exposures); return ERuntimeStatus::Ready;
}
FSpatialServiceResult FRuntimeInstance::SubmitSpatialQuery(FRuntimeOwner Owner, const FSpatialRuntimeQueryRequest& Request, FSpatialQueryHandle& Out) noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial || !State->Spatial->Queries) { return {ERuntimeStatus::SpatialQueriesDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	return State->Spatial->Queries->Submit(*State->Spatial, *State, {State->OwnerIdentity, UINT64_MAX, State->DirectoryEpoch}, Request, State->Clock.Observe().Tick, Out);
}
ERuntimeStatus FRuntimeInstance::ReadSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle, FSpatialQueryObservation& Out) const noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Spatial || !State->Spatial->Queries) { return ERuntimeStatus::SpatialQueriesDisabled; }
	const auto Index = State->Spatial->Queries->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return ERuntimeStatus::StaleSpatialQuery; }
	Out = State->Spatial->Queries->Slots[Index].Observation; return ERuntimeStatus::Ready;
}
FSpatialServiceResult FRuntimeInstance::PollSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle, FSpatialRuntimeQueryResult& Out) const noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasHistoryOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial || !State->Spatial->Queries) { return {ERuntimeStatus::SpatialQueriesDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Queries->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialQuery}; }
	const auto& Slot = State->Spatial->Queries->Slots[Index]; const auto Status = Slot.Observation.Status;
	if (Status != Spatial::ESpatialStatus::Ready && Status != Spatial::ESpatialStatus::Empty) { return {ERuntimeStatus::SpatialFailure, Status}; }
	Out = Slot.Result; return {ERuntimeStatus::Ready, Status};
}
FSpatialServiceResult FRuntimeInstance::CancelSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle) noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial || !State->Spatial->Queries) { return {ERuntimeStatus::SpatialQueriesDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Queries->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialQuery}; }
	State->Spatial->Queries->Cancel(Index, State->Clock.Observe().Tick); return {};
}
FSpatialServiceResult FRuntimeInstance::ReleaseSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle) noexcept
{
	FQueryOperation Lock(Operation);
	if (!Lock) { return {ERuntimeStatus::Busy}; }
	if (!HasOwner(Owner)) { return {ERuntimeStatus::StaleOwner}; }
	if (!State->Spatial || !State->Spatial->Queries) { return {ERuntimeStatus::SpatialQueriesDisabled}; }
	if (State->Spatial->IsManaged()) { return {ERuntimeStatus::InvalidTransition}; }
	const auto Index = State->Spatial->Queries->Find(Handle, *State);
	if (Index == NoSpatialSlot) { return {ERuntimeStatus::StaleSpatialQuery}; }
	State->Spatial->Queries->Release(Index, State->Clock.Observe().Tick); return {};
}
}
