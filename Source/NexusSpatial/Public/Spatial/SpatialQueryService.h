#pragma once

#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialQueryServiceBudget.h"
#include "Spatial/SpatialQueryServiceRequest.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialQueryServiceTicket.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Spatial
{
class INavQuery;
class IPhysicsQuery;
class FSpatialQueryServiceState;

// One service per provider/world pair. The owner serializes calls on the ports' owning thread.
class NEXUSSPATIAL_API FSpatialQueryService
{
public:
	FSpatialQueryService() noexcept;
	~FSpatialQueryService();

	[[nodiscard]] ESpatialStatus Prepare(INavQuery& Nav, IPhysicsQuery& Physics) noexcept;
	// Null retires a tile. The owner keeps the underlying provider's revision state in sync.
	// Superseded or retired tickets return StaleRevision without publishing rows.
	[[nodiscard]] ESpatialStatus CanSetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept;
	[[nodiscard]] ESpatialStatus SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept;
	// Preflight without an origin polygon or fallback nav lease. Submit still validates the resolved context.
	[[nodiscard]] ESpatialStatus CanSubmit(const FSpatialQueryServiceRequest& Request) const noexcept;
	// Higher priority first, then ascending requester and sequence. A retained request owns its identity until Poll.
	[[nodiscard]] ESpatialStatus Submit(const FSpatialQueryServiceRequest& Request, FSpatialQueryServiceTicket& Out) noexcept;
	[[nodiscard]] ESpatialStatus RequestCancel(FSpatialQueryServiceTicket Ticket) noexcept;
	// Pending preserves output and ticket. Terminal polls acknowledge the ticket, publishing only Ready or Empty.
	[[nodiscard]] ESpatialStatus Poll(FSpatialQueryServiceTicket Ticket, FSpatialQueryResult& Out) noexcept;
	// Zero quotas still drain. Tick owns no engine pump, so the owner keeps the ports pumping while work is retained.
	[[nodiscard]] ESpatialStatus Tick(const FSpatialQueryServiceBudget& Budget) noexcept;
	[[nodiscard]] FSpatialQueryServiceStats GetTickStats() const noexcept;
	// Reject new work and request cancellation. Keep the service and ports alive until zero-quota ticks reach IsDrained.
	void BeginShutdown() noexcept;
	[[nodiscard]] bool IsDrained() const noexcept;

private:
	RuntimeSupport::TUnique<FSpatialQueryServiceState> State;
};
}
