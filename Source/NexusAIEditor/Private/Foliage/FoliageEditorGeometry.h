#pragma once

#include "FoliageLeafTriangle.h"
#include "FoliageMaskedSurface.h"
#include "Containers/Array.h"
#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageEditorGeometry
{
	TArray<FFoliageLeafTriangle> Triangles;
	TArray<FFoliageMaskedSurface> Surfaces;
	FVector Centre = FVector::ZeroVector;
	std::uint64_t Hash = 14695981039346656037ull;
};
}
