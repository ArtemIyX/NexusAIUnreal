#pragma once

#include "Htn/Data/Structs/HtnDiagnostic.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"
#include "Htn/HtnApi.h"

#include "Htn/Data/Structs/HtnPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::HTN
{
class FHtnPlannerSearch;
struct FHtnGuardMasks;

class FHtnDomain
{
public:
	NEXUSHTN_API FHtnDomain() noexcept;
	NEXUSHTN_API ~FHtnDomain() noexcept;
	FHtnDomain(const FHtnDomain&) = delete;
	FHtnDomain& operator=(const FHtnDomain&) = delete;

	// Nonallocating envelope and byte validation; Prepare also verifies ownership and the complete task graph.
	// Failure preserves output. Optional packed masks are selected only when their byte/peak reservation fits.
	[[nodiscard]] static NEXUSHTN_API FHtnDiagnostic MeasurePreparation(const FHtnDomainDefinition& Definition,
																		const FHtnPreparationLimits& Limits,
																		FHtnPreparationCapacity& Out) noexcept;
	// Preparation owns every definition. Failure preserves the domain; successful domains remain immutable.
	[[nodiscard]] NEXUSHTN_API FHtnDiagnostic Prepare(const FHtnDomainDefinition& Definition,
													  const FHtnPreparationLimits& Limits = {}) noexcept;
	[[nodiscard]] NEXUSHTN_API std::size_t GetPreparedStorageBytes() const noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept
	{
		return bIsPrepared;
	}
	[[nodiscard]] FHtnFactMask GetAllowedFacts() const noexcept
	{
		return AllowedFacts;
	}
	[[nodiscard]] FHtnDepth GetMaxDepth() const noexcept
	{
		return MaxDepth;
	}
	[[nodiscard]] NEXUSHTN_API bool IsValidTask(const FHtnTaskRef& Task) const noexcept;
	[[nodiscard]] std::span<const FHtnPrimitive> GetPrimitives() const noexcept
	{
		return Primitives;
	}
	[[nodiscard]] std::span<const FHtnCompound> GetCompounds() const noexcept
	{
		return Compounds;
	}
	[[nodiscard]] std::span<const FHtnMethod> GetMethods() const noexcept
	{
		return Methods;
	}
	[[nodiscard]] std::span<const FHtnTaskRef> GetSubtasks() const noexcept
	{
		return Subtasks;
	}
	[[nodiscard]] std::span<const FHtnMethodId> GetRankedMethods() const noexcept
	{
		return RankedMethods;
	}

private:
	friend class FHtnPlannerSearch;

	[[nodiscard]] static bool HasVectorWidth(const FHtnCompound& Compound) noexcept;
	[[nodiscard]] static RuntimeSupport::TUnique<FHtnGuardMasks> BuildGuardMasks(const FHtnDomainDefinition& Definition,
																				 std::span<const FHtnMethodId> Ranked) noexcept;

	RuntimeSupport::FBuffer<FHtnPrimitive> Primitives;
	RuntimeSupport::FBuffer<FHtnCompound> Compounds;
	RuntimeSupport::FBuffer<FHtnMethod> Methods;
	RuntimeSupport::FBuffer<FHtnTaskRef> Subtasks;
	RuntimeSupport::FBuffer<FHtnMethodId> RankedMethods;
	FHtnFactMask AllowedFacts = 0;
	FHtnDepth MaxDepth = 0;
	bool bIsPrepared = false;
	RuntimeSupport::TUnique<FHtnGuardMasks> GuardMasks;
};
} // namespace Nexus::HTN
