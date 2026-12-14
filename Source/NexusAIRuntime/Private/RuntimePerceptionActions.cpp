#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeActionsWire.h"
#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionActionsOperation
{
public:
	explicit FPerceptionActionsOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionActionsOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
void FInstanceState::CaptureHfsmProgramVisibility(std::uint64_t Tick) noexcept
{
	if (Admission.Observe().bReplay)
	{
		while (HfsmProgramVisibilityCursor < HfsmProgramVisibility.size() && HfsmProgramVisibility[HfsmProgramVisibilityCursor].Tick <= Tick)
		{
			HfsmProgramVisiblePrefix = HfsmProgramVisibility[HfsmProgramVisibilityCursor++].PublishedPrefix;
		}
	}
	else if (HfsmPrograms)
	{
		const auto Prefix = HfsmPrograms->PublishedCount();
		if (bPerceptionRecording && Prefix != HfsmProgramVisiblePrefix)
		{
			if (HfsmProgramVisibility.size() == HfsmProgramVisibility.capacity()) { bHfsmProgramVisibilityFailure = true; }
			else { HfsmProgramVisibility.push_back({Tick, Prefix}); }
		}
		HfsmProgramVisiblePrefix = Prefix;
	}
	if (Actions) { Actions->SetVisiblePrefix(HfsmProgramVisiblePrefix); }
}
ERuntimeStatus FRuntimeInstance::AcquireHfsmProgramPublisher(FRuntimeOwner Owner, FHfsmProgramPublisher& Out) noexcept
{
	FPerceptionActionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->HfsmPrograms) { return ERuntimeStatus::NotPrepared; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	Out = FRuntimeHfsmProgramCatalogState::MakePublisher(State->HfsmPrograms); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyHfsmProgramRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FPerceptionActionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->HfsmPrograms || (!State->bPerceptionRecording && !State->Admission.Observe().bReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(OutKey))
		|| RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(OutWritten))
		|| RuntimeActionsWire::Overlap(RuntimeActionsWire::Bytes(OutKey), RuntimeActionsWire::Bytes(OutWritten))) { return ERuntimeStatus::InvalidConfiguration; }
	FRuntimeHfsmProgramCatalogEntryView Entry;
	if (State->HfsmPrograms->ReadEntry(Index, State->HfsmPrograms->PublishedCount(), Entry) != EHfsmProgramPublicationStatus::Ready) { return ERuntimeStatus::UnknownRequest; }
	const auto Canonical = Entry.Lease->GetCanonicalBytes();
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin()); OutKey = Entry.Key; OutWritten = Canonical.size(); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyHfsmProgramVisibility(FRuntimeOwner Owner, std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionActionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->bPerceptionRecording && !State->Admission.Observe().bReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (RuntimeActionsWire::Overlap(std::as_bytes(Values), RuntimeActionsWire::Bytes(OutCount))) { return ERuntimeStatus::InvalidConfiguration; }
	if (State->bHfsmProgramVisibilityFailure) { return ERuntimeStatus::InvalidReplay; }
	if (Values.size() < State->HfsmProgramVisibility.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(State->HfsmProgramVisibility.begin(), State->HfsmProgramVisibility.end(), Values.begin()); OutCount = State->HfsmProgramVisibility.size(); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyActionIntentionJournal(FRuntimeOwner Owner, std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionActionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Actions) { return ERuntimeStatus::NotPrepared; }
	if (Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	return State->Actions->CopyIntentionJournal(Values, OutCount);
}
}
