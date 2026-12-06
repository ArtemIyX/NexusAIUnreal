#pragma once

#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnGuardRange;

class FHtnGuardScan
{
public:
	static constexpr FHtnIndex VectorWidth = 4;
	[[nodiscard]] static bool CanUseAvx2() noexcept;
	[[nodiscard]] static FHtnIndex FindFirst(const FHtnGuardRange& Range, FHtnFactMask Facts, bool bHasAvx2) noexcept;

private:
	[[nodiscard]] static FHtnIndex FindFirstScalar(
		const FHtnGuardRange& Range, FHtnFactMask Facts, FHtnIndex First) noexcept;
	[[nodiscard]] static FHtnIndex FindFirstAvx2(const FHtnGuardRange& Range, FHtnFactMask Facts) noexcept;
	[[nodiscard]] static bool DetectAvx2() noexcept;
};
}
