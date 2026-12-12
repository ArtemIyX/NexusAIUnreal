#pragma once

#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "SpatialWorldProbe.h"

namespace Nexus::Spatial::Tests
{
class FSpatialTestPhysicsFactory final : public INexusSpatialPhysicsFactory
{
public:
	explicit FSpatialTestPhysicsFactory(FSpatialWorldProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept override;

private:
	FSpatialWorldProbe& Probe;
};
}
