#pragma once

#include "Utility/NexusUtilityProfile.h"

#if WITH_EDITOR
namespace Nexus::Utility
{
class FUtilityAssetCompiler
{
public:
	[[nodiscard]] static FUtilityProfileError Compile(const UNexusUtilityProfile& Asset, FUtilityRuntimeProfileLease& Out);

private:
	[[nodiscard]] static FUtilityProfileError CopyFacts(const UNexusUtilityProfile& Asset, TArray<FUtilityProfileFact>& Out);
	[[nodiscard]] static FUtilityProfileError CopyBuckets(
		const UNexusUtilityProfile& Asset, TArray<FUtilityProfileBucket>& Out);
	[[nodiscard]] static FUtilityProfileError CopyOption(const FNexusUtilityOption& Authored, FUtilityProfileOption& Out);
	[[nodiscard]] static FUtilityProfileError CopyOptionInputs(const FNexusUtilityOption& Authored, FUtilityProfileOption& Out);
	[[nodiscard]] static bool BakeCurve(const FNexusUtilityConsideration& Authored, FUtilityProfileConsideration& Out);
	[[nodiscard]] static bool IsCustomCurveValid(const FRichCurve& Curve);
};
}
#endif
