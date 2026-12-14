#pragma once

namespace Nexus::Vision
{
struct FVisionObserver;

struct FCandidateView
{
	const FVisionObserver& Observer;
	double RangeSquared;
	double MinimumDistanceSquared;
	double ForwardLengthSquared;
};
}
