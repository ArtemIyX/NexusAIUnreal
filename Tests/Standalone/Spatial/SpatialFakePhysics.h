#pragma once

#include "Spatial/IPhysicsQuery.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialFakePhysics final : public IPhysicsQuery
{
public:
	void Publish(const FSpatialRevision& Revision) noexcept { Active = Revision; }
	[[nodiscard]] ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override;
	[[nodiscard]] FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override;
	void RequestCancel(FSpatialTicket Ticket) noexcept override;
	void Finish() noexcept { bHasFinished = true; }
	[[nodiscard]] const FSpatialRevision& GetRetainedRevision() const noexcept { return Retained; }

private:
	[[nodiscard]] bool Owns(FSpatialTicket Ticket) const noexcept;
	[[nodiscard]] static FSpatialRayHit Probe(const FSpatialRay& Ray) noexcept;

	FSpatialRevision Active;
	FSpatialRevision Retained;
	std::array<FSpatialRay, FSpatialLimits::MaxRays> Rays;
	std::size_t Count = 0;
	std::uint32_t Generation = 0;
	bool bHasFinished = false;
	bool bIsCancelled = false;
};
}
