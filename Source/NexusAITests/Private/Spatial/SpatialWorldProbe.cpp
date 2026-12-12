#include "SpatialWorldProbe.h"

namespace Nexus::Spatial::Tests
{
const FSpatialNavLease* FSpatialWorldProbe::FindSnapshot(const FSpatialRevision& Revision) const noexcept
{
	for (const FSpatialNavLease& Snapshot : Snapshots)
	{
		if (Snapshot && Snapshot->GetRevision() == Revision)
		{
			return &Snapshot;
		}
	}
	return nullptr;
}

void FSpatialWorldProbe::Pump() noexcept
{
	++Pumps;
	if (OnPump)
	{
		OnPump(CallbackContext);
	}
}
}
