#include "RuntimeSpatialSourceCatalogState.h"
#include "AIRuntime/RuntimeSpatialSourceCatalog.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialProviderRevision.h"

#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
ESpatialSourcePublicationStatus FSpatialSourceCatalogState::Measure(const FSpatialSourceCatalogConfig& InConfig, FSpatialSourceCatalogCapacity& Out) noexcept
{
	if (InConfig.MaxRevisions == 0 || InConfig.MaxRetainedBytes == 0 || !std::atomic_uint64_t::is_always_lock_free)
	{
		return ESpatialSourcePublicationStatus::InvalidConfiguration;
	}
	constexpr auto Max = static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max());
	const auto Base = RuntimeSupport::SharedAllocationSize<FSpatialSourceCatalogState>();
	if (Base > Max || InConfig.MaxRevisions > (Max - Base) / sizeof(FEntry)) { return ESpatialSourcePublicationStatus::ByteCapacity; }
	const auto Metadata = Base + static_cast<std::uint64_t>(InConfig.MaxRevisions) * sizeof(FEntry);
	if (InConfig.MaxRetainedBytes > Max - Metadata) { return ESpatialSourcePublicationStatus::ByteCapacity; }
	Out = {Metadata + InConfig.MaxRetainedBytes, 2};
	return ESpatialSourcePublicationStatus::Ready;
}
ESpatialSourcePublicationStatus FSpatialSourceCatalogState::Prepare(const FSpatialSourceCatalogConfig& InConfig,
	RuntimeSupport::TShared<FSpatialSourceCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique()) { return ESpatialSourcePublicationStatus::Busy; }
	FSpatialSourceCatalogCapacity Capacity;
	const auto Status = Measure(InConfig, Capacity);
	if (Status != ESpatialSourcePublicationStatus::Ready) { return Status; }
	auto Candidate = RuntimeSupport::TryMakeShared<FSpatialSourceCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(InConfig.MaxRevisions)) { return ESpatialSourcePublicationStatus::AllocationFailure; }
	Candidate->Config = InConfig; Candidate->bPrepared = true;
	Out = std::move(Candidate);
	return ESpatialSourcePublicationStatus::Ready;
}
FSpatialSourcePublisher FSpatialSourceCatalogState::MakePublisher(const RuntimeSupport::TShared<FSpatialSourceCatalogState>& State) noexcept
{
	return FSpatialSourcePublisher(State);
}
std::uint32_t FSpatialSourceCatalogState::PublishedCount() const noexcept
{
	return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask);
}
bool FSpatialSourceCatalogState::IsClosed() const noexcept { return (Published.load(std::memory_order_acquire) & ClosedBit) != 0; }
void FSpatialSourceCatalogState::Close() noexcept { Published.fetch_or(ClosedBit, std::memory_order_acq_rel); }
std::uint64_t FSpatialSourceCatalogState::RetainedBytes() const noexcept
{
	const auto Count = PublishedCount();
	return Count == 0 ? 0 : Entries[Count - 1].CumulativeBytes;
}
ESpatialSourcePublicationStatus FSpatialSourceCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix,
	FSpatialSourceCatalogEntryView& Out) const noexcept
{
	if (!bPrepared) { return ESpatialSourcePublicationStatus::NotPrepared; }
	const auto Count = PublishedCount();
	if (VisiblePrefix > Count) { return ESpatialSourcePublicationStatus::InvalidConfiguration; }
	if (Index >= VisiblePrefix) { return ESpatialSourcePublicationStatus::UnknownRevision; }
	Out = Entries[Index].View;
	return ESpatialSourcePublicationStatus::Ready;
}
ESpatialSourcePublicationStatus FSpatialSourceCatalogState::Find(FSpatialSourceKey Key, std::uint32_t VisiblePrefix, FSpatialSourceLease& Out) const noexcept
{
	if (!bPrepared) { return ESpatialSourcePublicationStatus::NotPrepared; }
	if (VisiblePrefix > PublishedCount()) { return ESpatialSourcePublicationStatus::InvalidConfiguration; }
	for (std::uint32_t Index = 0; Index < VisiblePrefix; ++Index)
	{
		if (Entries[Index].View.Key == Key) { Out = Entries[Index].View.Lease; return ESpatialSourcePublicationStatus::Ready; }
	}
	return ESpatialSourcePublicationStatus::UnknownRevision;
}
ESpatialSourcePublicationStatus FSpatialSourceCatalogState::BeginPublish(const RuntimeSupport::TShared<FSpatialSourceCatalogState>& InState,
	const Spatial::FSpatialNavLease& Nav, FSpatialSourcePublication& Out) noexcept
{
	if (Out.State) { return ESpatialSourcePublicationStatus::InvalidConfiguration; }
	if (!InState || !InState->bPrepared) { return ESpatialSourcePublicationStatus::NotPrepared; }
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire)) { return ESpatialSourcePublicationStatus::Busy; }
	auto Reject = [&](ESpatialSourcePublicationStatus Status)
	{
		State->Writer.clear(std::memory_order_release);
		return Status;
	};
	const auto Published = State->Published.load(std::memory_order_acquire);
	if ((Published & ClosedBit) != 0) { return Reject(ESpatialSourcePublicationStatus::Closed); }
	if (!Nav || !Nav->GetRevision().IsValid()) { return Reject(ESpatialSourcePublicationStatus::InvalidSource); }
	const auto Count = static_cast<std::uint32_t>(Published & CountMask);
	const FSpatialSourceKey Key{Nav->GetRevision()};
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key != Key) { continue; }
		if (!Spatial::FSpatialNavSourceCodec::Equal(*Entry.Lease.GetNav(), *Nav)) { return Reject(ESpatialSourcePublicationStatus::IdentityConflict); }
		Out.State = std::move(State); Out.Key = Key; Out.Index = Index; Out.bNew = false;
		return ESpatialSourcePublicationStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions) { return Reject(ESpatialSourcePublicationStatus::Full); }
	std::array<std::byte, Spatial::FSpatialProviderRevisionCodec::EncodedBytes> Revision;
	if (Spatial::FSpatialProviderRevisionCodec::Encode(Nav->GetRevision(), Revision) != Spatial::ESpatialStatus::Ready)
	{
		return Reject(ESpatialSourcePublicationStatus::InvalidSource);
	}
	FProviderCapacity ContextCapacity;
	if (FProviderData::Measure(SpatialSourceContextSchema, Revision, {}, ContextCapacity, 0) != EProviderStatus::Ready)
	{
		return Reject(ESpatialSourcePublicationStatus::InvalidSource);
	}
	const auto Used = Count == 0 ? 0 : State->Entries[Count - 1].CumulativeBytes;
	const auto Available = State->Config.MaxRetainedBytes - Used;
	const auto NavBytes = Nav->GetRetainedStorageBytes();
	if (NavBytes > Available || ContextCapacity.ReservedBytes > Available - NavBytes) { return Reject(ESpatialSourcePublicationStatus::ByteCapacity); }
	FProviderDataLease Context;
	const auto Prepared = FProviderData::Prepare(SpatialSourceContextSchema, Revision, {}, Context, 0);
	if (Prepared != EProviderStatus::Ready) { return Reject(ESpatialSourcePublicationStatus::AllocationFailure); }
	auto& Entry = State->Entries[Count];
	Entry.View.Key = Key; Entry.View.Lease.Nav = Nav; Entry.View.Lease.Context = std::move(Context);
	Entry.View.RetainedBytes = NavBytes + Entry.View.Lease.Context->GetRetainedBytes();
	Entry.CumulativeBytes = Used + Entry.View.RetainedBytes;
	Out.State = std::move(State); Out.Key = Key; Out.Index = Count; Out.bNew = true;
	return ESpatialSourcePublicationStatus::Ready;
}
FSpatialSourcePublication::~FSpatialSourcePublication() noexcept { Abort(); }
void FSpatialSourcePublication::Abort() noexcept
{
	if (!State) { return; }
	if (bNew) { State->Entries[Index] = {}; }
	State->Writer.clear(std::memory_order_release);
	State.reset(); bNew = false;
}
ESpatialSourcePublicationStatus FSpatialSourcePublication::Commit(FSpatialSourceKey& Out) noexcept
{
	if (!State) { return ESpatialSourcePublicationStatus::NotPrepared; }
	bool bCommitted = false;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		bCommitted = State->Published.compare_exchange_strong(Expected, static_cast<std::uint64_t>(Index) + 1, std::memory_order_release, std::memory_order_relaxed);
	}
	else { bCommitted = !State->IsClosed(); }
	if (!bCommitted) { Abort(); return ESpatialSourcePublicationStatus::Closed; }
	Out = Key;
	bNew = false;
	State->Writer.clear(std::memory_order_release);
	State.reset();
	return ESpatialSourcePublicationStatus::Ready;
}
FSpatialSourcePublisher::FSpatialSourcePublisher(RuntimeSupport::TShared<FSpatialSourceCatalogState> InState) noexcept : State(std::move(InState)) {}
FSpatialSourcePublisher::~FSpatialSourcePublisher() noexcept = default;
FSpatialSourcePublisher::FSpatialSourcePublisher(FSpatialSourcePublisher&& Other) noexcept = default;
FSpatialSourcePublisher& FSpatialSourcePublisher::operator=(FSpatialSourcePublisher&& Other) noexcept = default;
ESpatialSourcePublicationStatus FSpatialSourcePublisher::TryPublish(const Spatial::FSpatialNavLease& Nav, FSpatialSourceKey& OutKey) const noexcept
{
	FSpatialSourcePublication Publication;
	const auto Status = FSpatialSourceCatalogState::BeginPublish(State, Nav, Publication);
	return Status == ESpatialSourcePublicationStatus::Ready ? Publication.Commit(OutKey) : Status;
}
}
