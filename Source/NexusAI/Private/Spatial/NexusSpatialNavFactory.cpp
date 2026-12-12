#include "Spatial/NexusSpatialNavFactory.h"

namespace Nexus::Spatial
{
FName INexusSpatialNavFactory::GetFeatureName()
{
	static const FName Name(TEXT("NexusSpatialNavFactory"));
	return Name;
}
}
