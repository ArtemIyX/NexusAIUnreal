#include "RuntimeBeliefNavigationCatalogState.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationCatalogState::Measure(const FRuntimeBeliefNavigationCatalogConfig& Config, FRuntimeBeliefNavigationCatalogCapacity& Out) noexcept
{
	if (!Config.bEnabled) { Out = {}; return EBeliefNavigationPublicationStatus::Ready; }
	const auto& Limits = Config.SnapshotLimits;
	const auto Maximum = static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (!Config.MaxRevisions || Config.MaxRevisions > 64 || !Config.MaxRetainedBytes || !Limits.MaxCells || Limits.MaxCells > UINT32_MAX
		|| Limits.MaxPreparedBytes > Maximum || Limits.MaxCanonicalBytes > UINT32_MAX || Limits.MaxColdPeakBytes > Maximum
		|| !std::atomic_uint64_t::is_always_lock_free) { return EBeliefNavigationPublicationStatus::InvalidConfiguration; }
	const auto Base = RuntimeSupport::SharedAllocationSize<FRuntimeBeliefNavigationCatalogState>();
	if (Config.MaxRevisions > (Maximum - Base) / sizeof(FEntry)) { return EBeliefNavigationPublicationStatus::ByteCapacity; }
	const auto Metadata = Base + std::uint64_t(Config.MaxRevisions) * sizeof(FEntry);
	if (Config.MaxRetainedBytes > Maximum - Metadata) { return EBeliefNavigationPublicationStatus::ByteCapacity; }
	Out = {Metadata + Config.MaxRetainedBytes, 2}; return EBeliefNavigationPublicationStatus::Ready;
}
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationCatalogState::Prepare(const FRuntimeBeliefNavigationCatalogConfig& Config, RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique()) { return EBeliefNavigationPublicationStatus::Busy; }
	FRuntimeBeliefNavigationCatalogCapacity Capacity;
	const auto Status = Measure(Config, Capacity);
	if (Status != EBeliefNavigationPublicationStatus::Ready) { return Status; }
	if (!Config.bEnabled) { Out.reset(); return EBeliefNavigationPublicationStatus::Ready; }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeBeliefNavigationCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(Config.MaxRevisions)) { return EBeliefNavigationPublicationStatus::AllocationFailure; }
	Candidate->Config = Config; Out = std::move(Candidate); return EBeliefNavigationPublicationStatus::Ready;
}
FBeliefNavigationPublisher FRuntimeBeliefNavigationCatalogState::MakePublisher(const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& State) noexcept { return FBeliefNavigationPublisher(State); }
std::uint32_t FRuntimeBeliefNavigationCatalogState::PublishedCount() const noexcept { return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask); }
bool FRuntimeBeliefNavigationCatalogState::IsClosed() const noexcept { return (Published.load(std::memory_order_acquire) & ClosedBit) != 0; }
void FRuntimeBeliefNavigationCatalogState::Close() noexcept { Published.fetch_or(ClosedBit, std::memory_order_acq_rel); }
std::uint64_t FRuntimeBeliefNavigationCatalogState::RetainedBytes() const noexcept { const auto Count = PublishedCount(); return Count ? Entries[Count - 1].CumulativeBytes : 0; }
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationCatalogState::Find(Beliefs::FBeliefNavigationKey Key, std::uint32_t Prefix, Beliefs::FBeliefNavigationLease& Out) const noexcept
{
	if (!Config.bEnabled) { return EBeliefNavigationPublicationStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EBeliefNavigationPublicationStatus::InvalidConfiguration; }
	for (std::uint32_t Index = 0; Index < Prefix; ++Index)
	{
		if (Entries[Index].View.Key == Key) { Out = Entries[Index].View.Lease; return EBeliefNavigationPublicationStatus::Ready; }
	}
	return EBeliefNavigationPublicationStatus::UnknownRevision;
}
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t Prefix, FRuntimeBeliefNavigationCatalogEntryView& Out) const noexcept
{
	if (!Config.bEnabled) { return EBeliefNavigationPublicationStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EBeliefNavigationPublicationStatus::InvalidConfiguration; }
	if (Index >= Prefix) { return EBeliefNavigationPublicationStatus::UnknownRevision; }
	Out = Entries[Index].View; return EBeliefNavigationPublicationStatus::Ready;
}
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationCatalogState::BeginPublish(const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& InState,
	const Beliefs::FBeliefNavigationLease& Navigation, FRuntimeBeliefNavigationPublication& Out) noexcept
{
	if (Out.State) { return EBeliefNavigationPublicationStatus::InvalidConfiguration; }
	if (!InState || !InState->Config.bEnabled) { return EBeliefNavigationPublicationStatus::NotPrepared; }
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire)) { return EBeliefNavigationPublicationStatus::Busy; }
	const auto Reject = [&](EBeliefNavigationPublicationStatus Status) { State->Writer.clear(std::memory_order_release); return Status; };
	const auto Published = State->Published.load(std::memory_order_acquire);
	if (Published & ClosedBit) { return Reject(EBeliefNavigationPublicationStatus::Closed); }
	if (!Navigation || !Navigation->GetKey().Id || !Navigation->GetKey().Revision) { return Reject(EBeliefNavigationPublicationStatus::InvalidNavigation); }
	const auto Count = static_cast<std::uint32_t>(Published & CountMask);
	const auto Key = Navigation->GetKey();
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key.Revision == Key.Revision && Entry.Key.Id != Key.Id) { return Reject(EBeliefNavigationPublicationStatus::IdentityConflict); }
		if (Entry.Key != Key) { continue; }
		const auto A = Entry.Lease->GetCanonicalBytes(), B = Navigation->GetCanonicalBytes();
		if (!std::equal(A.begin(), A.end(), B.begin(), B.end())) { return Reject(EBeliefNavigationPublicationStatus::IdentityConflict); }
		Out.State = std::move(State); Out.Key = Key; Out.Index = Index; return EBeliefNavigationPublicationStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions) { return Reject(EBeliefNavigationPublicationStatus::Full); }
	const auto Stats = Navigation->GetStats(); const auto& Limits = State->Config.SnapshotLimits;
	const auto Charge = Navigation->GetRetainedBytes();
	if (Navigation->GetCellCount() > Limits.MaxCells || Stats.CellCount != Navigation->GetCellCount()
		|| Navigation->GetCanonicalBytes().size() > Limits.MaxCanonicalBytes || Charge > Limits.MaxPreparedBytes
		|| Stats.OptionalCacheBytes > Limits.MaxOptionalCacheBytes || Charge > Limits.MaxColdPeakBytes
		|| Stats.ColdScratchBytes > Limits.MaxColdPeakBytes - Charge) { return Reject(EBeliefNavigationPublicationStatus::ByteCapacity); }
	const auto Used = Count ? State->Entries[Count - 1].CumulativeBytes : 0;
	if (Charge > State->Config.MaxRetainedBytes - Used) { return Reject(EBeliefNavigationPublicationStatus::ByteCapacity); }
	auto& Entry = State->Entries[Count]; Entry.View = {Key, Navigation, Charge}; Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State); Out.Key = Key; Out.Index = Count; Out.bNew = true; return EBeliefNavigationPublicationStatus::Ready;
}
FRuntimeBeliefNavigationPublication::~FRuntimeBeliefNavigationPublication() noexcept { Abort(); }
void FRuntimeBeliefNavigationPublication::Abort() noexcept
{
	if (!State) { return; }
	if (bNew) { State->Entries[Index] = {}; }
	State->Writer.clear(std::memory_order_release); State.reset(); bNew = false;
}
EBeliefNavigationPublicationStatus FRuntimeBeliefNavigationPublication::Commit(Beliefs::FBeliefNavigationKey& Out) noexcept
{
	if (!State) { return EBeliefNavigationPublicationStatus::NotPrepared; }
	bool Committed;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		Committed = State->Published.compare_exchange_strong(Expected, std::uint64_t(Index) + 1, std::memory_order_release, std::memory_order_relaxed);
	}
	else { Committed = !State->IsClosed(); }
	if (!Committed) { Abort(); return EBeliefNavigationPublicationStatus::Closed; }
	Out = Key; bNew = false; State->Writer.clear(std::memory_order_release); State.reset(); return EBeliefNavigationPublicationStatus::Ready;
}
FBeliefNavigationPublisher::FBeliefNavigationPublisher(RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> InState) noexcept : State(std::move(InState)) {}
FBeliefNavigationPublisher::~FBeliefNavigationPublisher() noexcept = default;
FBeliefNavigationPublisher::FBeliefNavigationPublisher(FBeliefNavigationPublisher&&) noexcept = default;
FBeliefNavigationPublisher& FBeliefNavigationPublisher::operator=(FBeliefNavigationPublisher&&) noexcept = default;
EBeliefNavigationPublicationStatus FBeliefNavigationPublisher::TryPublish(const Beliefs::FBeliefNavigationLease& Navigation, Beliefs::FBeliefNavigationKey& Out) const noexcept
{
	FRuntimeBeliefNavigationPublication Publication;
	const auto Status = FRuntimeBeliefNavigationCatalogState::BeginPublish(State, Navigation, Publication);
	return Status == EBeliefNavigationPublicationStatus::Ready ? Publication.Commit(Out) : Status;
}
}
