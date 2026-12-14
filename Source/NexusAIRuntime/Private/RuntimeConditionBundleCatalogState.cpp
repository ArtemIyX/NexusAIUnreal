#include "RuntimeConditionBundleCatalogState.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
EConditionBundlePublicationStatus FRuntimeConditionBundleCatalogState::Measure(const FRuntimeConditionBundleCatalogConfig& Config, FRuntimeConditionBundleCatalogCapacity& Out) noexcept
{
	if (!Config.bEnabled) { Out = {}; return EConditionBundlePublicationStatus::Ready; }
	const auto& Limits = Config.BundleLimits;
	const auto Maximum = static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (!Config.MaxRevisions || Config.MaxRevisions > 64 || !Config.MaxRetainedBytes
		|| !Limits.MaxFieldsPerLayout || Limits.MaxFieldsPerLayout > ConditionVM::ConditionBundleMaxFieldsPerLayout
		|| !Limits.MaxPrograms || Limits.MaxPrograms > ConditionVM::ConditionBundleMaxPrograms
		|| !Limits.MaxAgentBytes || Limits.MaxAgentBytes > 512 || !Limits.MaxSquadBytes || Limits.MaxSquadBytes > 1024
		|| !Limits.MaxNameBytes || Limits.MaxNameBytes > 16 * 1024
		|| !Limits.MaxPreparedBytes || Limits.MaxPreparedBytes > 512 * 1024
		|| !Limits.MaxCanonicalBytes || Limits.MaxCanonicalBytes > 128 * 1024
		|| !std::atomic_uint64_t::is_always_lock_free) { return EConditionBundlePublicationStatus::InvalidConfiguration; }
	const auto Base = RuntimeSupport::SharedAllocationSize<FRuntimeConditionBundleCatalogState>();
	if (Config.MaxRevisions > (Maximum - Base) / sizeof(FEntry)) { return EConditionBundlePublicationStatus::ByteCapacity; }
	const auto Metadata = Base + std::uint64_t(Config.MaxRevisions) * sizeof(FEntry);
	if (Config.MaxRetainedBytes > Maximum - Metadata) { return EConditionBundlePublicationStatus::ByteCapacity; }
	Out = {Metadata + Config.MaxRetainedBytes, 2}; return EConditionBundlePublicationStatus::Ready;
}
EConditionBundlePublicationStatus FRuntimeConditionBundleCatalogState::Prepare(const FRuntimeConditionBundleCatalogConfig& Config, RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique()) { return EConditionBundlePublicationStatus::Busy; }
	FRuntimeConditionBundleCatalogCapacity Capacity;
	const auto Status = Measure(Config, Capacity);
	if (Status != EConditionBundlePublicationStatus::Ready) { return Status; }
	if (!Config.bEnabled) { Out.reset(); return EConditionBundlePublicationStatus::Ready; }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeConditionBundleCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(Config.MaxRevisions)) { return EConditionBundlePublicationStatus::AllocationFailure; }
	Candidate->Config = Config; Out = std::move(Candidate); return EConditionBundlePublicationStatus::Ready;
}
FConditionBundlePublisher FRuntimeConditionBundleCatalogState::MakePublisher(const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& State) noexcept { return FConditionBundlePublisher(State); }
std::uint32_t FRuntimeConditionBundleCatalogState::PublishedCount() const noexcept { return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask); }
bool FRuntimeConditionBundleCatalogState::IsClosed() const noexcept { return (Published.load(std::memory_order_acquire) & ClosedBit) != 0; }
void FRuntimeConditionBundleCatalogState::Close() noexcept { Published.fetch_or(ClosedBit, std::memory_order_acq_rel); }
std::uint64_t FRuntimeConditionBundleCatalogState::RetainedBytes() const noexcept { const auto Count = PublishedCount(); return Count ? Entries[Count - 1].CumulativeBytes : 0; }
EConditionBundlePublicationStatus FRuntimeConditionBundleCatalogState::Find(ConditionVM::FConditionBundleKey Key, std::uint32_t Prefix, ConditionVM::FConditionBundleLease& Out) const noexcept
{
	if (!Config.bEnabled) { return EConditionBundlePublicationStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EConditionBundlePublicationStatus::InvalidConfiguration; }
	for (std::uint32_t Index = 0; Index < Prefix; ++Index)
	{
		if (Entries[Index].View.Key == Key) { Out = Entries[Index].View.Lease; return EConditionBundlePublicationStatus::Ready; }
	}
	return EConditionBundlePublicationStatus::UnknownRevision;
}
EConditionBundlePublicationStatus FRuntimeConditionBundleCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t Prefix, FRuntimeConditionBundleCatalogEntryView& Out) const noexcept
{
	if (!Config.bEnabled) { return EConditionBundlePublicationStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EConditionBundlePublicationStatus::InvalidConfiguration; }
	if (Index >= Prefix) { return EConditionBundlePublicationStatus::UnknownRevision; }
	Out = Entries[Index].View; return EConditionBundlePublicationStatus::Ready;
}
EConditionBundlePublicationStatus FRuntimeConditionBundleCatalogState::BeginPublish(const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& InState,
	const ConditionVM::FConditionBundleLease& Bundle, FRuntimeConditionBundlePublication& Out) noexcept
{
	if (Out.State) { return EConditionBundlePublicationStatus::InvalidConfiguration; }
	if (!InState || !InState->Config.bEnabled) { return EConditionBundlePublicationStatus::NotPrepared; }
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire)) { return EConditionBundlePublicationStatus::Busy; }
	const auto Reject = [&](EConditionBundlePublicationStatus Status) { State->Writer.clear(std::memory_order_release); return Status; };
	const auto Published = State->Published.load(std::memory_order_acquire);
	if (Published & ClosedBit) { return Reject(EConditionBundlePublicationStatus::Closed); }
	if (!Bundle || !Bundle->GetKey().Id || !Bundle->GetKey().Revision) { return Reject(EConditionBundlePublicationStatus::InvalidBundle); }
	const auto Count = static_cast<std::uint32_t>(Published & CountMask);
	const auto Key = Bundle->GetKey();
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key != Key) { continue; }
		const auto A = Entry.Lease->GetCanonicalBytes(), B = Bundle->GetCanonicalBytes();
		if (!std::equal(A.begin(), A.end(), B.begin(), B.end())) { return Reject(EConditionBundlePublicationStatus::IdentityConflict); }
		Out.State = std::move(State); Out.Key = Key; Out.Index = Index; return EConditionBundlePublicationStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions) { return Reject(EConditionBundlePublicationStatus::Full); }
	const auto Stats = Bundle->GetStats(); const auto& Limits = State->Config.BundleLimits;
	const auto Charge = Bundle->GetRetainedBytes();
	if (Stats.AgentFields > Limits.MaxFieldsPerLayout || Stats.SquadFields > Limits.MaxFieldsPerLayout
		|| Stats.ProgramCount > Limits.MaxPrograms || Stats.NameBytes > Limits.MaxNameBytes
		|| Bundle->GetAgentLayout().GetStride() > Limits.MaxAgentBytes || Bundle->GetSquadLayout().GetStride() > Limits.MaxSquadBytes
		|| Bundle->GetCanonicalBytes().size() > Limits.MaxCanonicalBytes || Charge > Limits.MaxPreparedBytes
		|| Stats.RetainedBytes != Charge || Stats.CanonicalBytes != Bundle->GetCanonicalBytes().size()) { return Reject(EConditionBundlePublicationStatus::ByteCapacity); }
	const auto Used = Count ? State->Entries[Count - 1].CumulativeBytes : 0;
	if (Charge > State->Config.MaxRetainedBytes - Used) { return Reject(EConditionBundlePublicationStatus::ByteCapacity); }
	auto& Entry = State->Entries[Count]; Entry.View = {Key, Bundle, Charge}; Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State); Out.Key = Key; Out.Index = Count; Out.bNew = true; return EConditionBundlePublicationStatus::Ready;
}
FRuntimeConditionBundlePublication::~FRuntimeConditionBundlePublication() noexcept { Abort(); }
void FRuntimeConditionBundlePublication::Abort() noexcept
{
	if (!State) { return; }
	if (bNew) { State->Entries[Index] = {}; }
	State->Writer.clear(std::memory_order_release); State.reset(); bNew = false;
}
EConditionBundlePublicationStatus FRuntimeConditionBundlePublication::Commit(ConditionVM::FConditionBundleKey& Out) noexcept
{
	if (!State) { return EConditionBundlePublicationStatus::NotPrepared; }
	bool Committed;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		Committed = State->Published.compare_exchange_strong(Expected, std::uint64_t(Index) + 1, std::memory_order_release, std::memory_order_relaxed);
	}
	else { Committed = !State->IsClosed(); }
	if (!Committed) { Abort(); return EConditionBundlePublicationStatus::Closed; }
	Out = Key; bNew = false; State->Writer.clear(std::memory_order_release); State.reset(); return EConditionBundlePublicationStatus::Ready;
}
FConditionBundlePublisher::FConditionBundlePublisher(RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> InState) noexcept : State(std::move(InState)) {}
FConditionBundlePublisher::~FConditionBundlePublisher() noexcept = default;
FConditionBundlePublisher::FConditionBundlePublisher(FConditionBundlePublisher&&) noexcept = default;
FConditionBundlePublisher& FConditionBundlePublisher::operator=(FConditionBundlePublisher&&) noexcept = default;
EConditionBundlePublicationStatus FConditionBundlePublisher::TryPublish(const ConditionVM::FConditionBundleLease& Bundle, ConditionVM::FConditionBundleKey& Out) const noexcept
{
	FRuntimeConditionBundlePublication Publication;
	const auto Status = FRuntimeConditionBundleCatalogState::BeginPublish(State, Bundle, Publication);
	return Status == EConditionBundlePublicationStatus::Ready ? Publication.Commit(Out) : Status;
}
}
