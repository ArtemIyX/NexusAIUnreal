#include "RuntimePlanningProgramCatalogState.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
namespace RuntimePlanningCatalogLimits
{
constexpr std::uint32_t MaxRevisions = 64;
constexpr std::uint32_t MaxGoapActions = 64, MaxHtnPrimitives = 64, MaxHtnCompounds = 64;
constexpr std::uint32_t MaxHtnMethods = 128, MaxHtnSubtasks = 256, MaxFactBindings = 64;
constexpr std::size_t MaxPreparedBytes = 256 * 1024, MaxCanonicalBytes = 256 * 1024, MaxColdPeakBytes = 1024 * 1024;
bool ValidProgramLimits(const FRuntimePlanningProgramLimits& Limits) noexcept
{
	return Limits.MaxGoapActions <= MaxGoapActions && Limits.MaxHtnPrimitives <= MaxHtnPrimitives &&
		   Limits.MaxHtnCompounds <= MaxHtnCompounds && Limits.MaxHtnMethods <= MaxHtnMethods && Limits.MaxHtnSubtasks <= MaxHtnSubtasks &&
		   Limits.MaxFactBindings <= MaxFactBindings && Limits.MaxPreparedBytes && Limits.MaxPreparedBytes <= MaxPreparedBytes &&
		   Limits.MaxCanonicalBytes && Limits.MaxCanonicalBytes <= MaxCanonicalBytes && Limits.MaxColdPeakBytes &&
		   Limits.MaxColdPeakBytes <= MaxColdPeakBytes;
}
} // namespace RuntimePlanningCatalogLimits
EPlanningProgramPublicationStatus FRuntimePlanningProgramCatalogState::Measure(const FRuntimePlanningProgramCatalogConfig& InConfig,
																			   FRuntimePlanningProgramCatalogCapacity& Out) noexcept
{
	if (!InConfig.bEnabled)
	{
		Out = {};
		return EPlanningProgramPublicationStatus::Ready;
	}
	if (!InConfig.MaxRevisions || InConfig.MaxRevisions > RuntimePlanningCatalogLimits::MaxRevisions || !InConfig.MaxRetainedBytes ||
		!RuntimePlanningCatalogLimits::ValidProgramLimits(InConfig.ProgramLimits) || !std::atomic_uint64_t::is_always_lock_free)
	{
		return EPlanningProgramPublicationStatus::InvalidConfiguration;
	}
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	const auto Base = RuntimeSupport::SharedAllocationSize<FRuntimePlanningProgramCatalogState>();
	if (InConfig.MaxRevisions > (Maximum - Base) / sizeof(FEntry))
	{
		return EPlanningProgramPublicationStatus::ByteCapacity;
	}
	const auto Metadata = Base + InConfig.MaxRevisions * sizeof(FEntry);
	if (InConfig.MaxRetainedBytes > Maximum - Metadata)
	{
		return EPlanningProgramPublicationStatus::ByteCapacity;
	}
	Out = {Metadata + InConfig.MaxRetainedBytes, 2};
	return EPlanningProgramPublicationStatus::Ready;
}
EPlanningProgramPublicationStatus FRuntimePlanningProgramCatalogState::Prepare(
	const FRuntimePlanningProgramCatalogConfig& InConfig, bool bBlackboardAvailable, bool bConditionsAvailable,
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>& Out) noexcept
{
	if (Out && !Out.IsUnique())
	{
		return EPlanningProgramPublicationStatus::Busy;
	}
	FRuntimePlanningProgramCatalogCapacity Capacity;
	const auto Status = Measure(InConfig, Capacity);
	if (Status != EPlanningProgramPublicationStatus::Ready)
	{
		return Status;
	}
	if (!InConfig.bEnabled)
	{
		Out.reset();
		return EPlanningProgramPublicationStatus::Ready;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimePlanningProgramCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(InConfig.MaxRevisions))
	{
		return EPlanningProgramPublicationStatus::AllocationFailure;
	}
	Candidate->Config = InConfig;
	Candidate->bBoardFacts = bBlackboardAvailable;
	Candidate->bConditionFacts = bConditionsAvailable;
	Out = std::move(Candidate);
	return EPlanningProgramPublicationStatus::Ready;
}
FPlanningProgramPublisher FRuntimePlanningProgramCatalogState::MakePublisher(
	const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>& State) noexcept
{
	return FPlanningProgramPublisher(State);
}
std::uint32_t FRuntimePlanningProgramCatalogState::PublishedCount() const noexcept
{
	return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask);
}
bool FRuntimePlanningProgramCatalogState::IsClosed() const noexcept
{
	return (Published.load(std::memory_order_acquire) & ClosedBit) != 0;
}
void FRuntimePlanningProgramCatalogState::Close() noexcept
{
	Published.fetch_or(ClosedBit, std::memory_order_acq_rel);
}
std::uint64_t FRuntimePlanningProgramCatalogState::RetainedBytes() const noexcept
{
	const auto Count = PublishedCount();
	return Count ? Entries[Count - 1].CumulativeBytes : 0;
}
EPlanningProgramPublicationStatus FRuntimePlanningProgramCatalogState::Find(FRuntimePlanningProgramKey Key, std::uint32_t Prefix,
																			FRuntimePlanningProgramLease& Out) const noexcept
{
	if (!Config.bEnabled)
	{
		return EPlanningProgramPublicationStatus::NotPrepared;
	}
	if (Prefix > PublishedCount())
	{
		return EPlanningProgramPublicationStatus::InvalidConfiguration;
	}
	for (std::uint32_t Index = 0; Index < Prefix; ++Index)
	{
		if (Entries[Index].View.Key == Key)
		{
			Out = Entries[Index].View.Lease;
			return EPlanningProgramPublicationStatus::Ready;
		}
	}
	return EPlanningProgramPublicationStatus::UnknownRevision;
}
EPlanningProgramPublicationStatus FRuntimePlanningProgramCatalogState::ReadEntry(
	std::uint32_t Index, std::uint32_t Prefix, FRuntimePlanningProgramCatalogEntryView& Out) const noexcept
{
	if (!Config.bEnabled)
	{
		return EPlanningProgramPublicationStatus::NotPrepared;
	}
	if (Prefix > PublishedCount())
	{
		return EPlanningProgramPublicationStatus::InvalidConfiguration;
	}
	if (Index >= Prefix)
	{
		return EPlanningProgramPublicationStatus::UnknownRevision;
	}
	Out = Entries[Index].View;
	return EPlanningProgramPublicationStatus::Ready;
}
EPlanningProgramPublicationStatus FRuntimePlanningProgramCatalogState::BeginPublish(
	const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>& InState, const FRuntimePlanningProgramLease& Program,
	FRuntimePlanningProgramPublication& Out) noexcept
{
	if (Out.State)
	{
		return EPlanningProgramPublicationStatus::InvalidConfiguration;
	}
	if (!InState || !InState->Config.bEnabled)
	{
		return EPlanningProgramPublicationStatus::NotPrepared;
	}
	auto State = InState;
	if (State->Writer.test_and_set(std::memory_order_acquire))
	{
		return EPlanningProgramPublicationStatus::Busy;
	}
	const auto Reject = [&](EPlanningProgramPublicationStatus Status)
	{
		State->Writer.clear(std::memory_order_release);
		return Status;
	};
	const auto Publication = State->Published.load(std::memory_order_acquire);
	if (Publication & ClosedBit)
	{
		return Reject(EPlanningProgramPublicationStatus::Closed);
	}
	if (!Program || !Program->GetKey().Id || !Program->GetKey().Revision)
	{
		return Reject(EPlanningProgramPublicationStatus::InvalidProgram);
	}
	if (Program->GetStats().bUsesBoards && (!State->bBoardFacts || !State->bConditionFacts))
	{
		return Reject(EPlanningProgramPublicationStatus::InvalidProgram);
	}
	FRuntimePlanningProgramCapacity Envelope;
	const auto Measured = FRuntimePlanningProgram::MeasureCanonical(Program->GetCanonicalBytes(), State->Config.ProgramLimits, Envelope);
	if (Measured.Status != EPlanningProgramStatus::Ready)
	{
		return Reject(Measured.Status == EPlanningProgramStatus::CapacityExceeded ? EPlanningProgramPublicationStatus::ByteCapacity
																				  : EPlanningProgramPublicationStatus::InvalidProgram);
	}
	if (Program->GetRetainedBytes() > Envelope.ReservedBytes || Program->GetRetainedBytes() > State->Config.ProgramLimits.MaxPreparedBytes)
	{
		return Reject(EPlanningProgramPublicationStatus::ByteCapacity);
	}
	const auto Count = static_cast<std::uint32_t>(Publication & CountMask);
	const auto Key = Program->GetKey();
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto& Entry = State->Entries[Index].View;
		if (Entry.Key != Key)
		{
			continue;
		}
		const auto Existing = Entry.Lease->GetCanonicalBytes(), Incoming = Program->GetCanonicalBytes();
		if (!std::equal(Existing.begin(), Existing.end(), Incoming.begin(), Incoming.end()))
		{
			return Reject(EPlanningProgramPublicationStatus::IdentityConflict);
		}
		Out.State = std::move(State);
		Out.Key = Key;
		Out.Index = Index;
		return EPlanningProgramPublicationStatus::Ready;
	}
	if (Count == State->Config.MaxRevisions)
	{
		return Reject(EPlanningProgramPublicationStatus::Full);
	}
	const auto Used = Count ? State->Entries[Count - 1].CumulativeBytes : 0;
	// Canonical replay must pay the same quota even when an optional accelerator was unavailable live.
	const auto Charge = Envelope.ReservedBytes;
	if (Charge > State->Config.MaxRetainedBytes - Used)
	{
		return Reject(EPlanningProgramPublicationStatus::ByteCapacity);
	}
	auto& Entry = State->Entries[Count];
	Entry.View = {Key, Program, Charge};
	Entry.CumulativeBytes = Used + Charge;
	Out.State = std::move(State);
	Out.Key = Key;
	Out.Index = Count;
	Out.bNew = true;
	return EPlanningProgramPublicationStatus::Ready;
}
FRuntimePlanningProgramPublication::~FRuntimePlanningProgramPublication() noexcept
{
	Abort();
}
void FRuntimePlanningProgramPublication::Abort() noexcept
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
EPlanningProgramPublicationStatus FRuntimePlanningProgramPublication::Commit(FRuntimePlanningProgramKey& Out) noexcept
{
	if (!State)
	{
		return EPlanningProgramPublicationStatus::NotPrepared;
	}
	bool bCommitted;
	if (bNew)
	{
		std::uint64_t Expected = Index;
		bCommitted = State->Published.compare_exchange_strong(Expected, std::uint64_t(Index) + 1, std::memory_order_release,
															  std::memory_order_relaxed);
	}
	else
	{
		bCommitted = !State->IsClosed();
	}
	if (!bCommitted)
	{
		Abort();
		return EPlanningProgramPublicationStatus::Closed;
	}
	Out = Key;
	bNew = false;
	State->Writer.clear(std::memory_order_release);
	State.reset();
	return EPlanningProgramPublicationStatus::Ready;
}
EPlanningProgramPublicationStatus FPlanningProgramPublisher::TryPublish(const FRuntimePlanningProgramLease& Program,
																		FRuntimePlanningProgramKey& Out) noexcept
{
	FRuntimePlanningProgramPublication Publication;
	const auto Status = FRuntimePlanningProgramCatalogState::BeginPublish(State, Program, Publication);
	return Status == EPlanningProgramPublicationStatus::Ready ? Publication.Commit(Out) : Status;
}
} // namespace Nexus::AIRuntime
