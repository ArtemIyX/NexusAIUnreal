#include "Htn/HtnWorkspace.h"
#include "Data/Structs/HtnAgendaNode.h"
#include "Data/Structs/HtnChoice.h"

namespace Nexus::HTN
{
FHtnWorkspace::FHtnWorkspace() noexcept = default;
FHtnWorkspace::FHtnWorkspace(const FHtnWorkspaceLimits& InLimits) noexcept
{
	static_cast<void>(Prepare(InLimits));
}
FHtnWorkspace::~FHtnWorkspace() noexcept = default;
EHtnStatus FHtnWorkspace::Prepare(const FHtnWorkspaceLimits& InLimits, const FHtnPreparationLimits& PreparationLimits) noexcept
{
	FHtnPreparationCapacity Capacity;
	const auto Status = MeasurePreparation(InLimits, PreparationLimits, Capacity);
	if (Status != EHtnStatus::Ready)
	{
		return Status;
	}
	RuntimeSupport::FBuffer<FHtnAgendaNode> NextAgenda;
	RuntimeSupport::FBuffer<FHtnChoice> NextChoices;
	RuntimeSupport::FBuffer<FHtnPlanStep> NextSteps;
	RuntimeSupport::FBuffer<FHtnMethodTraceEntry> NextTrace;
	if (!NextAgenda.TryResize(InLimits.AgendaNodes) || !NextChoices.TryResize(InLimits.Choices) || !NextSteps.TryResize(InLimits.Steps) ||
		!NextTrace.TryResize(InLimits.TraceEntries))
	{
		return EHtnStatus::AllocationFailure;
	}
	Agenda.swap(NextAgenda);
	Choices.swap(NextChoices);
	Steps.swap(NextSteps);
	Trace.swap(NextTrace);
	Limits = InLimits;
	return EHtnStatus::Ready;
}
std::size_t FHtnWorkspace::GetPreparedStorageBytes() const noexcept
{
	return sizeof(FHtnWorkspace) + Agenda.capacity() * sizeof(FHtnAgendaNode) + Choices.capacity() * sizeof(FHtnChoice) +
		   Steps.capacity() * sizeof(FHtnPlanStep) + Trace.capacity() * sizeof(FHtnMethodTraceEntry);
}
} // namespace Nexus::HTN
