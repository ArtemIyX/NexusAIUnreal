#pragma once

#include "Spatial/NexusSpatialPhysicsProvider.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Features/IModularFeature.h"
#include "UObject/NameTypes.h"

class UWorld;

namespace Nexus::Spatial
{
// Register and unregister on the game thread. Unload only after registration changes and any active host call return.
class INexusSpatialPhysicsFactory : public IModularFeature
{
public:
	[[nodiscard]] static NEXUSAI_API FName GetFeatureName();

	// Ready publishes a new world-local instance. Other statuses preserve Out.
	[[nodiscard]] virtual ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept = 0;
};
}
