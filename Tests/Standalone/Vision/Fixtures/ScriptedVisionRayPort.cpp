#include "ScriptedVisionRayPort.h"

#include "VisionScene.h"

#include <algorithm>

namespace Nexus::Vision::Tests
{
bool FScriptedVisionRayPort::Prepare(const std::size_t Tickets, const std::size_t RaysPerBatch)
{
	if (Tickets == 0 || RaysPerBatch == 0 || Tickets > Results.max_size() / RaysPerBatch)
	{
		return false;
	}
	Batches.resize(Tickets);
	Results.resize(Tickets * RaysPerBatch);
	LastRequests.resize(RaysPerBatch);
	return true;
}

std::size_t FScriptedVisionRayPort::Find(const FVisionSequence Ticket) const noexcept
{
	for (std::size_t Index = 0; Index < Batches.size(); ++Index)
	{
		if (Batches[Index].Ticket == Ticket)
		{
			return Index;
		}
	}
	return Batches.size();
}

EVisionSubmitStatus FScriptedVisionRayPort::Submit(
	const FVisionSequence Ticket, const std::span<const FVisionRayRequest> Requests) noexcept
{
	if (SubmitStatus != EVisionSubmitStatus::Accepted)
	{
		return SubmitStatus;
	}
	const std::size_t Index = Find(0);
	if (Index == Batches.size())
	{
		return EVisionSubmitStatus::Backpressure;
	}
	if (Ticket == 0 || Find(Ticket) != Batches.size() || Requests.empty() || Requests.size() > LastRequests.size())
	{
		return EVisionSubmitStatus::Unavailable;
	}
	Batches[Index] = {
		Ticket, Requests.size(), CurrentRule.DelayPolls, CurrentRule.CancelPolls, false, CurrentRule.bHasInvalidPoll};
	Script(Index, Requests);
	LastCount = Requests.size();
	std::copy(Requests.begin(), Requests.end(), LastRequests.begin());
	return EVisionSubmitStatus::Accepted;
}

void FScriptedVisionRayPort::Script(const std::size_t Index, const std::span<const FVisionRayRequest> Requests) noexcept
{
	std::span<FVisionRayResult> BatchResults(Results.data() + Index * LastRequests.size(), Requests.size());
	for (std::size_t Offset = 0; Offset < Requests.size(); ++Offset)
	{
		const FVisionRayRequest& Ray = Requests[Offset];
		const EVisionRayOutcome Outcome =
			CurrentRule.bUsesScene ? FVisionScene::Trace(Ray, Scene) : CurrentRule.Outcome;
		BatchResults[Offset] = {Ray.Sequence, Outcome};
	}
	if (CurrentRule.bDuplicatesFirst && BatchResults.size() > 1)
	{
		BatchResults[1] = BatchResults[0];
	}
	if (CurrentRule.bOmitsTail)
	{
		--Batches[Index].Count;
	}
	if (CurrentRule.bIsReversed)
	{
		std::reverse(BatchResults.begin(), BatchResults.begin() + Batches[Index].Count);
	}
}

FVisionPoll FScriptedVisionRayPort::Poll(
	const FVisionSequence Ticket, const std::span<FVisionRayResult> Destination) noexcept
{
	const std::size_t Index = Find(Ticket);
	if (Index == Batches.size())
	{
		return {EVisionPollStatus::Cancelled, 0};
	}
	FScriptedRayBatch& Batch = Batches[Index];
	if (Batch.bHasInvalidPoll)
	{
		Batch.bHasInvalidPoll = false;
		return {static_cast<EVisionPollStatus>(255), 0};
	}
	std::size_t& Pending = Batch.bIsCancelling ? Batch.CancelPolls : Batch.DelayPolls;
	if (Pending != 0)
	{
		--Pending;
		return {};
	}
	const std::size_t Count = Batch.Count;
	const bool bIsCancelling = Batch.bIsCancelling;
	Batch = {};
	if (bIsCancelling || Count > Destination.size())
	{
		return {EVisionPollStatus::Cancelled, 0};
	}
	std::copy_n(Results.data() + Index * LastRequests.size(), Count, Destination.begin());
	return {EVisionPollStatus::Complete, Count};
}

void FScriptedVisionRayPort::RequestCancel(const FVisionSequence Ticket) noexcept
{
	const std::size_t Index = Find(Ticket);
	if (Index != Batches.size() && !Batches[Index].bIsCancelling)
	{
		Batches[Index].bIsCancelling = true;
		++CancelCalls;
	}
}

std::span<const FVisionRayRequest> FScriptedVisionRayPort::GetLastRequests() const noexcept
{
	return {LastRequests.data(), LastCount};
}
}
