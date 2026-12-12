#pragma once

#include "CoreTypes.h"
#include "Runtime/UnrealRuntimeHost.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
enum class EUnrealRuntimeHostFault : std::uint32_t
{
	RunStateAllocation = 1U << 0,
	WakeResource = 1U << 1,
	RunnableAllocation = 1U << 2,
	ThreadCreate = 1U << 3,
	Clock = 1U << 4,
	Wait = 1U << 5,
	Signal = 1U << 6,
	UnsupportedThreading = 1U << 7
};
struct FUnrealRuntimeHostResources
{
	std::uint32_t States = 0;
	std::uint32_t Events = 0;
	std::uint32_t Runnables = 0;
	std::uint32_t Threads = 0;
	bool operator==(const FUnrealRuntimeHostResources&) const = default;
};
class NEXUSAI_API FUnrealRuntimeHostPin final
{
public:
	FUnrealRuntimeHostPin() noexcept = default;
	~FUnrealRuntimeHostPin() noexcept;
	FUnrealRuntimeHostPin(FUnrealRuntimeHostPin&&) noexcept;
	FUnrealRuntimeHostPin& operator=(FUnrealRuntimeHostPin&&) noexcept;
	FUnrealRuntimeHostPin(const FUnrealRuntimeHostPin&) = delete;
	FUnrealRuntimeHostPin& operator=(const FUnrealRuntimeHostPin&) = delete;
	void Reset() noexcept;
private:
	friend struct FUnrealRuntimeHostTestAccess;
	RuntimeSupport::TShared<FUnrealRuntimeRunState> State;
};
struct NEXUSAI_API FUnrealRuntimeHostTestAccess
{
	[[nodiscard]] static std::uint32_t SetFailures(std::uint32_t Mask) noexcept;
	[[nodiscard]] static FUnrealRuntimeHostResources ReadResources() noexcept;
	[[nodiscard]] static bool ControllerHeld(const FUnrealRuntimeHost& Host) noexcept;
	[[nodiscard]] static ERuntimeWorkerStatus RetainRunState(const FUnrealRuntimeHost& Host, FUnrealRuntimeHostPin& Out) noexcept;
};
}
#endif
