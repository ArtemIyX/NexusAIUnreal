#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionNavigationOperation
{
public:
	explicit FPerceptionNavigationOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionNavigationOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
void FInstanceState::CaptureBeliefNavigationVisibility(std::uint64_t Tick) noexcept
{
	if (Admission.Observe().bReplay)
	{
		while (NavigationVisibilityCursor < NavigationVisibility.size() && NavigationVisibility[NavigationVisibilityCursor].Tick <= Tick)
		{
			NavigationVisiblePrefix = NavigationVisibility[NavigationVisibilityCursor++].PublishedPrefix;
		}
	}
	else if (BeliefNavigation)
	{
		const auto Prefix = BeliefNavigation->PublishedCount();
		if (bPerceptionRecording && Prefix != NavigationVisiblePrefix)
		{
			if (NavigationVisibility.size() == NavigationVisibility.capacity()) { bNavigationVisibilityFailure = true; }
			else { NavigationVisibility.push_back({Tick, Prefix}); }
		}
		NavigationVisiblePrefix = Prefix;
	}
	if (Cognition) { Cognition->SetNavigationVisibility(NavigationVisiblePrefix); }
}
ERuntimeStatus FRuntimeInstance::AcquireBeliefNavigationPublisher(FRuntimeOwner Owner, FBeliefNavigationPublisher& Out) noexcept
{
	FPerceptionNavigationOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->BeliefNavigation) { return ERuntimeStatus::NotPrepared; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	Out = FRuntimeBeliefNavigationCatalogState::MakePublisher(State->BeliefNavigation); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPerceptionNavigationRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FPerceptionNavigationOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->BeliefNavigation || (!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten)}))
	{ return ERuntimeStatus::InvalidConfiguration; }
	FRuntimeBeliefNavigationCatalogEntryView Entry;
	if (State->BeliefNavigation->ReadEntry(Index, State->BeliefNavigation->PublishedCount(), Entry) != EBeliefNavigationPublicationStatus::Ready) { return ERuntimeStatus::UnknownRequest; }
	const auto Canonical = Entry.Lease->GetCanonicalBytes();
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin()); OutKey = Entry.Key; OutWritten = Canonical.size(); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPerceptionNavigationVisibility(FRuntimeOwner Owner, std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionNavigationOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({std::as_bytes(Values), RuntimeReplayOutput::Bytes(OutCount)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (State->bNavigationVisibilityFailure) { return ERuntimeStatus::InvalidReplay; }
	if (Values.size() < State->NavigationVisibility.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(State->NavigationVisibility.begin(), State->NavigationVisibility.end(), Values.begin()); OutCount = State->NavigationVisibility.size(); return ERuntimeStatus::Ready;
}
}
