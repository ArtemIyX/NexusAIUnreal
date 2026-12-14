#pragma once

#include "Htn/Data/Structs/HtnMethodTraceEntry.h"
#include "Htn/Data/Structs/HtnPlanStep.h"
#include "Htn/Data/Structs/HtnWorkspaceLimits.h"
#include "Htn/HtnApi.h"

#include "Htn/Data/Enums/HtnStatus.h"
#include "Htn/Data/Structs/HtnPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::HTN
{
class FHtnPlannerSearch;
struct FHtnAgendaNode;
struct FHtnChoice;

class FHtnWorkspace
{
public:
	NEXUSHTN_API FHtnWorkspace() noexcept;
	// Legacy convenience: allocation failure leaves empty storage; Plan then reports WorkspaceTooSmall.
	explicit NEXUSHTN_API FHtnWorkspace(const FHtnWorkspaceLimits& InLimits) noexcept;
	NEXUSHTN_API ~FHtnWorkspace() noexcept;
	[[nodiscard]] static NEXUSHTN_API EHtnStatus MeasurePreparation(const FHtnWorkspaceLimits& InLimits,
																	const FHtnPreparationLimits& PreparationLimits,
																	FHtnPreparationCapacity& Out) noexcept;
	// Caller quiescence required. Failure preserves all storage, limits and previous usable workspace.
	[[nodiscard]] NEXUSHTN_API EHtnStatus Prepare(const FHtnWorkspaceLimits& InLimits,
												  const FHtnPreparationLimits& PreparationLimits = {}) noexcept;
	[[nodiscard]] NEXUSHTN_API std::size_t GetPreparedStorageBytes() const noexcept;
	FHtnWorkspace(const FHtnWorkspace&) = delete;
	FHtnWorkspace& operator=(const FHtnWorkspace&) = delete;

	[[nodiscard]] FHtnWorkspaceLimits GetLimits() const noexcept
	{
		return Limits;
	}

private:
	friend class FHtnPlannerSearch;

	FHtnWorkspaceLimits Limits;
	RuntimeSupport::FBuffer<FHtnAgendaNode> Agenda;
	RuntimeSupport::FBuffer<FHtnChoice> Choices;
	RuntimeSupport::FBuffer<FHtnPlanStep> Steps;
	RuntimeSupport::FBuffer<FHtnMethodTraceEntry> Trace;
};
} // namespace Nexus::HTN
