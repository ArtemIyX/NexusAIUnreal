#pragma once

#include "Foliage/Data/Structs/FoliagePlacement.h"
#include "Foliage/Data/Structs/FoliageProfile.h"

namespace Nexus::Foliage
{
struct FFoliageGridLayout;

class FFoliageGeometry
{
public:
	static constexpr double MaxPosition = 1000000.0;
	static constexpr double MaxSigma = 1000000.0;

	[[nodiscard]] static bool IsGridLayout(const FFoliageGridLayout& Value) noexcept;
	[[nodiscard]] static bool IsPosition(const FFoliageVector& Value) noexcept;
	[[nodiscard]] static bool IsDensity(double Value) noexcept;
	[[nodiscard]] static bool IsProfile(const FFoliageProfile& Value) noexcept;
	[[nodiscard]] static bool IsPlacement(const FFoliagePlacement& Value) noexcept;
	[[nodiscard]] static FFoliageVector Subtract(const FFoliageVector& A, const FFoliageVector& B) noexcept
	{
		return {A.X - B.X, A.Y - B.Y, A.Z - B.Z};
	}
	[[nodiscard]] static double Dot(const FFoliageVector& A, const FFoliageVector& B) noexcept
	{
		return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
	}
	[[nodiscard]] static double Length(const FFoliageVector& Value) noexcept;
	[[nodiscard]] static FFoliageVector Extent(
		const FFoliagePlacement& Placement, const FFoliageProfile& Profile) noexcept;
	[[nodiscard]] static FFoliageVector ToLocal(
		const FFoliagePlacement& Placement, const FFoliageVector& Offset) noexcept;
	[[nodiscard]] static double SampleDensity(
		const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageVector& Point) noexcept;

private:
	static constexpr double MinRadius = 0.0001;
	static constexpr double MaxRadius = 10000.0;
	static constexpr double MinScale = 0.0001;
	static constexpr double MaxScale = 10000.0;
	static constexpr double RotationTolerance = 0.000001;
	[[nodiscard]] static bool IsRotation(const FFoliageRotation& Value) noexcept;
	[[nodiscard]] static bool IsPositiveVector(const FFoliageVector& Value, double Min, double Max) noexcept;
};
}
