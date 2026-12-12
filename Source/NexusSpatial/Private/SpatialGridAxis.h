#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialGridAxis
{
	double Origin;
	double CellSize;
	std::size_t Extent;

	[[nodiscard]] double Boundary(std::size_t Index) const noexcept;
	[[nodiscard]] std::size_t Find(double Coordinate) const noexcept;
};
}
