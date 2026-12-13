#include "Htn/HtnDomain.h"
#include "HtnGuardScan.h"
#include "Data/Structs/HtnGuardMasks.h"

#include <algorithm>

namespace Nexus::HTN
{
bool FHtnDomain::HasVectorWidth(const FHtnCompound& Compound) noexcept
{
	return Compound.MethodCount >= FHtnGuardScan::VectorWidth;
}
RuntimeSupport::TUnique<FHtnGuardMasks> FHtnDomain::BuildGuardMasks(const FHtnDomainDefinition& Definition,
																	std::span<const FHtnMethodId> Ranked) noexcept
{
	if (std::ranges::none_of(Definition.Compounds, HasVectorWidth))
	{
		return {};
	}
	auto Masks = RuntimeSupport::TryMakeUnique<FHtnGuardMasks>();
	if (!Masks || !Masks->Care.TryResize(Ranked.size()) || !Masks->Expected.TryResize(Ranked.size()))
	{
		return {};
	}
	for (std::size_t Index = 0; Index < Ranked.size(); ++Index)
	{
		const auto& Guard = Definition.Methods[Ranked[Index]].Condition;
		Masks->Care[Index] = Guard.RequiredTrue | Guard.RequiredFalse;
		Masks->Expected[Index] = Guard.RequiredTrue;
	}
	Masks->bHasAvx2 = FHtnGuardScan::CanUseAvx2();
	return Masks;
}
} // namespace Nexus::HTN
