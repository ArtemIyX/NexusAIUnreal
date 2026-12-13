#pragma once

#include "SpatialTestNavFactory.h"
#include "SpatialTestPhysicsFactory.h"
#include "Features/IModularFeatures.h"

namespace Nexus::Spatial::Tests
{
class FSpatialPreviewTestFactories
{
public:
	explicit FSpatialPreviewTestFactories(FSpatialWorldProbe& Probe) : Navigation(Probe), Physics(Probe)
	{
		auto& Registry = IModularFeatures::Get();
		Registry.RegisterModularFeature(Navigation.GetFeatureName(), &Navigation);
		Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	}
	~FSpatialPreviewTestFactories()
	{
		auto& Registry = IModularFeatures::Get();
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.UnregisterModularFeature(Navigation.GetFeatureName(), &Navigation);
	}
	void ReplacePhysics()
	{
		auto& Registry = IModularFeatures::Get();
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	}
	[[nodiscard]] static bool IsIsolated()
	{
		auto& Registry = IModularFeatures::Get();
		return Registry.GetModularFeatureImplementationCount(INexusSpatialNavFactory::GetFeatureName()) == 0
			&& Registry.GetModularFeatureImplementationCount(INexusSpatialPhysicsFactory::GetFeatureName()) == 0;
	}
	[[nodiscard]] static bool Publish(FSpatialWorldProbe& Probe, FSpatialRevision Revision, std::size_t Slot = 0)
	{
		const std::array<FSpatialBoundary, 1> Wall{{{1, 1, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
		return FSpatialNavSnapshot::Create(Revision, Wall, Probe.Snapshots[Slot]) == ESpatialStatus::Ready;
	}
	static constexpr FSpatialRevision Initial{{1, 9}, 1, 1, 1};
	static constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
private:
	FSpatialTestNavFactory Navigation;
	FSpatialTestPhysicsFactory Physics;
};
}
