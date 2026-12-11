#pragma once

#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include <array>

namespace Nexus::Foliage
{
struct FFoliageLeafTriangle
{
	std::array<FVector, 3> Positions{};
	std::array<int32, 3> VertexIds{};
	std::array<FVector2D, 3> UVs{};
	int32 Surface = INDEX_NONE;
};
}
