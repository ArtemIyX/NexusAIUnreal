#pragma once

#include "Math/IntPoint.h"

namespace Nexus::Foliage
{
struct FFoliageLeafHit
{
	double Opacity = 0.0;
	FIntPoint Boundary{INDEX_NONE, INDEX_NONE};
	bool bHasHit = false;
};
}
