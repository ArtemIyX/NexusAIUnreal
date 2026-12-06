#pragma once

#include "Hfsm/Data/Enums/HfsmTaskStatus.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace Nexus::HFSM
{
class FHfsmProgram;
class FHfsmRuntime;

class FHfsmInstance
{
public:
	// Provision once before Start. Stop a running instance before destroying
	// it, its host context, or its program. Serialize operations per instance.
	NEXUSHFSM_API explicit FHfsmInstance(std::size_t BindingCapacity = 0);
	NEXUSHFSM_API ~FHfsmInstance();
	FHfsmInstance(const FHfsmInstance&) = delete;
	FHfsmInstance& operator=(const FHfsmInstance&) = delete;

	[[nodiscard]] std::span<const FHfsmStateId> GetActivePath() const noexcept { return {ActivePath.data(), PathSize}; }

	// Slots outside the active path, including spare capacity, are Inactive.
	[[nodiscard]] std::span<const EHfsmTaskStatus> GetTaskStatuses() const noexcept { return Statuses; }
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
	std::vector<EHfsmTaskStatus> Statuses;
	std::vector<FHfsmEventMask> WakeMasks;
	std::array<FHfsmStateId, FHfsmLimits::MaxDepth> ActivePath{};
	std::array<EHfsmTaskStatus, FHfsmLimits::MaxDepth> PendingCompletions{};
	std::array<bool, FHfsmLimits::MaxDepth> bHasCompleted{};
	std::size_t PathSize = 0;
	FHfsmEventMask ParkedEvents = 0;
	bool bIsParked = false;
	bool bHasActiveTransitions = false;
};
}
