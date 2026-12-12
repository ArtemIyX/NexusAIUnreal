#include "SpatialGridAxis.h"

namespace Nexus::Spatial
{
double FSpatialGridAxis::Boundary(std::size_t Index) const noexcept
{
	return Origin + static_cast<double>(Index) * CellSize;
}

std::size_t FSpatialGridAxis::Find(double Coordinate) const noexcept
{
	if (!(Coordinate >= Boundary(0) && Coordinate < Boundary(Extent)))
	{
		return Extent;
	}
	std::size_t Low = 0;
	std::size_t High = Extent;
	while (High - Low > 1)
	{
		const std::size_t Middle = Low + (High - Low) / 2;
		if (Coordinate >= Boundary(Middle))
		{
			Low = Middle;
		}
		else
		{
			High = Middle;
		}
	}
	return Low;
}
}
