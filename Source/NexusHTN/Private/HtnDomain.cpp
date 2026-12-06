#include "Htn/HtnDomain.h"
#include "HtnDomainValidation.h"
#include "HtnInsights.h"
#include "Data/Structs/HtnGuardMasks.h"
#include "Data/Structs/HtnMethodOrder.h"

#include <algorithm>
#include <numeric>
#include <utility>

namespace Nexus::HTN
{
FHtnDomain::FHtnDomain() = default;
FHtnDomain::~FHtnDomain() = default;

bool FHtnMethodOrder::operator()(const FHtnMethodId Left, const FHtnMethodId Right) const noexcept
{
	const FHtnPriority LeftPriority = Methods[Left].Priority;
	const FHtnPriority RightPriority = Methods[Right].Priority;
	return LeftPriority == RightPriority ? Left < Right : LeftPriority > RightPriority;
}

FHtnDiagnostic FHtnDomain::Prepare(const FHtnDomainDefinition& Definition)
{
	NEXUSHTN_CPU_SCOPE(NexusHTN_Prepare);

	if (bIsPrepared)
	{
		return {EHtnValidationError::AlreadyPrepared};
	}

	const FHtnDiagnostic Tables = FHtnDomainValidation::ValidateTables(Definition);
	if (Tables.Error != EHtnValidationError::None)
	{
		return Tables;
	}

	FHtnDepth NextMaxDepth = Definition.Primitives.empty() ? 0 : 1;
	const FHtnDiagnostic Graph = FHtnDomainValidation::ValidateGraph(Definition, NextMaxDepth);
	if (Graph.Error != EHtnValidationError::None)
	{
		return Graph;
	}

	std::vector<FHtnPrimitive> NextPrimitives(Definition.Primitives.begin(), Definition.Primitives.end());
	std::vector<FHtnCompound> NextCompounds(Definition.Compounds.begin(), Definition.Compounds.end());
	std::vector<FHtnMethod> NextMethods(Definition.Methods.begin(), Definition.Methods.end());
	std::vector<FHtnTaskRef> NextSubtasks(Definition.Subtasks.begin(), Definition.Subtasks.end());
	std::vector<FHtnMethodId> NextRankedMethods(NextMethods.size());
	std::iota(NextRankedMethods.begin(), NextRankedMethods.end(), FHtnMethodId{0});
	for (const FHtnCompound& Compound : NextCompounds)
	{
		const std::span<FHtnMethodId> Range =
			std::span{NextRankedMethods}.subspan(Compound.FirstMethod, Compound.MethodCount);
		std::sort(Range.begin(), Range.end(), FHtnMethodOrder{NextMethods});
	}

	std::unique_ptr<FHtnGuardMasks> NextGuardMasks = BuildGuardMasks(Definition, NextRankedMethods);
	Primitives = std::move(NextPrimitives);
	Compounds = std::move(NextCompounds);
	Methods = std::move(NextMethods);
	Subtasks = std::move(NextSubtasks);
	RankedMethods = std::move(NextRankedMethods);
	GuardMasks = std::move(NextGuardMasks);
	AllowedFacts = Definition.AllowedFacts;
	MaxDepth = NextMaxDepth;
	bIsPrepared = true;
	return {};
}

bool FHtnDomain::IsValidTask(const FHtnTaskRef& Task) const noexcept
{
	return FHtnDomainValidation::ValidateTask(Task, Primitives.size(), Compounds.size()) == EHtnValidationError::None;
}
}
