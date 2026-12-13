#pragma once

#include <cstdint>

namespace Nexus::AIRuntime
{
enum class ERuntimeStatus : std::uint8_t
{
	Ready,
	NotPrepared,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure,
	InvalidTransition,
	OwnerConflict,
	StaleOwner,
	Busy,
	GenerationExhausted,
	InvalidDelta,
	TickOverflow,
	CounterOverflow,
	UnknownStage,
	SchedulerFailure,
	Empty,
	UnknownRequest,
	AdmissionFailure,
	InvalidReplay,
	StageShutdownFailure,
	DuplicateAgent,
	StaleAgent,
	AgentCapacity,
	UtilityDisabled,
	UtilityFailure,
	StaleCapture,
	SpatialDisabled,
	SpatialFailure,
	StaleSpatialTile,
	StaleSpatialProvider,
	StaleSpatialPin,
	UnknownSpatialDispatch,
	SpatialQueriesDisabled,
	StaleSpatialQuery,
	FloatingPointEnvironmentFailure
};

struct FRuntimeStopDiagnostics
{
	std::uint32_t FailureCount = 0;
	std::uint64_t FirstStageId = 0;
	ERuntimeStatus FirstFailure = ERuntimeStatus::Ready;
	ERuntimeStatus AdmissionStatus = ERuntimeStatus::Ready;
	bool operator==(const FRuntimeStopDiagnostics&) const = default;
};

enum class ERuntimeLifecycle : std::uint8_t
{
	Unprepared,
	Prepared,
	Running,
	Stopped
};

class FRuntimeOwner
{
public:
	FRuntimeOwner() noexcept = default;
	bool operator==(const FRuntimeOwner&) const = default;

private:
	friend class FRuntimeInstance;

	FRuntimeOwner(std::uint64_t InInstance, std::uint64_t InEpoch, bool bInHost = false) noexcept
		: Instance(InInstance), Epoch(InEpoch), bHost(bInHost) {}

	std::uint64_t Instance = 0;
	std::uint64_t Epoch = 0;
	bool bHost = false;
};
}
