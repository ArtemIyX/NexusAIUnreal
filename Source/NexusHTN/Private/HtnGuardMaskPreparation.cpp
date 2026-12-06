#include "Htn/HtnDomain.h"
#include "HtnGuardScan.h"
#include "Data/Structs/HtnGuardMasks.h"

#include <algorithm>
#include <memory>

namespace Nexus::HTN
{
bool FHtnDomain::HasVectorWidth(const FHtnCompound& Compound) noexcept
{
	return Compound.MethodCount >= FHtnGuardScan::VectorWidth;
}

std::unique_ptr<FHtnGuardMasks> FHtnDomain::BuildGuardMasks(
	const FHtnDomainDefinition& Definition, const std::span<const FHtnMethodId> Ranked)
{
	if (std::ranges::none_of(Definition.Compounds, HasVectorWidth))
	{
		return {};
	}

	std::unique_ptr<FHtnGuardMasks> Masks = std::make_unique<FHtnGuardMasks>();
	Masks->Care.reserve(Ranked.size());
	Masks->Expected.reserve(Ranked.size());
	for (const FHtnMethodId Id : Ranked)
	{
		const FHtnCondition& Guard = Definition.Methods[Id].Condition;
		Masks->Care.push_back(Guard.RequiredTrue | Guard.RequiredFalse);
		Masks->Expected.push_back(Guard.RequiredTrue);
	}
	Masks->bHasAvx2 = FHtnGuardScan::CanUseAvx2();
	return Masks;
}
}
