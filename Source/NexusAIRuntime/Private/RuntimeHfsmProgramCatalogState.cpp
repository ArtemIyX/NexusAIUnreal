#include "RuntimeHfsmProgramCatalogState.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
namespace RuntimeHfsmCatalogLimits
{
constexpr std::uint32_t MaxRevisions = 64, MaxStates = 64, MaxBindings = 64, MaxTasks = 64, MaxTransitions = 128, MaxGuards = 32;
constexpr std::size_t MaxPreparedBytes = 256 * 1024, MaxCanonicalBytes = 256 * 1024, MaxColdPeakBytes = 1024 * 1024;
} // namespace RuntimeHfsmCatalogLimits
EHfsmProgramPublicationStatus FRuntimeHfsmProgramCatalogState::Measure(const FRuntimeHfsmProgramCatalogConfig& InConfig,
																	   FRuntimeHfsmProgramCatalogCapacity& Out) noexcept
{
	if (!InConfig.bEnabled)
	{
		Out = {};
		return EHfsmProgramPublicationStatus::Ready;
	}
	const auto& Limits = InConfig.ProgramLimits;
	using namespace RuntimeHfsmCatalogLimits;
	const auto Maximum = static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (!InConfig.MaxRevisions || InConfig.MaxRevisions > MaxRevisions || !InConfig.MaxRetainedBytes || !Limits.MaxStates ||
		Limits.MaxStates > MaxStates || Limits.MaxBindings > MaxBindings || Limits.MaxTasks > MaxTasks ||
		Limits.MaxTransitions > MaxTransitions || Limits.MaxGuards > MaxGuards || !Limits.MaxPreparedBytes ||
		Limits.MaxPreparedBytes > MaxPreparedBytes || !Limits.MaxCanonicalBytes || Limits.MaxCanonicalBytes > MaxCanonicalBytes ||
		!Limits.MaxColdPeakBytes || Limits.MaxColdPeakBytes > MaxColdPeakBytes || !std::atomic_uint64_t::is_always_lock_free)
	{
		return EHfsmProgramPublicationStatus::InvalidConfiguration;
	}
	const auto Base = RuntimeSupport::SharedAllocationSize<FRuntimeHfsmProgramCatalogState>();
	const std::uint64_t Count = InConfig.MaxRevisions;
	if (Count > (Maximum - Base) / sizeof(FEntry))
	{
		return EHfsmProgramPublicationStatus::ByteCapacity;
	}
	const auto Metadata = Base + Count * sizeof(FEntry);
	if (InConfig.MaxRetainedBytes > Maximum - Metadata)
	{
		return EHfsmProgramPublicationStatus::ByteCapacity;
	}
	Out = {Metadata + InConfig.MaxRetainedBytes, 2};
	return EHfsmProgramPublicationStatus::Ready;
}
EHfsmProgramPublicationStatus FRuntimeHfsmProgramCatalogState::Prepare(
	const FRuntimeHfsmProgramCatalogConfig& InConfig, bool bBlackboardAvailable, bool bConditionsAvailable,
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique())
	{
		return EHfsmProgramPublicationStatus::Busy;
	}
	FRuntimeHfsmProgramCatalogCapacity Capacity;
	const auto Status = Measure(InConfig, Capacity);
	if (Status != EHfsmProgramPublicationStatus::Ready)
	{
		return Status;
	}
	if (!InConfig.bEnabled)
	{
		Out.reset();
		return EHfsmProgramPublicationStatus::Ready;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeHfsmProgramCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(InConfig.MaxRevisions))
	{
		return EHfsmProgramPublicationStatus::AllocationFailure;
	}
	Candidate->Config = InConfig;
	Candidate->bBoardGuards = bBlackboardAvailable;
	Candidate->bConditionGuards = bConditionsAvailable;
	Out = std::move(Candidate);
	return EHfsmProgramPublicationStatus::Ready;
}
FHfsmProgramPublisher FRuntimeHfsmProgramCatalogState::MakePublisher(
	const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>& State) noexcept
{
	return FHfsmProgramPublisher(State);
}
std::uint32_t FRuntimeHfsmProgramCatalogState::PublishedCount() const noexcept
{
	return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask);
}
bool FRuntimeHfsmProgramCatalogState::IsClosed() const noexcept
{
	return (Published.load(std::memory_order_acquire) & ClosedBit) != 0;
}
void FRuntimeHfsmProgramCatalogState::Close() noexcept
{
	Published.fetch_or(ClosedBit, std::memory_order_acq_rel);
}
std::uint64_t FRuntimeHfsmProgramCatalogState::RetainedBytes() const noexcept
{
	const auto Count = PublishedCount();
	return Count ? Entries[Count - 1].CumulativeBytes : 0;
}
EHfsmProgramPublicationStatus FRuntimeHfsmProgramCatalogState::Find(FRuntimeHfsmProgramKey Key, std::uint32_t Prefix,
																	FRuntimeHfsmProgramLease& Out) const noexcept
{
	if (!Config.bEnabled)
	{
		return EHfsmProgramPublicationStatus::NotPrepared;
	}
	if (Prefix > PublishedCount())
	{
		return EHfsmProgramPublicationStatus::InvalidConfiguration;
	}
	for (std::uint32_t Index = 0; Index < Prefix; ++Index)
	{
		if (Entries[Index].View.Key == Key)
		{
			Out = Entries[Index].View.Lease;
			return EHfsmProgramPublicationStatus::Ready;
		}
	}
	return EHfsmProgramPublicationStatus::UnknownRevision;
}
EHfsmProgramPublicationStatus FRuntimeHfsmProgramCatalogState::ReadEntry(std::uint32_t Index, std::uint32_t Prefix,
																		 FRuntimeHfsmProgramCatalogEntryView& Out) const noexcept
{
	if (!Config.bEnabled)
	{
		return EHfsmProgramPublicationStatus::NotPrepared;
	}
	if (Prefix > PublishedCount())
	{
		return EHfsmProgramPublicationStatus::InvalidConfiguration;
	}
	if (Index >= Prefix)
	{
		return EHfsmProgramPublicationStatus::UnknownRevision;
	}
	Out = Entries[Index].View;
	return EHfsmProgramPublicationStatus::Ready;
}
EHfsmProgramPublicationStatus FRuntimeHfsmProgramCatalogState::BeginPublish(
	const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>& InState, const FRuntimeHfsmProgramLease& Program,
	FRuntimeHfsmProgramPublication& Out) noexcept
{
	if (Out.State)
	{
		return EHfsmProgramPublicationStatus::InvalidConfiguration;
	}
	if (!InState || !InState->Config.bEnabled)
	{
		return EHfsmProgramPublicationStatus::NotPrepared;
	}
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire))
	{
		return EHfsmProgramPublicationStatus::Busy;
	}
	const auto Reject = [&](EHfsmProgramPublicationStatus Status)
	{
		State->Writer.clear(std::memory_order_release);
		return Status;
	};
	const auto Publication = State->Published.load(std::memory_order_acquire);
	if (Publication & ClosedBit)
	{
		return Reject(EHfsmProgramPublicationStatus::Closed);
	}
	if (!Program || !Program->GetKey().Id || !Program->GetKey().Revision)
	{
		return Reject(EHfsmProgramPublicationStatus::InvalidProgram);
	}
	const auto Count = static_cast<std::uint32_t>(Publication & CountMask);
	const auto Key = Program->GetKey();
	if ((!State->bBoardGuards && Program->GetStats().bUsesBoards) || (!State->bConditionGuards && Program->GetStats().Guards))
	{
		return Reject(EHfsmProgramPublicationStatus::InvalidProgram);
	}
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key != Key)
		{
			continue;
		}
		const auto A = Entry.Lease->GetCanonicalBytes(), B = Program->GetCanonicalBytes();
		if (!std::equal(A.begin(), A.end(), B.begin(), B.end()))
		{
			return Reject(EHfsmProgramPublicationStatus::IdentityConflict);
		}
		Out.State = std::move(State);
		Out.Key = Key;
		Out.Index = Index;
		return EHfsmProgramPublicationStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions)
	{
		return Reject(EHfsmProgramPublicationStatus::Full);
	}
	const auto Stats = Program->GetStats();
	const auto& Limits = State->Config.ProgramLimits;
	const auto Charge = Program->GetRetainedBytes();
	if (Stats.States > Limits.MaxStates || Stats.Bindings > Limits.MaxBindings || Stats.Tasks > Limits.MaxTasks ||
		Stats.Transitions > Limits.MaxTransitions || Stats.Guards > Limits.MaxGuards ||
		Program->GetCanonicalBytes().size() > Limits.MaxCanonicalBytes || Charge > Limits.MaxPreparedBytes)
	{
		return Reject(EHfsmProgramPublicationStatus::ByteCapacity);
	}
	FRuntimeHfsmProgramCapacity ReplayCapacity;
	const auto ReplayEnvelope = FRuntimeHfsmProgram::MeasureCanonical(Program->GetCanonicalBytes(), Limits, ReplayCapacity);
	if (ReplayEnvelope.Status != ERuntimeHfsmProgramStatus::Ready)
	{
		const bool bCapacity = ReplayEnvelope.Status == ERuntimeHfsmProgramStatus::CapacityExceeded ||
							   (ReplayEnvelope.Status == ERuntimeHfsmProgramStatus::HfsmFailure &&
								ReplayEnvelope.Hfsm.Error == HFSM::EHfsmValidationError::CapacityExceeded);
		return Reject(bCapacity ? EHfsmProgramPublicationStatus::ByteCapacity : EHfsmProgramPublicationStatus::InvalidProgram);
	}
	const auto Used = Count ? State->Entries[Count - 1].CumulativeBytes : 0;
	if (Charge > State->Config.MaxRetainedBytes - Used)
	{
		return Reject(EHfsmProgramPublicationStatus::ByteCapacity);
	}
	auto& Entry = State->Entries[Count];
	Entry.View = {Key, Program, Charge};
	Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State);
	Out.Key = Key;
	Out.Index = Count;
	Out.bNew = true;
	return EHfsmProgramPublicationStatus::Ready;
}
FRuntimeHfsmProgramPublication::~FRuntimeHfsmProgramPublication() noexcept
{
	Abort();
}
void FRuntimeHfsmProgramPublication::Abort() noexcept
{
	if (!State)
	{
		return;
	}
	if (bNew)
	{
		State->Entries[Index] = {};
	}
	State->Writer.clear(std::memory_order_release);
	State.reset();
	bNew = false;
}
EHfsmProgramPublicationStatus FRuntimeHfsmProgramPublication::Commit(FRuntimeHfsmProgramKey& Out) noexcept
{
	if (!State)
	{
		return EHfsmProgramPublicationStatus::NotPrepared;
	}
	bool Committed;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		Committed = State->Published.compare_exchange_strong(Expected, std::uint64_t(Index) + 1, std::memory_order_release,
															 std::memory_order_relaxed);
	}
	else
	{
		Committed = !State->IsClosed();
	}
	if (!Committed)
	{
		Abort();
		return EHfsmProgramPublicationStatus::Closed;
	}
	Out = Key;
	bNew = false;
	State->Writer.clear(std::memory_order_release);
	State.reset();
	return EHfsmProgramPublicationStatus::Ready;
}
FHfsmProgramPublisher::FHfsmProgramPublisher(RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> InState) noexcept
	: State(std::move(InState))
{
}
FHfsmProgramPublisher::~FHfsmProgramPublisher() noexcept = default;
FHfsmProgramPublisher::FHfsmProgramPublisher(FHfsmProgramPublisher&&) noexcept = default;
FHfsmProgramPublisher& FHfsmProgramPublisher::operator=(FHfsmProgramPublisher&&) noexcept = default;
EHfsmProgramPublicationStatus FHfsmProgramPublisher::TryPublish(const FRuntimeHfsmProgramLease& Program,
																FRuntimeHfsmProgramKey& Out) const noexcept
{
	FRuntimeHfsmProgramPublication Publication;
	const auto Status = FRuntimeHfsmProgramCatalogState::BeginPublish(State, Program, Publication);
	return Status == EHfsmProgramPublicationStatus::Ready ? Publication.Commit(Out) : Status;
}
} // namespace Nexus::AIRuntime
