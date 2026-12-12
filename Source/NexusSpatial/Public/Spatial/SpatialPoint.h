#pragma once

#include <cmath>

namespace Nexus::Spatial
{
// Positions and distances are metres. Direction and normal vectors are unitless.
struct FSpatialPoint
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;

	[[nodiscard]] bool IsFinite() const noexcept
	{
		return std::isfinite(X) && std::isfinite(Y) && std::isfinite(Z);
	}

	[[nodiscard]] bool operator==(const FSpatialPoint&) const noexcept = default;
};
}
