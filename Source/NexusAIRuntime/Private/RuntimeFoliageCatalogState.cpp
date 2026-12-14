#include "RuntimeFoliageCatalogState.h"
#include "RuntimeFoliageCodec.h"
#include "Foliage/FoliageSnapshot.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
EFoliageSceneStatus FRuntimeFoliageCatalogState::Measure(const FRuntimeFoliageConfig& C, FRuntimeFoliageCatalogCapacity& Out) noexcept
{
	if (!C.bEnabled) { Out = {}; return EFoliageSceneStatus::Ready; }
	if (C.MaxRevisions == 0 || C.MaxRevisions > 64 || C.MaxRetainedBytes == 0
		|| !RuntimeFoliageCodecDetail::ValidLimits(C.SceneLimits) || !std::atomic_uint64_t::is_always_lock_free) { return EFoliageSceneStatus::InvalidConfiguration; }
	const auto Max = std::uint64_t((std::numeric_limits<std::ptrdiff_t>::max)());
	const auto Base = RuntimeSupport::SharedAllocationSize<FRuntimeFoliageCatalogState>();
	if (C.MaxRevisions > (Max - Base) / sizeof(FEntry)) { return EFoliageSceneStatus::ByteCapacity; }
	const auto Metadata = Base + std::uint64_t(C.MaxRevisions) * sizeof(FEntry);
	if (C.MaxRetainedBytes > Max - Metadata) { return EFoliageSceneStatus::ByteCapacity; }
	Out = {Metadata + C.MaxRetainedBytes, 2}; return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus FRuntimeFoliageCatalogState::Prepare(const FRuntimeFoliageConfig& C, RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique()) { return EFoliageSceneStatus::Busy; }
	FRuntimeFoliageCatalogCapacity Capacity;
	const auto Status = Measure(C, Capacity);
	if (Status != EFoliageSceneStatus::Ready) { return Status; }
	if (!C.bEnabled) { Out.reset(); return EFoliageSceneStatus::Ready; }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeFoliageCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(C.MaxRevisions)) { return EFoliageSceneStatus::AllocationFailure; }
	Candidate->Config = C; Out = std::move(Candidate); return EFoliageSceneStatus::Ready;
}
FRuntimeFoliagePublisher FRuntimeFoliageCatalogState::MakePublisher(const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& State) noexcept { return FRuntimeFoliagePublisher(State); }
std::uint32_t FRuntimeFoliageCatalogState::PublishedCount() const noexcept { return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask); }
bool FRuntimeFoliageCatalogState::IsClosed() const noexcept { return (Published.load(std::memory_order_acquire) & ClosedBit) != 0; }
void FRuntimeFoliageCatalogState::Close() noexcept { Published.fetch_or(ClosedBit, std::memory_order_acq_rel); }
std::uint64_t FRuntimeFoliageCatalogState::RetainedBytes() const noexcept { const auto Count = PublishedCount(); return Count == 0 ? 0 : Entries[Count - 1].CumulativeBytes; }
EFoliageSceneStatus FRuntimeFoliageCatalogState::Find(FRuntimeFoliageKey Key, std::uint32_t Prefix, FRuntimeFoliageSceneLease& Out) const noexcept
{
	if (!Config.bEnabled) { return EFoliageSceneStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EFoliageSceneStatus::InvalidConfiguration; }
	for (std::uint32_t Index = 0; Index < Prefix; ++Index)
	{
		if (Entries[Index].View.Key == Key) { Out = Entries[Index].View.Lease; return EFoliageSceneStatus::Ready; }
	}
	return EFoliageSceneStatus::UnknownRevision;
}
EFoliageSceneStatus FRuntimeFoliageCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t Prefix, FRuntimeFoliageCatalogEntryView& Out) const noexcept
{
	if (!Config.bEnabled) { return EFoliageSceneStatus::NotPrepared; }
	if (Prefix > PublishedCount()) { return EFoliageSceneStatus::InvalidConfiguration; }
	if (Index >= Prefix) { return EFoliageSceneStatus::UnknownRevision; }
	Out = Entries[Index].View; return EFoliageSceneStatus::Ready;
}
EFoliageSceneStatus FRuntimeFoliageCatalogState::BeginPublish(const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& InState,
	const FRuntimeFoliageSceneLease& Scene, FRuntimeFoliagePublication& Out) noexcept
{
	if (Out.State) { return EFoliageSceneStatus::InvalidConfiguration; }
	if (!InState || !InState->Config.bEnabled) { return EFoliageSceneStatus::NotPrepared; }
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire)) { return EFoliageSceneStatus::Busy; }
	auto Reject = [&](EFoliageSceneStatus Status) { State->Writer.clear(std::memory_order_release); return Status; };
	const auto Published = State->Published.load(std::memory_order_acquire);
	if ((Published & ClosedBit) != 0) { return Reject(EFoliageSceneStatus::Closed); }
	if (!Scene) { return Reject(EFoliageSceneStatus::InvalidScene); }
	const auto Count = static_cast<std::uint32_t>(Published & CountMask);
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key != Scene.GetKey()) { continue; }
		const auto A = Entry.Lease.GetContext()->GetBytes(), B = Scene.GetContext()->GetBytes();
		if (!std::equal(A.begin(), A.end(), B.begin(), B.end())) { return Reject(EFoliageSceneStatus::IdentityConflict); }
		Out.State = std::move(State); Out.Key = Scene.GetKey(); Out.Index = Index; return EFoliageSceneStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions) { return Reject(EFoliageSceneStatus::Full); }
	const auto Used = Count == 0 ? 0 : State->Entries[Count - 1].CumulativeBytes;
	const auto Charge = Scene.GetRetainedBytes();
	if (Charge > State->Config.MaxRetainedBytes - Used) { return Reject(EFoliageSceneStatus::ByteCapacity); }
	const auto Context = Scene.GetContext();
	const auto Compatible = RuntimeFoliageCodecDetail::ValidateEnvelopeLimits(Context->GetBytes(), State->Config.SceneLimits);
	if (Compatible != EFoliageSceneStatus::Ready) { return Reject(Compatible); }
	if (Context->GetBytes().size() > State->Config.SceneLimits.MaxCanonicalBytes
		|| Scene.GetSnapshot()->GetStats().ReservedBytes > State->Config.SceneLimits.MaxSnapshotBytes
		|| Charge > State->Config.SceneLimits.MaxRetainedBytes) { return Reject(EFoliageSceneStatus::ByteCapacity); }
	auto& Entry = State->Entries[Count]; Entry.View = {Scene.GetKey(), Scene, Charge}; Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State); Out.Key = Scene.GetKey(); Out.Index = Count; Out.bNew = true;
	return EFoliageSceneStatus::Ready;
}
FRuntimeFoliagePublication::~FRuntimeFoliagePublication() noexcept { Abort(); }
void FRuntimeFoliagePublication::Abort() noexcept
{
	if (!State) { return; }
	if (bNew) { State->Entries[Index] = {}; }
	State->Writer.clear(std::memory_order_release); State.reset(); bNew = false;
}
EFoliageSceneStatus FRuntimeFoliagePublication::Commit(FRuntimeFoliageKey& Out) noexcept
{
	if (!State) { return EFoliageSceneStatus::NotPrepared; }
	bool Committed;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		Committed = State->Published.compare_exchange_strong(Expected, std::uint64_t(Index) + 1, std::memory_order_release, std::memory_order_relaxed);
	}
	else { Committed = !State->IsClosed(); }
	if (!Committed) { Abort(); return EFoliageSceneStatus::Closed; }
	Out = Key; bNew = false; State->Writer.clear(std::memory_order_release); State.reset(); return EFoliageSceneStatus::Ready;
}
FRuntimeFoliagePublisher::FRuntimeFoliagePublisher(RuntimeSupport::TShared<FRuntimeFoliageCatalogState> InState) noexcept : State(std::move(InState)) {}
FRuntimeFoliagePublisher::~FRuntimeFoliagePublisher() noexcept = default;
FRuntimeFoliagePublisher::FRuntimeFoliagePublisher(FRuntimeFoliagePublisher&&) noexcept = default;
FRuntimeFoliagePublisher& FRuntimeFoliagePublisher::operator=(FRuntimeFoliagePublisher&&) noexcept = default;
EFoliageSceneStatus FRuntimeFoliagePublisher::TryPublish(const FRuntimeFoliageSceneLease& Scene, FRuntimeFoliageKey& Out) const noexcept
{
	FRuntimeFoliagePublication Publication;
	const auto Status = FRuntimeFoliageCatalogState::BeginPublish(State, Scene, Publication);
	return Status == EFoliageSceneStatus::Ready ? Publication.Commit(Out) : Status;
}
}
