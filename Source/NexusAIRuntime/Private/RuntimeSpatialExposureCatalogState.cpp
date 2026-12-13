#include "RuntimeSpatialExposureCatalogState.h"
#include "Spatial/Providers/SpatialExposureCodec.h"

#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
ESpatialExposurePublicationStatus FSpatialExposureCatalogState::Measure(const FSpatialExposureCatalogConfig& InConfig, FSpatialExposureCatalogCapacity& Out) noexcept
{
	if (InConfig.MaxPublications == 0 || InConfig.MaxRetainedBytes == 0 || !std::atomic_uint64_t::is_always_lock_free)
	{
		return ESpatialExposurePublicationStatus::InvalidConfiguration;
	}
	constexpr auto Max = static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max());
	const auto Base = RuntimeSupport::SharedAllocationSize<FSpatialExposureCatalogState>();
	if (Base > Max || InConfig.MaxPublications > (Max - Base) / sizeof(FEntry)) { return ESpatialExposurePublicationStatus::ByteCapacity; }
	const auto Metadata = Base + static_cast<std::uint64_t>(InConfig.MaxPublications) * sizeof(FEntry);
	if (InConfig.MaxRetainedBytes > Max - Metadata) { return ESpatialExposurePublicationStatus::ByteCapacity; }
	Out = {Metadata + InConfig.MaxRetainedBytes, 2};
	return ESpatialExposurePublicationStatus::Ready;
}
ESpatialExposurePublicationStatus FSpatialExposureCatalogState::Prepare(const FSpatialExposureCatalogConfig& InConfig,
	RuntimeSupport::TShared<FSpatialExposureCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique()) { return ESpatialExposurePublicationStatus::Busy; }
	FSpatialExposureCatalogCapacity Capacity;
	const auto Status = Measure(InConfig, Capacity);
	if (Status != ESpatialExposurePublicationStatus::Ready) { return Status; }
	auto Candidate = RuntimeSupport::TryMakeShared<FSpatialExposureCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(InConfig.MaxPublications)) { return ESpatialExposurePublicationStatus::AllocationFailure; }
	Candidate->Config = InConfig;
	Candidate->bPrepared = true;
	Out = std::move(Candidate);
	return ESpatialExposurePublicationStatus::Ready;
}
FSpatialExposurePublisher FSpatialExposureCatalogState::MakePublisher(const RuntimeSupport::TShared<FSpatialExposureCatalogState>& State) noexcept
{
	return FSpatialExposurePublisher(State);
}
std::uint32_t FSpatialExposureCatalogState::PublishedCount() const noexcept
{
	return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask);
}
bool FSpatialExposureCatalogState::IsClosed() const noexcept
{
	return (Published.load(std::memory_order_acquire) & ClosedBit) != 0;
}
void FSpatialExposureCatalogState::Close() noexcept { Published.fetch_or(ClosedBit, std::memory_order_acq_rel); }
std::uint64_t FSpatialExposureCatalogState::RetainedBytes() const noexcept
{
	const auto Count = PublishedCount();
	return Count == 0 ? 0 : Entries[Count - 1].CumulativeBytes;
}
ESpatialExposurePublicationStatus FSpatialExposureCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix,
	FSpatialExposureCatalogEntryView& Out) const noexcept
{
	if (!bPrepared) { return ESpatialExposurePublicationStatus::NotPrepared; }
	if (VisiblePrefix > PublishedCount()) { return ESpatialExposurePublicationStatus::InvalidConfiguration; }
	if (Index >= VisiblePrefix) { return ESpatialExposurePublicationStatus::UnknownPublication; }
	Out = Entries[Index].View;
	return ESpatialExposurePublicationStatus::Ready;
}
ESpatialExposurePublicationStatus FSpatialExposureCatalogState::Find(FSpatialExposureKey Key, std::uint32_t VisiblePrefix, FSpatialExposureCatalogLease& Out) const noexcept
{
	if (!bPrepared) { return ESpatialExposurePublicationStatus::NotPrepared; }
	if (VisiblePrefix > PublishedCount()) { return ESpatialExposurePublicationStatus::InvalidConfiguration; }
	for (std::uint32_t Index = 0; Index < VisiblePrefix; ++Index)
	{
		if (Entries[Index].View.Key == Key) { Out = Entries[Index].View.Lease; return ESpatialExposurePublicationStatus::Ready; }
	}
	return ESpatialExposurePublicationStatus::UnknownPublication;
}
ESpatialExposurePublicationStatus FSpatialExposureCatalogState::BeginPublish(const RuntimeSupport::TShared<FSpatialExposureCatalogState>& InState,
	std::uint64_t PublicationId, const Spatial::FSpatialExposureLease& Exposure, FSpatialExposurePublication& Out) noexcept
{
	if (Out.State) { return ESpatialExposurePublicationStatus::InvalidConfiguration; }
	if (!InState || !InState->bPrepared) { return ESpatialExposurePublicationStatus::NotPrepared; }
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire)) { return ESpatialExposurePublicationStatus::Busy; }
	auto Reject = [&](ESpatialExposurePublicationStatus Status)
	{
		State->Writer.clear(std::memory_order_release);
		return Status;
	};
	const auto Published = State->Published.load(std::memory_order_acquire);
	if ((Published & ClosedBit) != 0) { return Reject(ESpatialExposurePublicationStatus::Closed); }
	if (PublicationId == 0 || !Exposure || !Exposure->GetSource().IsValid()) { return Reject(ESpatialExposurePublicationStatus::InvalidExposure); }
	const auto Count = static_cast<std::uint32_t>(Published & CountMask);
	const FSpatialExposureKey Key{PublicationId, Exposure->GetSource()};
	bool bAlreadyRetained = false;
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		const auto Retained = Entry.Lease.GetExposure();
		bAlreadyRetained |= Retained.get() == Exposure.get();
		if (Entry.Key != Key) { continue; }
		if (!Spatial::FSpatialExposureCodec::Equal(*Retained, *Exposure)) { return Reject(ESpatialExposurePublicationStatus::IdentityConflict); }
		Out.State = std::move(State);
		Out.Key = Key; Out.Index = Index; Out.bNew = false;
		return ESpatialExposurePublicationStatus::Ready;
	}
	if (Count == State->Config.MaxPublications) { return Reject(ESpatialExposurePublicationStatus::Full); }
	const auto Used = Count == 0 ? 0 : State->Entries[Count - 1].CumulativeBytes;
	const auto RasterBytes = Exposure->GetRetainedStorageBytes();
	const auto Charge = bAlreadyRetained ? 0 : RasterBytes;
	if (Charge > State->Config.MaxRetainedBytes - Used) { return Reject(ESpatialExposurePublicationStatus::ByteCapacity); }
	auto& Entry = State->Entries[Count];
	Entry.View.Key = Key;
	Entry.View.Lease.Key = Key;
	Entry.View.Lease.Exposure = Exposure;
	Entry.View.RetainedBytes = RasterBytes;
	Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State);
	Out.Key = Key; Out.Index = Count; Out.bNew = true;
	return ESpatialExposurePublicationStatus::Ready;
}
FSpatialExposurePublication::~FSpatialExposurePublication() noexcept { Abort(); }
void FSpatialExposurePublication::Abort() noexcept
{
	if (!State) { return; }
	if (bNew) { State->Entries[Index] = {}; }
	State->Writer.clear(std::memory_order_release);
	State.reset(); bNew = false;
}
ESpatialExposurePublicationStatus FSpatialExposurePublication::Commit(FSpatialExposureKey& Out) noexcept
{
	if (!State) { return ESpatialExposurePublicationStatus::NotPrepared; }
	bool bCommitted = false;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		bCommitted = State->Published.compare_exchange_strong(Expected, static_cast<std::uint64_t>(Index) + 1,
			std::memory_order_release, std::memory_order_relaxed);
	}
	else { bCommitted = !State->IsClosed(); }
	if (!bCommitted) { Abort(); return ESpatialExposurePublicationStatus::Closed; }
	Out = Key;
	bNew = false;
	State->Writer.clear(std::memory_order_release);
	State.reset();
	return ESpatialExposurePublicationStatus::Ready;
}
FSpatialExposurePublisher::FSpatialExposurePublisher(RuntimeSupport::TShared<FSpatialExposureCatalogState> InState) noexcept : State(std::move(InState)) {}
FSpatialExposurePublisher::~FSpatialExposurePublisher() noexcept = default;
FSpatialExposurePublisher::FSpatialExposurePublisher(FSpatialExposurePublisher&& Other) noexcept = default;
FSpatialExposurePublisher& FSpatialExposurePublisher::operator=(FSpatialExposurePublisher&& Other) noexcept = default;
ESpatialExposurePublicationStatus FSpatialExposurePublisher::TryPublish(std::uint64_t PublicationId,
	const Spatial::FSpatialExposureLease& Exposure, FSpatialExposureKey& OutKey) const noexcept
{
	FSpatialExposurePublication Publication;
	const auto Status = FSpatialExposureCatalogState::BeginPublish(State, PublicationId, Exposure, Publication);
	return Status == ESpatialExposurePublicationStatus::Ready ? Publication.Commit(OutKey) : Status;
}
}
