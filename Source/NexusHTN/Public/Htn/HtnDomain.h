#pragma once

#include "Htn/Data/Structs/HtnDiagnostic.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"
#include "Htn/HtnApi.h"

#include <memory>
#include <vector>

namespace Nexus::HTN
{
class FHtnPlannerSearch;
struct FHtnGuardMasks;

class FHtnDomain
{
public:
	NEXUSHTN_API FHtnDomain();
	NEXUSHTN_API ~FHtnDomain();
	FHtnDomain(const FHtnDomain&) = delete;
	FHtnDomain& operator=(const FHtnDomain&) = delete;

	// Preparation may allocate. After success, const access is safe across concurrent plans.
	[[nodiscard]] NEXUSHTN_API FHtnDiagnostic Prepare(const FHtnDomainDefinition& Definition);
	[[nodiscard]] bool IsPrepared() const noexcept { return bIsPrepared; }
	[[nodiscard]] FHtnFactMask GetAllowedFacts() const noexcept { return AllowedFacts; }
	[[nodiscard]] FHtnDepth GetMaxDepth() const noexcept { return MaxDepth; }
	[[nodiscard]] NEXUSHTN_API bool IsValidTask(const FHtnTaskRef& Task) const noexcept;
	[[nodiscard]] std::span<const FHtnPrimitive> GetPrimitives() const noexcept { return Primitives; }
	[[nodiscard]] std::span<const FHtnCompound> GetCompounds() const noexcept { return Compounds; }
	[[nodiscard]] std::span<const FHtnMethod> GetMethods() const noexcept { return Methods; }
	[[nodiscard]] std::span<const FHtnTaskRef> GetSubtasks() const noexcept { return Subtasks; }
	[[nodiscard]] std::span<const FHtnMethodId> GetRankedMethods() const noexcept { return RankedMethods; }

private:
	friend class FHtnPlannerSearch;

	[[nodiscard]] static bool HasVectorWidth(const FHtnCompound& Compound) noexcept;
	[[nodiscard]] static std::unique_ptr<FHtnGuardMasks> BuildGuardMasks(
		const FHtnDomainDefinition& Definition, std::span<const FHtnMethodId> Ranked);

	std::vector<FHtnPrimitive> Primitives;
	std::vector<FHtnCompound> Compounds;
	std::vector<FHtnMethod> Methods;
	std::vector<FHtnTaskRef> Subtasks;
	std::vector<FHtnMethodId> RankedMethods;
	FHtnFactMask AllowedFacts = 0;
	FHtnDepth MaxDepth = 0;
	bool bIsPrepared = false;
	std::unique_ptr<FHtnGuardMasks> GuardMasks;
};
}
