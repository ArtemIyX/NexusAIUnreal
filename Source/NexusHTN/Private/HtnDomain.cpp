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
FHtnDomain::FHtnDomain() noexcept = default;
FHtnDomain::~FHtnDomain() noexcept = default;

bool FHtnMethodOrder::operator()(const FHtnMethodId Left, const FHtnMethodId Right) const noexcept
{
	const FHtnPriority LeftPriority = Methods[Left].Priority;
	const FHtnPriority RightPriority = Methods[Right].Priority;
	return LeftPriority == RightPriority ? Left < Right : LeftPriority > RightPriority;
}
FHtnDiagnostic FHtnDomain::Prepare(const FHtnDomainDefinition& Definition, const FHtnPreparationLimits& Limits) noexcept
{
	NEXUSHTN_CPU_SCOPE(NexusHTN_Prepare);
	if (bIsPrepared)
	{
		return {EHtnValidationError::AlreadyPrepared};
	}
	FHtnPreparationCapacity Capacity;
	const auto Measured = MeasurePreparation(Definition, Limits, Capacity);
	if (Measured.Error != EHtnValidationError::None)
	{
		return Measured;
	}
	const auto Tables = FHtnDomainValidation::ValidateTables(Definition);
	if (Tables.Error != EHtnValidationError::None)
	{
		return Tables;
	}
	FHtnDepth NextMaxDepth = Definition.Primitives.empty() ? 0 : 1;
	const auto Graph = FHtnDomainValidation::ValidateGraph(Definition, NextMaxDepth);
	if (Graph.Error != EHtnValidationError::None)
	{
		return Graph;
	}

	FHtnDomain Candidate;
	if ((!Definition.Primitives.empty() && !Candidate.Primitives.TryAssign(Definition.Primitives.begin(), Definition.Primitives.end())) ||
		(!Definition.Compounds.empty() && !Candidate.Compounds.TryAssign(Definition.Compounds.begin(), Definition.Compounds.end())) ||
		(!Definition.Methods.empty() && !Candidate.Methods.TryAssign(Definition.Methods.begin(), Definition.Methods.end())) ||
		(!Definition.Subtasks.empty() && !Candidate.Subtasks.TryAssign(Definition.Subtasks.begin(), Definition.Subtasks.end())) ||
		!Candidate.RankedMethods.TryResize(Definition.Methods.size()))
	{
		return {EHtnValidationError::AllocationFailure};
	}
	if (!Candidate.RankedMethods.empty())
	{
		std::iota(Candidate.RankedMethods.begin(), Candidate.RankedMethods.end(), FHtnMethodId{0});
	}
	for (const auto& Compound : Candidate.Compounds)
	{
		const auto Range = std::span{Candidate.RankedMethods}.subspan(Compound.FirstMethod, Compound.MethodCount);
		std::sort(Range.begin(), Range.end(), FHtnMethodOrder{Candidate.Methods});
	}
	if (Capacity.ReservedBytes > Candidate.GetPreparedStorageBytes())
	{
		Candidate.GuardMasks = BuildGuardMasks(Definition, Candidate.RankedMethods);
	}
	Primitives = std::move(Candidate.Primitives);
	Compounds = std::move(Candidate.Compounds);
	Methods = std::move(Candidate.Methods);
	Subtasks = std::move(Candidate.Subtasks);
	RankedMethods = std::move(Candidate.RankedMethods);
	GuardMasks = std::move(Candidate.GuardMasks);
	AllowedFacts = Definition.AllowedFacts;
	MaxDepth = NextMaxDepth;
	bIsPrepared = true;
	return {};
}
std::size_t FHtnDomain::GetPreparedStorageBytes() const noexcept
{
	std::size_t Bytes = sizeof(FHtnDomain) + Primitives.capacity() * sizeof(FHtnPrimitive) + Compounds.capacity() * sizeof(FHtnCompound) +
						Methods.capacity() * sizeof(FHtnMethod) + Subtasks.capacity() * sizeof(FHtnTaskRef) +
						RankedMethods.capacity() * sizeof(FHtnMethodId);
	if (GuardMasks)
	{
		Bytes += sizeof(FHtnGuardMasks) + GuardMasks->Care.capacity() * sizeof(FHtnFactMask) +
				 GuardMasks->Expected.capacity() * sizeof(FHtnFactMask);
	}
	return Bytes;
}
bool FHtnDomain::IsValidTask(const FHtnTaskRef& Task) const noexcept
{
	return FHtnDomainValidation::ValidateTask(Task, Primitives.size(), Compounds.size()) == EHtnValidationError::None;
}
} // namespace Nexus::HTN
