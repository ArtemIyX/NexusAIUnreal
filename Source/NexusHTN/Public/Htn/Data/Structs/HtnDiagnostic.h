#pragma once

#include "Htn/Data/Enums/HtnDomainTable.h"
#include "Htn/Data/Enums/HtnValidationError.h"
#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnDiagnostic
{
	EHtnValidationError Error = EHtnValidationError::None;
	EHtnDomainTable Table = EHtnDomainTable::None;
	FHtnIndex Index = InvalidHtnIndex;
};
}
