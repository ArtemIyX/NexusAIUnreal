#include "RuntimeUtilityCatalogState.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
FUtilityRevisionPublisher::FUtilityRevisionPublisher(RuntimeSupport::TShared<FUtilityCatalogState> InState) noexcept
	: State(std::move(InState))
{
}

FUtilityRevisionPublisher::~FUtilityRevisionPublisher() noexcept = default;
FUtilityRevisionPublisher::FUtilityRevisionPublisher(FUtilityRevisionPublisher&&) noexcept = default;
FUtilityRevisionPublisher& FUtilityRevisionPublisher::operator=(FUtilityRevisionPublisher&&) noexcept = default;

EUtilityPublicationStatus FUtilityRevisionPublisher::TryPublish(
	const Utility::FUtilityRuntimeProfileLease& Profile, FUtilityRevisionKey& OutKey) const noexcept
{
	FUtilityCatalogTransaction Transaction;
	const EUtilityPublicationStatus Status = FUtilityCatalogState::BeginPublish(State, Profile, Transaction);
	if (Status != EUtilityPublicationStatus::Ready)
	{
		return Status;
	}
	const FUtilityRevisionKey Key = Transaction.Key();
	const EUtilityPublicationStatus Committed = Transaction.Commit();
	if (Committed == EUtilityPublicationStatus::Ready)
	{
		OutKey = Key;
	}
	return Committed;
}

EUtilityPublicationStatus FUtilityCatalogState::Measure(
	const FUtilityCatalogConfig& InConfig, std::uint64_t& OutReserved) noexcept
{
	if (InConfig.MaxRevisions == 0 || InConfig.MaxRetainedProfileBytes == 0
		|| InConfig.MaxRevisions > RuntimeSupport::FBuffer<FEntry>::max_size())
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	const std::uint64_t FixedBytes = RuntimeSupport::SharedAllocationSize<FUtilityCatalogState>();
	const std::uint64_t Count = InConfig.MaxRevisions;
	if (Count > (std::numeric_limits<std::uint64_t>::max() - FixedBytes) / sizeof(FEntry))
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	const std::uint64_t MetadataBytes = FixedBytes + Count * sizeof(FEntry);
	if (InConfig.MaxRetainedProfileBytes > std::numeric_limits<std::uint64_t>::max() - MetadataBytes)
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	OutReserved = MetadataBytes + InConfig.MaxRetainedProfileBytes;
	return EUtilityPublicationStatus::Ready;
}

EUtilityPublicationStatus FUtilityCatalogState::Prepare(
	const FUtilityCatalogConfig& InConfig, RuntimeSupport::TShared<FUtilityCatalogState>& OutState) noexcept
{
	std::uint64_t ReservedBytes = 0;
	const EUtilityPublicationStatus Measured = Measure(InConfig, ReservedBytes);
	if (Measured != EUtilityPublicationStatus::Ready)
	{
		return Measured;
	}
	RuntimeSupport::TShared<FUtilityCatalogState> Candidate = RuntimeSupport::TryMakeShared<FUtilityCatalogState>();
	if (!Candidate || !Candidate->Entries.TryResize(InConfig.MaxRevisions))
	{
		return EUtilityPublicationStatus::AllocationFailure;
	}
	Candidate->Config = InConfig;
	Candidate->bIsPrepared = true;
	OutState = std::move(Candidate);
	return EUtilityPublicationStatus::Ready;
}

FUtilityRevisionPublisher FUtilityCatalogState::MakePublisher(
	const RuntimeSupport::TShared<FUtilityCatalogState>& State) noexcept
{
	return FUtilityRevisionPublisher(State);
}

EUtilityPublicationStatus FUtilityCatalogState::BeginPublish(
	const RuntimeSupport::TShared<FUtilityCatalogState>& State,
	const Utility::FUtilityRuntimeProfileLease& Profile, FUtilityCatalogTransaction& OutTransaction) noexcept
{
	if (OutTransaction.State)
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	if (!State || !State->bIsPrepared)
	{
		return EUtilityPublicationStatus::NotPrepared;
	}
	if (State->IsClosed())
	{
		return EUtilityPublicationStatus::Closed;
	}
	if (State->Writer.test_and_set(std::memory_order_acquire))
	{
		return EUtilityPublicationStatus::Busy;
	}
	FUtilityCatalogTransaction Pending;
	Pending.State = State;
	const std::uint64_t Published = State->Published.load(std::memory_order_acquire);
	if ((Published & ClosedBit) != 0)
	{
		return EUtilityPublicationStatus::Closed;
	}
	if (!Profile)
	{
		return EUtilityPublicationStatus::InvalidProfile;
	}
	const Utility::FUtilityCookedProfile& Cooked = Profile->GetCooked();
	const FUtilityRevisionKey Key{Cooked.GetSettings().Id, Cooked.GetRevision()};
	if (Key.Profile == 0 || Key.Revision == 0 || Cooked.GetBytes().empty())
	{
		return EUtilityPublicationStatus::InvalidProfile;
	}
	const std::uint32_t Count = static_cast<std::uint32_t>(Published);
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const FEntry& Existing = State->Entries[Index];
		if (Existing.View.Key == Key)
		{
			if (!std::ranges::equal(Existing.View.Profile->GetCooked().GetBytes(), Cooked.GetBytes()))
			{
				return EUtilityPublicationStatus::IdentityConflict;
			}
			Pending.Canonical = Existing.View.Profile;
			Pending.RevisionKey = Key;
			Pending.Index = Index;
			OutTransaction = std::move(Pending);
			return EUtilityPublicationStatus::Ready;
		}
	}
	if (Count == State->Config.MaxRevisions)
	{
		return EUtilityPublicationStatus::Full;
	}
	const std::uint64_t Retained = Profile->GetRetainedStorageBytes();
	const std::uint64_t PreviousBytes = Count == 0 ? 0 : State->Entries[Count - 1].CumulativeBytes;
	if (Retained > State->Config.MaxRetainedProfileBytes - PreviousBytes)
	{
		return EUtilityPublicationStatus::ByteCapacity;
	}
	Pending.Index = Count;
	Pending.bNewEntry = true;
	Pending.Canonical = Profile;
	Pending.RevisionKey = Key;
	State->Entries[Count] = {{Key, Profile, Retained}, PreviousBytes + Retained};
	OutTransaction = std::move(Pending);
	return EUtilityPublicationStatus::Ready;
}

