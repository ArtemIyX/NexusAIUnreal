#pragma once

#include "Beliefs/BeliefNavigationSnapshot.h"
#include "Perception/Beliefs/BeliefRecastStatus.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "HAL/Platform.h"

class UWorld;

namespace Nexus::Perception
{
class FBeliefRecastStorage;
struct FBeliefRecastRequest;

// Create, capture, acquire and destroy this native extractor on the game thread.
// Acquired concrete snapshots own copied portable data and can be queried or released on any thread.
class NEXUSAI_API FRecastBeliefNavigation final
{
public:
	FRecastBeliefNavigation() noexcept;
	~FRecastBeliefNavigation();
	FRecastBeliefNavigation(const FRecastBeliefNavigation&) = delete;
	FRecastBeliefNavigation& operator=(const FRecastBeliefNavigation&) = delete;

	// Rebuild notifications, level streaming, and replaced node references fence acquisition.
	// Request a new revision after any manual native chunk edits as well.
	// Request-only conservative candidate upper bound, not an exact topology measurement.
	// Publish measures the extracted topology before allocating the pure snapshot.
	[[nodiscard]] static EBeliefRecastStatus MeasurePreparation(
		const FBeliefRecastRequest& Request, std::size_t& OutBytes) noexcept;
	[[nodiscard]] EBeliefRecastStatus Publish(const FBeliefRecastRequest& Request) noexcept;
	[[nodiscard]] EBeliefRecastStatus Acquire(UWorld& World, std::uint64_t ExpectedRevision,
		Beliefs::FBeliefNavigationLease& Out) const noexcept;

private:
	RuntimeSupport::TUnique<FBeliefRecastStorage> Active;
};
}
