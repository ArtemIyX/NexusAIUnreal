#pragma once

#include "Hfsm/Data/Enums/HfsmTable.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"
#include "Hfsm/Data/Enums/HfsmValidationError.h"

namespace Nexus::HFSM
{
struct FHfsmDiagnostic
{
	EHfsmValidationError Error = EHfsmValidationError::None;
	EHfsmTable Table = EHfsmTable::None;
	FHfsmId Index = FHfsmLimits::InvalidId;
};
}
