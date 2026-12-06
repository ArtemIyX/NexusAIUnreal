#pragma once

#include "Goap/GoapRequest.h"
#include "Goap/GoapStatus.h"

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
