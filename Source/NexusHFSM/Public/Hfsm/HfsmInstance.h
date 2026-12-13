#pragma once

#include "Hfsm/Data/Enums/HfsmTaskStatus.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"

#include <array>
#include <optional>
#include <span>
#include "Hfsm/Data/Structs/HfsmPreparation.h"
#include "Hfsm/Data/Enums/HfsmStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::HFSM
{
class FHfsmProgram;
class FHfsmRuntime;

class FHfsmInstance
{
public:
	// Provision once before Start. Stop a running instance before destroying
	// it, its host context, or its program. Serialize operations per instance.
	NEXUSHFSM_API FHfsmInstance() noexcept;
	// Legacy convenience: allocation failure leaves empty storage; Start reports InsufficientStorage.
	NEXUSHFSM_API explicit FHfsmInstance(std::size_t BindingCapacity) noexcept;
	[[nodiscard]] static NEXUSHFSM_API EHfsmStatus MeasurePreparation(std::size_t BindingCapacity,
		std::size_t MaxBytes, FHfsmPreparationCapacity& Out) noexcept;
	[[nodiscard]] NEXUSHFSM_API EHfsmStatus Prepare(std::size_t BindingCapacity,
		std::size_t MaxBytes = FHfsmPreparationLimits::DefaultPreparedBytes) noexcept;

	// Copies execution state without callbacks or allocation; the source program and supplied host must outlive the copy.
	// Insufficient destination storage preserves all state. Self-copy only rebinds Host.
	[[nodiscard]] NEXUSHFSM_API EHfsmStatus CopyStateFrom(const FHfsmInstance& Source, void* Host) noexcept;

	NEXUSHFSM_API ~FHfsmInstance();
	FHfsmInstance(const FHfsmInstance&) = delete;
	FHfsmInstance& operator=(const FHfsmInstance&) = delete;

	[[nodiscard]] std::span<const FHfsmStateId> GetActivePath() const noexcept { return {ActivePath.data(), PathSize}; }

	// Slots outside the active path, including spare capacity, are Inactive.
	[[nodiscard]] std::span<const EHfsmTaskStatus> GetTaskStatuses() const noexcept { return {Statuses.data(), Statuses.size()}; }
	[[nodiscard]] NEXUSHFSM_API std::size_t GetStorageBytes() const noexcept;

	// A value (including zero) means the instance only needs stepping when one of these events arrives.
	[[nodiscard]] std::optional<FHfsmEventMask> GetParkedEventMask() const noexcept
	{
		return bIsParked ? std::optional<FHfsmEventMask>{ParkedEvents} : std::nullopt;
	}

private:
	friend class FHfsmRuntime;

	const FHfsmProgram* Program = nullptr;
	void* Host = nullptr;
	RuntimeSupport::FBuffer<EHfsmTaskStatus> Statuses;
	RuntimeSupport::FBuffer<FHfsmEventMask> WakeMasks;
	std::array<FHfsmStateId, FHfsmLimits::MaxDepth> ActivePath{};
	std::array<EHfsmTaskStatus, FHfsmLimits::MaxDepth> PendingCompletions{};
	std::array<bool, FHfsmLimits::MaxDepth> bHasCompleted{};
	std::size_t PathSize = 0;
	FHfsmEventMask ParkedEvents = 0;
	bool bIsParked = false;
	bool bHasActiveTransitions = false;
};
}
