#pragma once

#include "Geometry/FoliageInterval.h"
#include "Geometry/FoliageSegment.h"

namespace Nexus::Foliage
{
struct FFoliageMedium;
struct FFoliagePlacement;
struct FFoliageProfile;
struct FFoliageRayChord;

class FFoliageIntersections
{
public:
	[[nodiscard]] static FFoliageRayChord PrepareChord(
		const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageSegment& Segment) noexcept;
	[[nodiscard]] static double ChordDepth(
		const FFoliageRayChord& Chord, const FFoliageProfile& Profile, const FFoliageInterval& Interval) noexcept;
	[[nodiscard]] static double MediumDepth(const FFoliageMedium& Medium, const FFoliageSegment& Segment) noexcept;

private:
	[[nodiscard]] static FFoliageSegment NormalizeEllipsoid(const FFoliageSegment& Local, const FFoliageProfile& Profile) noexcept;
	[[nodiscard]] static bool ClipUnitSphere(const FFoliageSegment& Unit, FFoliageInterval& Interval) noexcept;
	[[nodiscard]] static double GetLowFraction(
		const FFoliageRayChord& Chord, const FFoliageInterval& Interval) noexcept;
	[[nodiscard]] static bool ClipSlab(FFoliageInterval& Interval, double Position, double Delta,
		double Min, double Max) noexcept;
};
}
