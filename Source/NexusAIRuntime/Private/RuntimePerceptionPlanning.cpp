#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeActionsWire.h"
#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionPlanningOperation
{
public:
	explicit FPerceptionPlanningOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionPlanningOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
void FInstanceState::CapturePlanningProgramVisibility(std::uint64_t Tick) noexcept
{
	if (Admission.Observe().bReplay)
	{
		while (PlanningProgramVisibilityCursor < PlanningProgramVisibility.size() && PlanningProgramVisibility[PlanningProgramVisibilityCursor].Tick <= Tick)
		{ PlanningProgramVisiblePrefix = PlanningProgramVisibility[PlanningProgramVisibilityCursor++].PublishedPrefix; }
	}
	else if (PlanningPrograms)
	{
		const auto Prefix = PlanningPrograms->PublishedCount();
		if (bPerceptionRecording && Prefix != PlanningProgramVisiblePrefix)
		{
			if (PlanningProgramVisibility.size() == PlanningProgramVisibility.capacity()) { bPlanningProgramVisibilityFailure = true; }
			else { PlanningProgramVisibility.push_back({Tick, Prefix}); }
		}
		PlanningProgramVisiblePrefix = Prefix;
	}
	if (Planning) { Planning->SetVisiblePrefix(PlanningProgramVisiblePrefix); }
}
ERuntimeStatus FRuntimeInstance::AcquirePlanningProgramPublisher(FRuntimeOwner Owner, FPlanningProgramPublisher& Out) noexcept
{
	FPerceptionPlanningOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->PlanningPrograms) { return ERuntimeStatus::NotPrepared; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	Out = FRuntimePlanningProgramCatalogState::MakePublisher(State->PlanningPrograms);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPlanningProgramRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FPerceptionPlanningOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->PlanningPrograms || (!State->bPerceptionRecording && !State->Admission.Observe().bReplay) || Lifecycle != ERuntimeLifecycle::Stopped)
	{ return ERuntimeStatus::InvalidTransition; }
	if (RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(OutKey))
		|| RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(OutWritten))
		|| RuntimeActionsWire::Overlap(RuntimeActionsWire::Bytes(OutKey), RuntimeActionsWire::Bytes(OutWritten)))
	{ return ERuntimeStatus::InvalidConfiguration; }
	FRuntimePlanningProgramCatalogEntryView Entry;
	if (State->PlanningPrograms->ReadEntry(Index, State->PlanningPrograms->PublishedCount(), Entry) != EPlanningProgramPublicationStatus::Ready)
	{ return ERuntimeStatus::UnknownRequest; }
	const auto Canonical = Entry.Lease->GetCanonicalBytes();
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin());
	OutKey = Entry.Key; OutWritten = Canonical.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPlanningProgramVisibility(FRuntimeOwner Owner, std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionPlanningOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->bPerceptionRecording && !State->Admission.Observe().bReplay) || Lifecycle != ERuntimeLifecycle::Stopped)
	{ return ERuntimeStatus::InvalidTransition; }
	if (RuntimeActionsWire::Overlap(std::as_bytes(Values), RuntimeActionsWire::Bytes(OutCount))) { return ERuntimeStatus::InvalidConfiguration; }
	if (State->bPlanningProgramVisibilityFailure) { return ERuntimeStatus::InvalidReplay; }
	if (Values.size() < State->PlanningProgramVisibility.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(State->PlanningProgramVisibility.begin(), State->PlanningProgramVisibility.end(), Values.begin());
	OutCount = State->PlanningProgramVisibility.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPlans(FRuntimeOwner Owner, std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionPlanningOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Planning) { return ERuntimeStatus::NotPrepared; }
	if (Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (RuntimeActionsWire::Overlap(std::as_bytes(Values), RuntimeActionsWire::Bytes(OutCount))) { return ERuntimeStatus::InvalidConfiguration; }
	return State->Planning->CopyPlans(Values, OutCount);
}
}
