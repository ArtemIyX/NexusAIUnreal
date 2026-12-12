#pragma once

#include "Utility/UtilityEditorPreview.h"
#include "Utility/UtilityFixtureReport.h"
#include "Utility/UtilityWeightFitter.h"

namespace Nexus::Utility
{
class FUtilityEditorText
{
public:
	[[nodiscard]] static FString Preview(const FUtilityEditorPreview& State);
	[[nodiscard]] static FString Fixtures(const FUtilityFixtureReport& Report);
	[[nodiscard]] static FString Fit(const FUtilityFitResult& Proposal);
	[[nodiscard]] static const TCHAR* Describe(EUtilityFitApplyStatus Status);

private:
	[[nodiscard]] static const TCHAR* Describe(EUtilitySelectionReason Reason);
	[[nodiscard]] static const TCHAR* Describe(EUtilityFitReason Reason);
	[[nodiscard]] static const TCHAR* Describe(EUtilityFitStatus Status);
	static void AppendRow(const FUtilityFixtureRow& Row, FString& Out);
	static void AppendMargin(std::optional<double> Margin, FString& Out);
};
}
