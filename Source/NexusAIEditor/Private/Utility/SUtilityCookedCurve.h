#pragma once

#include "Utility/Profile/UtilityProfileConsideration.h"
#include "Widgets/SLeafWidget.h"

namespace Nexus::Utility
{
class SUtilityCookedCurve final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityCookedCurve) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FUtilityProfileConsideration& Consideration);
	FVector2D ComputeDesiredSize(float Scale) const override;
	int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	std::array<FUtilityValue, FUtilityProfileLimits::CurveSamples> Samples{};
};
}
