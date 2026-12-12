#include "Spatial/NexusSpatialPhysicsFactory.h"

namespace Nexus::Spatial
{
FName INexusSpatialPhysicsFactory::GetFeatureName()
{
	static const FName Name(TEXT("NexusSpatialPhysicsFactory"));
	return Name;
}
}
