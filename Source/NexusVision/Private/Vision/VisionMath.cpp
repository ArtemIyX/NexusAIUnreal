#include "VisionMath.h"

#include <cmath>
#include <limits>

namespace Nexus::Vision
{
bool FVisionMath::IsBounded(const double Value, const double Maximum) noexcept
{
	return Value >= 0.0 && Value <= Maximum;
}

bool FVisionMath::IsPosition(const FVisionVector& Position) noexcept
{
	return IsBounded(std::abs(Position.X), MaxPositionMagnitude)
		&& IsBounded(std::abs(Position.Y), MaxPositionMagnitude)
		&& IsBounded(std::abs(Position.Z), MaxPositionMagnitude);
}

double FVisionMath::Dot(const FVisionVector& Lhs, const FVisionVector& Rhs) noexcept
{
	return Lhs.X * Rhs.X + Lhs.Y * Rhs.Y + Lhs.Z * Rhs.Z;
}

FVisionVector FVisionMath::Subtract(const FVisionVector& Lhs, const FVisionVector& Rhs) noexcept
{
	return {Lhs.X - Rhs.X, Lhs.Y - Rhs.Y, Lhs.Z - Rhs.Z};
}

FVisionPointMask FVisionMath::PointBit(const std::size_t Point) noexcept
{
	return static_cast<FVisionPointMask>(1U << Point);
}

std::size_t FVisionMath::SaturatingAdd(const std::size_t Lhs, const std::size_t Rhs) noexcept
{
	constexpr std::size_t Limit = (std::numeric_limits<std::size_t>::max)();
	return Lhs > Limit - Rhs ? Limit : Lhs + Rhs;
}
}
