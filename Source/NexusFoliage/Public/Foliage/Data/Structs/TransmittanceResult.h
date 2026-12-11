#pragma once

#include "Foliage/Data/Structs/FoliageWork.h"
#include "Foliage/Data/Enums/TransmittanceStatus.h"
#include "Foliage/FoliageTypes.h"

namespace Nexus::Foliage
{
struct FTransmittanceResult
{
	FFoliageSequence Sequence = 0;
	FFoliageRevision Revision = 0;
	ETransmittanceStatus Status = ETransmittanceStatus::Unavailable;
	double Transmittance = 0.0;
	double OpticalDepth = 0.0;
	FFoliageWork Work{};
};
}
