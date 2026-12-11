#pragma once

#include "Geometry/FoliageInterval.h"
#include "Geometry/FoliageSegment.h"

namespace Nexus::Foliage
{
struct FFoliageChordDirection;
struct FFoliageMedium;
struct FFoliagePlacement;
struct FFoliageProfile;
struct FFoliageRayChord;

class FFoliageIntersections
{
public:
	[[nodiscard]] static FFoliageChordDirection PrepareDirection(
		const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageVector& Delta) noexcept;
	[[nodiscard]] static FFoliageRayChord PrepareChord(const FFoliagePlacement& Placement,
		const FFoliageProfile& Profile, const FFoliageVector& From, const FFoliageChordDirection& Direction) noexcept;
	[[nodiscard]] static double MediumDepth(const FFoliageMedium& Medium, const FFoliageSegment& Segment) noexcept;

private:
	[[nodiscard]] static bool ClipUnitSphere(
		const FFoliageVector& From, const FFoliageChordDirection& Direction, FFoliageInterval& Interval) noexcept;
	[[nodiscard]] static bool ClipSlab(FFoliageInterval& Interval, double Position, double Delta,
		double Min, double Max) noexcept;
};
}
