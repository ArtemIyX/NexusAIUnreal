#pragma once

#include "Foliage/TransmittancePort.h"
#include <algorithm>
#include <array>

namespace Nexus::Foliage::Tests
{
class FScriptedTransmittancePort final : public ITransmittancePort
{
public:
	double NextTransmittance = 0.5;
	ETransmittanceStatus NextStatus = ETransmittanceStatus::Exact;
	ETransmittanceSubmitStatus NextSubmission = ETransmittanceSubmitStatus::Accepted;
	std::size_t NextDelay = 0;
	std::size_t CancelDelay = 0;
	std::size_t Cancels = 0;
	bool bIsDuplicate = false;
	bool bHasWrongRevision = false;
	bool bIsUnderwritten = false;
	bool bIsOverstated = false;
	bool bHasUnknownPoll = false;

	[[nodiscard]] ETransmittanceSubmitStatus Submit(
		const FFoliageSequence Ticket, const std::span<const FTransmittanceQuery> Queries) noexcept override
	{
		if (NextSubmission != ETransmittanceSubmitStatus::Accepted)
		{
			return NextSubmission;
		}
		if (Active != 0 || Queries.size() > Saved.size() || Queries.empty() || Ticket == 0)
		{
			return ETransmittanceSubmitStatus::Capacity;
		}
		Active = Ticket;
		Count = Queries.size();
		Delay = NextDelay;
		bIsCancelling = false;
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			const FTransmittanceQuery& Q = Queries[Count - Index - 1];
			Saved[Index] = {Q.Sequence, Q.Revision + static_cast<unsigned>(bHasWrongRevision), NextStatus, NextTransmittance};
		}
		if (bIsDuplicate && Count > 1)
		{
			Saved[1] = Saved[0];
		}
		return ETransmittanceSubmitStatus::Accepted;
	}

	[[nodiscard]] FTransmittancePoll Poll(
		const FFoliageSequence Ticket, const std::span<FTransmittanceResult> Results) noexcept override
	{
		if (Active != Ticket || Active == 0 || Results.size() < Count)
		{
			return {};
		}
		if (bHasUnknownPoll)
		{
			bHasUnknownPoll = false;
			return {static_cast<ETransmittancePollStatus>(255), 0};
		}
		if (Delay > 0)
		{
			--Delay;
			return {};
		}
		Active = 0;
		// Report a completion that raced cancellation. Composition still discards its values.
		std::copy_n(Saved.begin(), Count - static_cast<std::size_t>(bIsUnderwritten), Results.begin());
		return {ETransmittancePollStatus::Complete, Count + static_cast<std::size_t>(bIsOverstated)};
	}

	void RequestCancel(const FFoliageSequence Ticket) noexcept override
	{
		if (Active == Ticket && Active != 0 && !bIsCancelling)
		{
			bIsCancelling = true;
			Delay = CancelDelay;
			++Cancels;
		}
	}

private:
	std::array<FTransmittanceResult, 4> Saved{};
	FFoliageSequence Active = 0;
	std::size_t Count = 0;
	std::size_t Delay = 0;
	bool bIsCancelling = false;
};
}
