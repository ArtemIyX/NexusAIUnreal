#pragma once

#include "Spatial/SpatialPoll.h"
#include "Spatial/SpatialRayBatch.h"
#include "Spatial/SpatialRayHit.h"
#include "Spatial/SpatialTicket.h"

namespace Nexus::Spatial
{
// Calls are serialized by the host on the provider's owning thread. Completion work may run elsewhere,
// but the provider must retain and synchronize its portable results before poll.
class IPhysicsQuery
{
public:
	virtual ~IPhysicsQuery() = default;

	// Only Pending publishes a ticket. Copy requests and retain any provider-owned resources before returning Pending.
	// An empty batch returns Empty. Rejections leave Out unchanged.
	[[nodiscard]] virtual ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept = 0;

	// Ready writes one hit or miss per submitted ray in submission order, then drains the ticket.
	// Cancelled, StaleRevision and Failed drain a valid ticket without touching results.
	// Pending and Capacity leave results and the ticket unchanged. Invalid tickets return InvalidInput.
	[[nodiscard]] virtual FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept = 0;

	// Idempotent request. Do not recycle the slot or release resources before acknowledgement through PollRays.
	virtual void RequestCancel(FSpatialTicket Ticket) noexcept = 0;
};
}
