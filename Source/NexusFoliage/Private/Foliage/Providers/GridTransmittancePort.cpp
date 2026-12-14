#include "Foliage/GridTransmittancePort.h"
#include "Foliage/FoliageSnapshot.h"
#include "Profiling/FoliageInsights.h"
#include "Providers/GridTransmittanceState.h"
#include <algorithm>
#include <utility>

namespace Nexus::Foliage
{
FGridTransmittancePort::FGridTransmittancePort() noexcept = default;
FGridTransmittancePort::~FGridTransmittancePort() = default;

EFoliageBuildStatus FGridTransmittancePort::Measure(const FGridTransmittanceConfig& Config, FGridTransmittanceCapacity& Out) noexcept
{
	return FGridTransmittanceState::Measure(Config, Out) ? EFoliageBuildStatus::Ready : EFoliageBuildStatus::Capacity;
}
EFoliageBuildStatus FGridTransmittancePort::Prepare(const FGridTransmittanceConfig& Config) noexcept
{
	if (State && State->Stats.Outstanding != 0)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	FGridTransmittanceCapacity Capacity;
	if (Measure(Config, Capacity) != EFoliageBuildStatus::Ready) { return EFoliageBuildStatus::Capacity; }
	RuntimeSupport::TUnique<FGridTransmittanceState> Next = RuntimeSupport::TryMakeUnique<FGridTransmittanceState>();
	if (!Next || !Next->Resize(Config))
	{
		return EFoliageBuildStatus::Capacity;
	}
	State = std::move(Next);
	return EFoliageBuildStatus::Ready;
}

EFoliageBuildStatus FGridTransmittancePort::Publish(const FFoliageSnapshotHandle& Snapshot) noexcept
{
	NEXUS_FOLIAGE_SCOPE(NexusFoliage_SnapshotPublication);
	if (!State || !Snapshot || (State->Current && Snapshot->GetRevision() <= State->Current->GetRevision()))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	std::size_t Revisions = 0;
	if (!State->CanRetain(*Snapshot, Revisions))
	{
		return EFoliageBuildStatus::Capacity;
	}
	State->Current = Snapshot;
	State->Stats.PeakRetainedRevisions = std::max(State->Stats.PeakRetainedRevisions, Revisions);
	return EFoliageBuildStatus::Ready;
}

FGridTransmittanceStats FGridTransmittancePort::GetStats() const noexcept
{
	return State ? State->Stats : FGridTransmittanceStats{};
}

ETransmittanceSubmitStatus FGridTransmittancePort::Submit(
	const FFoliageSequence Ticket, const std::span<const FTransmittanceQuery> Queries) noexcept
{
	if (!State)
	{
		return ETransmittanceSubmitStatus::Unavailable;
	}
	if (Ticket == 0 || Queries.empty() || State->Find(Ticket) != State->Batches.size())
	{
		return ETransmittanceSubmitStatus::InvalidInput;
	}
	const std::size_t Slot = State->Find(0);
	if (Slot == State->Batches.size() || Queries.size() > State->Config.MaxQueriesPerBatch)
	{
		FGridTransmittanceState::SaturatingAdd(State->Stats.RejectedSubmissions, 1);
		return ETransmittanceSubmitStatus::Capacity;
	}
	if (!State->AreQueriesValid(Queries))
	{
		return ETransmittanceSubmitStatus::InvalidInput;
	}
	if (!State->Current || Queries.front().Revision != State->Current->GetRevision())
	{
		FGridTransmittanceState::SaturatingAdd(State->Stats.RejectedSubmissions, 1);
		return ETransmittanceSubmitStatus::Unavailable;
	}
	State->Batches[Slot] = {Ticket, Queries.size(), State->Current};
	++State->Stats.Outstanding;
	State->Execute(Slot, Queries);
	return ETransmittanceSubmitStatus::Accepted;
}

FTransmittancePoll FGridTransmittancePort::Poll(
	const FFoliageSequence Ticket, const std::span<FTransmittanceResult> Results) noexcept
{
	if (!State || Ticket == 0)
	{
		return {};
	}
	const std::size_t Slot = State->Find(Ticket);
	if (Slot == State->Batches.size())
	{
		return {};
	}
	FGridTransmittanceBatch& Batch = State->Batches[Slot];
	if (!Batch.bIsCancelling && Results.size() < Batch.Count)
	{
		return {};
	}
	FTransmittancePoll Outcome{ETransmittancePollStatus::Cancelled, 0};
	if (!Batch.bIsCancelling)
	{
		std::copy_n(State->Results.data() + Slot * State->Config.MaxQueriesPerBatch, Batch.Count, Results.begin());
		Outcome = {ETransmittancePollStatus::Complete, Batch.Count};
	}
	else
	{
		FGridTransmittanceState::SaturatingAdd(State->Stats.Cancelled, Batch.Count);
	}
	Batch = {};
	--State->Stats.Outstanding;
	return Outcome;
}

void FGridTransmittancePort::RequestCancel(const FFoliageSequence Ticket) noexcept
{
	if (State && Ticket != 0)
	{
		const std::size_t Slot = State->Find(Ticket);
		if (Slot != State->Batches.size())
		{
			State->Batches[Slot].bIsCancelling = true;
		}
	}
}
}
