#pragma once

namespace Nexus::Spatial
{
struct FSpatialQueryWeights
{
	double Coverage = 1.0;
	double Protection = 0.6;
	double Proximity = 0.5;
	double Path = 0.7;
	double FiringPose = 0.8;

	[[nodiscard]] double Sum() const noexcept { return Coverage + Protection + Proximity + Path + FiringPose; }
};
}
