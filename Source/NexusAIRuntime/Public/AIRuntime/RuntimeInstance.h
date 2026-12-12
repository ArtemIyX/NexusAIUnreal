#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeConfig.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <atomic>

namespace Nexus::AIRuntime
{
struct FInstanceState;

// Calls may come from any thread. Overlap returns Busy; a host must stop and join all callers before destruction.
class NEXUSAIRUNTIME_API FRuntimeInstance
{
public:
	FRuntimeInstance() noexcept;
	~FRuntimeInstance() noexcept;

	FRuntimeInstance(const FRuntimeInstance&) = delete;
	FRuntimeInstance& operator=(const FRuntimeInstance&) = delete;
	FRuntimeInstance(FRuntimeInstance&&) = delete;
	FRuntimeInstance& operator=(FRuntimeInstance&&) = delete;

	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config) noexcept;
	[[nodiscard]] ERuntimeStatus Start(FRuntimeOwner& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] ERuntimeStatus Advance(FRuntimeOwner Owner, double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Pause(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus Resume(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus Stop() noexcept;
	[[nodiscard]] ERuntimeStatus Reset() noexcept;
	[[nodiscard]] ERuntimeStatus TryObserve(FRuntimeObservation& Out) const noexcept;

private:
	[[nodiscard]] bool HasOwner(FRuntimeOwner Owner) const noexcept;

	RuntimeSupport::TUnique<FInstanceState> State;
	const std::uint64_t Identity;
	std::uint64_t Epoch = 0;
	ERuntimeLifecycle Lifecycle = ERuntimeLifecycle::Unprepared;
	mutable std::atomic_flag Operation = ATOMIC_FLAG_INIT;
};
}
