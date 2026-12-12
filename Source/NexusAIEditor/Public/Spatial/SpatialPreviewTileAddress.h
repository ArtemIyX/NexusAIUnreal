#pragma once

#include "Spatial/SpatialTileKey.h"
#include "UObject/ObjectKey.h"

class dtNavMesh;

namespace Nexus::Spatial::Editor
{
struct FSpatialPreviewTileAddress
{
	FSpatialTileKey Key;
	FObjectKey Mesh;
	const dtNavMesh* NativeMesh = nullptr;
};
}