std::uint32_t FUtilityCatalogState::PublishedCount() const noexcept
{
	return static_cast<std::uint32_t>(Published.load(std::memory_order_acquire) & CountMask);
}

bool FUtilityCatalogState::IsClosed() const noexcept
{
	return (Published.load(std::memory_order_acquire) & ClosedBit) != 0;
}

void FUtilityCatalogState::Close() noexcept
{
	Published.fetch_or(ClosedBit, std::memory_order_acq_rel);
}

std::uint64_t FUtilityCatalogState::RetainedBytes() const noexcept
{
	const std::uint32_t Count = PublishedCount();
	return Count == 0 ? 0 : Entries[Count - 1].CumulativeBytes;
}

EUtilityPublicationStatus FUtilityCatalogState::ReadEntry(
	std::uint32_t Index, std::uint32_t VisiblePrefix, FUtilityCatalogEntryView& OutEntry) const noexcept
{
	if (VisiblePrefix > PublishedCount())
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	if (Index >= VisiblePrefix)
	{
		return EUtilityPublicationStatus::UnknownRevision;
	}
	OutEntry = Entries[Index].View;
	return EUtilityPublicationStatus::Ready;
}

EUtilityPublicationStatus FUtilityCatalogState::Find(FUtilityRevisionKey Key,
	std::span<const std::byte> ExpectedCanonicalBytes, std::uint32_t VisiblePrefix,
	Utility::FUtilityRuntimeProfileLease& OutProfile) const noexcept
{
	if (VisiblePrefix > PublishedCount())
	{
		return EUtilityPublicationStatus::InvalidConfiguration;
	}
	for (std::uint32_t Index = 0; Index < VisiblePrefix; ++Index)
	{
		const FUtilityCatalogEntryView& Entry = Entries[Index].View;
		if (Entry.Key == Key)
		{
			if (!std::ranges::equal(Entry.Profile->GetCooked().GetBytes(), ExpectedCanonicalBytes))
			{
				return EUtilityPublicationStatus::IdentityConflict;
			}
			OutProfile = Entry.Profile;
			return EUtilityPublicationStatus::Ready;
		}
	}
	return EUtilityPublicationStatus::UnknownRevision;
}

FUtilityCatalogTransaction::~FUtilityCatalogTransaction() noexcept
{
	Cancel();
}

FUtilityCatalogTransaction::FUtilityCatalogTransaction(FUtilityCatalogTransaction&& Other) noexcept
{
	Swap(Other);
}

FUtilityCatalogTransaction& FUtilityCatalogTransaction::operator=(FUtilityCatalogTransaction&& Other) noexcept
{
	FUtilityCatalogTransaction Pending(std::move(Other));
	Swap(Pending);
	return *this;
}

void FUtilityCatalogTransaction::Swap(FUtilityCatalogTransaction& Other) noexcept
{
	State.swap(Other.State);
	Canonical.swap(Other.Canonical);
	std::swap(RevisionKey, Other.RevisionKey);
	std::swap(Index, Other.Index);
	std::swap(bNewEntry, Other.bNewEntry);
}

void FUtilityCatalogTransaction::Cancel() noexcept
{
	if (State)
	{
		if (bNewEntry)
		{
			State->Entries[Index] = {};
		}
		State->Writer.clear(std::memory_order_release);
		State.reset();
	}
	Canonical.reset();
	RevisionKey = {};
	Index = 0;
	bNewEntry = false;
}

EUtilityPublicationStatus FUtilityCatalogTransaction::Commit() noexcept
{
	if (!State)
	{
		return EUtilityPublicationStatus::NotPrepared;
	}
	std::uint64_t Expected = State->Published.load(std::memory_order_acquire);
	EUtilityPublicationStatus Status = EUtilityPublicationStatus::Closed;
	if ((Expected & FUtilityCatalogState::ClosedBit) == 0)
	{
		const std::uint64_t Desired = Expected + (bNewEntry ? 1 : 0);
		if (State->Published.compare_exchange_strong(Expected, Desired,
			std::memory_order_release, std::memory_order_relaxed))
		{
			bNewEntry = false;
			Status = EUtilityPublicationStatus::Ready;
		}
	}
	Cancel();
	return Status;
}
}
