#pragma once

#include "Spatial/NexusSpatialNavFactory.h"
#include "SpatialWorldProbe.h"

namespace Nexus::Spatial::Tests
{
class FSpatialTestNavFactory final : public INexusSpatialNavFactory
{
public:
	explicit FSpatialTestNavFactory(FSpatialWorldProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INavQuery>& Out) noexcept override;

private:
	FSpatialWorldProbe& Probe;
};
}
