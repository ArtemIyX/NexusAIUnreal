#pragma once

#include "Spatial/IPhysicsQuery.h"

namespace Nexus::Spatial
{
class INexusSpatialPhysicsProvider : public IPhysicsQuery
{
public:
	// A non-null revision admits only that tile revision. Null retires the tile. Rejects preserve prior state.
	[[nodiscard]] virtual ESpatialStatus SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept = 0;

	// Called on the game thread every world tick, independently of new job admission.
	virtual void Pump() noexcept = 0;

	// Stop accepting work. Detach/cancel native work so no native callback can touch provider or job storage.
	// Every accepted portable ticket must be terminal on its next poll. The host drains before destruction.
	// Shutdown can run during a factory registration event. It must not access the modular feature registry.
	virtual void BeginShutdown() noexcept = 0;
};
}
