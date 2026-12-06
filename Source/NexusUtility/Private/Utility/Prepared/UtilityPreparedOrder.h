#pragma once

#include "../Data/Structs/UtilityPreparedData.h"

namespace Nexus::Utility
{
class FUtilityPreparedOrder
{
public:
	explicit FUtilityPreparedOrder(const FUtilityPreparedData& Data)
		: Data(Data)
	{
	}

	[[nodiscard]] bool operator()(FUtilityIndex LeftIndex, FUtilityIndex RightIndex) const;

private:
	const FUtilityPreparedData& Data;
};
}
