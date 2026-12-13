#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionFoliageOperation
{
public:
	explicit FPerceptionFoliageOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionFoliageOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
void FInstanceState::CaptureFoliageVisibility(std::uint64_t Tick) noexcept
{
	if (Admission.Observe().bReplay)
	{
		while (FoliageVisibilityCursor < FoliageVisibility.size() && FoliageVisibility[FoliageVisibilityCursor].Tick <= Tick)
		{
			FoliageVisiblePrefix = FoliageVisibility[FoliageVisibilityCursor++].PublishedPrefix;
		}
	}
	else if (Foliage)
	{
		const auto Prefix = Foliage->PublishedCount();
		if (bPerceptionRecording && Prefix != FoliageVisiblePrefix)
		{
			if (FoliageVisibility.size() == FoliageVisibility.capacity()) { bFoliageVisibilityFailure = true; }
			else { FoliageVisibility.push_back({Tick, Prefix}); }
		}
		FoliageVisiblePrefix = Prefix;
	}
	if (Vision) { Vision->SetSceneVisibility(FoliageVisiblePrefix); }
}
ERuntimeStatus FRuntimeInstance::AcquireFoliagePublisher(FRuntimeOwner Owner, FRuntimeFoliagePublisher& Out) noexcept
{
	FPerceptionFoliageOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Foliage) { return ERuntimeStatus::NotPrepared; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	Out = FRuntimeFoliageCatalogState::MakePublisher(State->Foliage);
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPerceptionScene(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept
{
	FPerceptionFoliageOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Foliage || (!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(OutKey), RuntimeReplayOutput::Bytes(OutWritten)}))
	{ return ERuntimeStatus::InvalidConfiguration; }
	FRuntimeFoliageCatalogEntryView Entry;
	if (State->Foliage->ReadEntry(Index, State->Foliage->PublishedCount(), Entry) != EFoliageSceneStatus::Ready) { return ERuntimeStatus::UnknownRequest; }
	const auto Context = Entry.Lease.GetContext();
	const auto Canonical = Context->GetBytes();
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin());
	OutKey = Entry.Key; OutWritten = Canonical.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPerceptionSceneVisibility(FRuntimeOwner Owner, std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept
{
	FPerceptionFoliageOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if ((!State->bPerceptionRecording && !State->bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({std::as_bytes(Values), RuntimeReplayOutput::Bytes(OutCount)})) { return ERuntimeStatus::InvalidConfiguration; }
	if (State->bFoliageVisibilityFailure) { return ERuntimeStatus::InvalidReplay; }
	if (Values.size() < State->FoliageVisibility.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(State->FoliageVisibility.begin(), State->FoliageVisibility.end(), Values.begin());
	OutCount = State->FoliageVisibility.size();
	return ERuntimeStatus::Ready;
}
}
