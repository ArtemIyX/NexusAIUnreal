#include "VisionScene.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Vision::Tests
{
bool FVisionScene::IntersectAxis(const double Start, const double Direction, const double Min, const double Max,
	double& Enter, double& Leave) noexcept
{
	if (!(Min <= Max))
	{
		return false;
	}
	if (Direction == 0.0)
	{
		return Min <= Start && Start <= Max;
	}
	const double First = (Min - Start) / Direction;
	const double Second = (Max - Start) / Direction;
	Enter = std::max(Enter, std::min(First, Second));
	Leave = std::min(Leave, std::max(First, Second));
	return Enter <= Leave;
}

bool FVisionScene::Intersects(const FVisionRayRequest& Ray, const FVisionBox& Box, const double End) noexcept
{
	if ((Box.Owner.IsValid() && (Box.Owner == Ray.Observer || Box.Owner == Ray.Target))
		|| (Box.Category & Ray.OcclusionMask) == 0)
	{
		return false;
	}
	double Enter = 0.0;
	double Leave = End;
	return IntersectAxis(Ray.From.X, Ray.To.X - Ray.From.X, Box.Minimum.X, Box.Maximum.X, Enter, Leave)
		&& IntersectAxis(Ray.From.Y, Ray.To.Y - Ray.From.Y, Box.Minimum.Y, Box.Maximum.Y, Enter, Leave)
		&& IntersectAxis(Ray.From.Z, Ray.To.Z - Ray.From.Z, Box.Minimum.Z, Box.Maximum.Z, Enter, Leave) && Enter < End;
}

EVisionRayOutcome FVisionScene::Trace(const FVisionRayRequest& Ray, const std::span<const FVisionBox> Boxes) noexcept
{
	const double Length = std::hypot(Ray.To.X - Ray.From.X, Ray.To.Y - Ray.From.Y, Ray.To.Z - Ray.From.Z);
	if (!std::isfinite(Length) || !std::isfinite(Ray.EndpointToleranceMetres) || Ray.EndpointToleranceMetres < 0.0
		|| Length <= Ray.EndpointToleranceMetres)
	{
		return EVisionRayOutcome::Failed;
	}
	const double End = 1.0 - Ray.EndpointToleranceMetres / Length;
	for (const FVisionBox& Box : Boxes)
	{
		if (Intersects(Ray, Box, End))
		{
			return EVisionRayOutcome::Blocked;
		}
	}
	return EVisionRayOutcome::Clear;
}
}
