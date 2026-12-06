#pragma once

#include "Goap/Data/Structs/GoapRequest.h"
#include "Goap/Data/Enums/GoapStatus.h"

#include "CoreTypes.h"

struct FGoapBenchmarkCase
{
	const TCHAR* Name;
	FGoapRequest Request;
	EGoapStatus ExpectedStatus;
	FGoapPlanCost ExpectedCost;
	std::size_t ExpectedSteps;
	std::size_t ExpectedAdmissions;
};
