#pragma once

#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"
#include <cmath>
#include <cstddef>

namespace Nexus::Vision
{
class FVisionMath
{
public:
	static constexpr double MaxPositionMagnitude = 1.0e9;
	static constexpr double MaxFactor = 1.0e3;
	static constexpr double MaxRange = 1.0e6;
	static constexpr double ForwardTolerance = 1.0e-8;
	static constexpr double AngularTolerance = 8.0 * 2.2204460492503131e-16;
	static constexpr FVisionTimeUs MaxSimulationUs = FVisionTimeUs{1} << 52;
	static constexpr double UsPerSecond = 1'000'000.0;

	[[nodiscard]] static bool IsBounded(const double Value, const double Maximum) noexcept
	{
		return Value >= 0.0 && Value <= Maximum;
	}

	[[nodiscard]] static bool IsPosition(const FVisionVector& Position) noexcept
	{
		return IsBounded(std::abs(Position.X), MaxPositionMagnitude)
			&& IsBounded(std::abs(Position.Y), MaxPositionMagnitude)
			&& IsBounded(std::abs(Position.Z), MaxPositionMagnitude);
	}

	[[nodiscard]] static double Dot(const FVisionVector& Lhs, const FVisionVector& Rhs) noexcept
	{
		return Lhs.X * Rhs.X + Lhs.Y * Rhs.Y + Lhs.Z * Rhs.Z;
	}

	[[nodiscard]] static FVisionVector Subtract(const FVisionVector& Lhs, const FVisionVector& Rhs) noexcept
	{
		return {Lhs.X - Rhs.X, Lhs.Y - Rhs.Y, Lhs.Z - Rhs.Z};
	}

	[[nodiscard]] static constexpr FVisionPointMask PointBit(const std::size_t Point) noexcept
	{
		return static_cast<FVisionPointMask>(1U << Point);
	}
	[[nodiscard]] static std::size_t SaturatingAdd(std::size_t Lhs, std::size_t Rhs) noexcept;
};
}
