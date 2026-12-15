#pragma once

#include "Utility/Profile/UtilityProfileConsideration.h"
#include "Utility/UtilityTargetKey.h"
#include "Widgets/SCompoundWidget.h"

struct FNexusUtilityDecisionFixture;

namespace Nexus::Utility
{
struct FUtilityDecisionCapture;
struct FUtilityProfileFact;

class FUtilityCurvePreview
{
public:
	[[nodiscard]] static TOptional<double> ReadSample(const FUtilityProfileFact& Fact,
		const FNexusUtilityDecisionFixture& Fixture, FUtilityTargetKey Target = {});
	[[nodiscard]] static TOptional<double> ReadSample(const FUtilityProfileFact& Fact,
		const FUtilityDecisionCapture& Capture, FUtilityTargetKey Target = {});
};

class SUtilityCookedCurve final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityCookedCurve) {}
		SLATE_ARGUMENT(FText, FactName)
		SLATE_ARGUMENT(TOptional<double>, SampleValue)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const FUtilityProfileConsideration& Consideration);
};
}
