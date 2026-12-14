#pragma once

namespace Nexus::Foliage
{
struct FFoliageRayChord
{
	double First;
	double Last;
	double Split;
	int HeightDirection;
	bool bHasHit;
	bool bIsBelowSplit;
};
}
