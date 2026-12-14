#pragma once

#include "Foliage/Data/Enums/TransmittanceSubmitStatus.h"
#include "Foliage/Data/Structs/TransmittancePoll.h"
#include "Foliage/Data/Structs/TransmittanceQuery.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include <span>

namespace Nexus::Foliage
{
class ITransmittancePort
{
public:
	virtual ~ITransmittancePort() = default;

	// One owner drives this port. Backends may use workers. Accept only a bounded nonempty
	// batch with unique sequences and one revision. Accepted work copies any needed query
	// values and holds its snapshot before returning. Rejected work owns no ticket.
	[[nodiscard]] virtual ETransmittanceSubmitStatus Submit(
		FFoliageSequence Ticket, std::span<const FTransmittanceQuery> Queries) noexcept = 0;

	// Write to the destination only during this call. Pending and Cancelled write nothing.
	// Complete emits up to one result per sequence in any order. If the destination cannot
	// fit complete results, return Pending. Only terminal polls release the ticket and lease.
	[[nodiscard]] virtual FTransmittancePoll Poll(
		FFoliageSequence Ticket, std::span<FTransmittanceResult> Results) noexcept = 0;

	// Idempotent. Owners poll accepted tickets to terminal acknowledgement on shutdown.
	virtual void RequestCancel(FFoliageSequence Ticket) noexcept = 0;
};
}
