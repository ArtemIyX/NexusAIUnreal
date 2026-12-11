#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"
#include "Foliage/Data/Enums/TransmittanceTier.h"
#include "Foliage/Data/Enums/TransmittancePurpose.h"
#include "Foliage/FoliageTypes.h"

namespace Nexus::Foliage
{
struct FTransmittanceQuery
{
	FFoliageSequence Sequence = 0;
	FFoliageRevision Revision = 0;
	FFoliageTimeUs SampleUs = 0;
	FFoliageVector From{};
	FFoliageVector To{};
	ETransmittanceTier Tier = ETransmittanceTier::Near;
	ETransmittancePurpose Purpose = ETransmittancePurpose::Body;
};
}
