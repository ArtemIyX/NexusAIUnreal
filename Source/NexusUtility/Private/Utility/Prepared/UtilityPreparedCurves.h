#pragma once

#include "../Data/Structs/UtilityPreparedCurveReference.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Utility
{
struct FUtilityPreparedData;

class FUtilityPreparedCurves
{
public:
	[[nodiscard]] static bool TryCopy(RuntimeSupport::FBuffer<FUtilityPreparedCurveReference>& Curves,
		FUtilityPreparedData& Data) noexcept;

private:
	[[nodiscard]] static bool Compare(const FUtilityPreparedCurveReference& First,
		const FUtilityPreparedCurveReference& Second) noexcept;
	[[nodiscard]] static bool IsSame(std::span<const FUtilityValue> First,
		std::span<const FUtilityValue> Second) noexcept;
};
}
