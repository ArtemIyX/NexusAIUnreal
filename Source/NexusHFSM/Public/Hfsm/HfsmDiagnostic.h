#pragma once

#include "Hfsm/HfsmTable.h"
#include "Hfsm/HfsmLimits.h"
#include "Hfsm/HfsmValidationError.h"

struct FHfsmDiagnostic
{
	EHfsmValidationError Error = EHfsmValidationError::None;
	EHfsmTable Table = EHfsmTable::None;
	FHfsmId Index = FHfsmLimits::InvalidId;
};
