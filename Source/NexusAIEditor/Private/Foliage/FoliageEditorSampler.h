#pragma once

#include "Foliage/Bake/FoliageBakeSample.h"
#include "Foliage/Data/Structs/FoliageProfile.h"
#include "FoliageEditorChord.h"
#include "FoliageEditorGeometry.h"
#include "FoliageLeafHit.h"

namespace Nexus::Foliage
{
class FFoliageEditorSampler
{
public:
	static constexpr uint32 SamplingVersion = 1;

	static void Capture(const FFoliageEditorGeometry& Geometry, const FFoliageProfile& Profile,
		TArray<FFoliageBakeSample>& Fit, TArray<FFoliageBakeSample>& Holdout);

	[[nodiscard]] static FFoliageBakeSample Sample(
		const FFoliageEditorGeometry& Geometry, const FFoliageEditorChord& Chord) noexcept;

private:
	[[nodiscard]] static FFoliageLeafHit Trace(const FFoliageEditorChord& Chord, const FFoliageLeafTriangle& Triangle,
		const FFoliageMaskedSurface& Surface) noexcept;
	[[nodiscard]] static FIntPoint GetBoundary(const FFoliageLeafTriangle& Triangle, double U, double V) noexcept;
	[[nodiscard]] static double OpacityAt(const FFoliageMaskedSurface& Surface, const FVector2D& UV) noexcept;
	[[nodiscard]] static FFoliageEditorChord MakeChord(
		const FFoliageProfile& Profile, const FVector& Centre, const FVector& Direction, double Offset) noexcept;

	static constexpr double CentimetresPerMetre = 100.0;
	static constexpr double BarycentricTolerance = 1e-10;
};
}
