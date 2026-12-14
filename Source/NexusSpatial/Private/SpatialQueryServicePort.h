#pragma once

#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialQueryServiceLimits.h"
#include <array>

namespace Nexus::Spatial
{
class FSpatialQueryServiceState;

class FSpatialQueryServicePort final : public IPhysicsQuery
{
public:
	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override;
	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override;
	void RequestCancel(FSpatialTicket Ticket) noexcept override;

private:
	friend class FSpatialQueryServiceState;
	void ResetAcknowledgedQuery() noexcept;
	[[nodiscard]] bool Owns(FSpatialTicket Ticket) const noexcept;
	[[nodiscard]] bool CanDispatch() const noexcept;
	void Deliver(ESpatialStatus Status, std::span<const FSpatialRayHit> Results) noexcept;

	std::array<FSpatialRay, FSpatialQueryServiceLimits::MaxRaysPerMember> Rays;
	std::array<FSpatialRayHit, FSpatialQueryServiceLimits::MaxRaysPerMember> Hits;
	FSpatialRevision Revision;
	std::uint32_t Generation = 0;
	ESpatialStatus Status = ESpatialStatus::Empty;
	std::size_t Count = 0;
	std::size_t Received = 0;
	bool bHasNativeTicket = false;
	bool bIsCancelled = false;
};
}
