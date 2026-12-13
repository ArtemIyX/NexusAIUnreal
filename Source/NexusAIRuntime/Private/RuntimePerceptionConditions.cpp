#include "RuntimePerceptionConditions.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionConditionsOperation
{
public:
	explicit FPerceptionConditionsOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionConditionsOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
void FInstanceState::CaptureConditionBundleVisibility(std::uint64_t Tick) noexcept
{
	if (Admission.Observe().bReplay)
	{
		while (ConditionBundleVisibilityCursor < ConditionBundleVisibility.size() && ConditionBundleVisibility[ConditionBundleVisibilityCursor].Tick <= Tick)
		{
			ConditionBundleVisiblePrefix = ConditionBundleVisibility[ConditionBundleVisibilityCursor++].PublishedPrefix;
		}
	}
	else if (ConditionBundles)
	{
		const auto Prefix = ConditionBundles->PublishedCount();
		if (bPerceptionRecording && Prefix != ConditionBundleVisiblePrefix)
		{
			if (ConditionBundleVisibility.size() == ConditionBundleVisibility.capacity()) { bConditionBundleVisibilityFailure = true; }
			else { ConditionBundleVisibility.push_back({Tick, Prefix}); }
		}
		ConditionBundleVisiblePrefix = Prefix;
	}
	if (Blackboard) { Blackboard->SetVisiblePrefix(ConditionBundleVisiblePrefix); }
}
ERuntimeStatus FRuntimeInstance::AcquireConditionBundlePublisher(FRuntimeOwner Owner, FConditionBundlePublisher& Out) noexcept
{
	FPerceptionConditionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->ConditionBundles) { return ERuntimeStatus::NotPrepared; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	Out = FRuntimeConditionBundleCatalogState::MakePublisher(State->ConditionBundles); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyConditionBundleRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FPerceptionConditionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->ConditionBundles || (!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten)}))
	{ return ERuntimeStatus::InvalidConfiguration; }
	FRuntimeConditionBundleCatalogEntryView Entry;
	if (State->ConditionBundles->ReadEntry(Index, State->ConditionBundles->PublishedCount(), Entry) != EConditionBundlePublicationStatus::Ready) { return ERuntimeStatus::UnknownRequest; }
	const auto Canonical = Entry.Lease->GetCanonicalBytes();
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin()); OutKey = Entry.Key; OutWritten = Canonical.size(); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyConditionBundleVisibility(FRuntimeOwner Owner, std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionConditionsOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({std::as_bytes(Values), RuntimeReplayOutput::Bytes(OutCount)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (State->bConditionBundleVisibilityFailure) { return ERuntimeStatus::InvalidReplay; }
	if (Values.size() < State->ConditionBundleVisibility.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(State->ConditionBundleVisibility.begin(), State->ConditionBundleVisibility.end(), Values.begin()); OutCount = State->ConditionBundleVisibility.size(); return ERuntimeStatus::Ready;
}
ERuntimeStatus ApplyRuntimeBlackboardProjections(FStageContext& Context, FRuntimeBlackboardState& State,
	const FRuntimeBlackboardBindingsLease& Bindings) noexcept
{
	return Context.State.BlackboardProjection.Apply(Context, State, Bindings);
}
}
