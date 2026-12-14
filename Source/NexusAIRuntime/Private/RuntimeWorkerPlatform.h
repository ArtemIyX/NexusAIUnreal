#pragma once

#include "AIRuntime/RuntimeWorkerTypes.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <cstdint>

namespace Nexus::AIRuntime
{
using FWorkerThreadEntry = void(*)(void*) noexcept;
struct FWorkerPlatformState;

// One worker waits; Signal may overlap wait/join. Prepare/start/join/destruction are serialized.
// CloseSignal marks ingress closed; native wake storage remains alive until quiescent destruction.
// External destruction joins. Self-thread final destruction detaches/releases its native handle:
// the native thunk copies Entry/Context before entry and never touches state after entry returns.
class FWorkerPlatform final
{
public:
	FWorkerPlatform() noexcept;
	~FWorkerPlatform() noexcept;
	FWorkerPlatform(const FWorkerPlatform&) = delete;
	FWorkerPlatform& operator=(const FWorkerPlatform&) = delete;
	[[nodiscard]] ERuntimeWorkerStatus Prepare() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Start(FWorkerThreadEntry Entry, void* Context) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Signal() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus WaitUntil(std::uint64_t DeadlineNanoseconds) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus WaitIndefinitely() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Join() noexcept;
	[[nodiscard]] bool IsCurrentThread() const noexcept;
	void CloseSignal() noexcept;
	[[nodiscard]] static ERuntimeWorkerStatus ReadNowNanoseconds(std::uint64_t& Out) noexcept;
	static void Yield() noexcept;
private:
	RuntimeSupport::TUnique<FWorkerPlatformState> State;
};

inline constexpr std::uint64_t MaxNativeWaitNanoseconds = 100'000'000;

// Private deterministic fault injection: bit flags only, no execution callbacks.
// Join consumes its bit on a native join attempt; other fault bits persist until SetFailures replaces them.
// Native resource counts measure owned OS resources, excluding allocator metadata.
namespace Tests
{
enum class EWorkerPlatformFault : std::uint32_t
{
	SignalResource = 1U << 0,
	MutexResource = 1U << 1,
	ConditionAttributes = 1U << 2,
	MonotonicCondition = 1U << 3,
	ConditionResource = 1U << 4,
	ThreadStart = 1U << 5,
	Signal = 1U << 6,
	Wait = 1U << 7,
	Clock = 1U << 8,
	Join = 1U << 9
};
struct FWorkerPlatformResources
{
	std::uint32_t Signals = 0;
	std::uint32_t Threads = 0;
	bool operator==(const FWorkerPlatformResources&) const = default;
};
struct FWorkerPlatformWaits
{
	std::uint64_t Wakes = 0;
	std::uint64_t Timeouts = 0;
};
struct FWorkerPlatformTestAccess
{
	[[nodiscard]] static std::uint32_t SetFailures(std::uint32_t Mask) noexcept;
	[[nodiscard]] static FWorkerPlatformResources ReadResources() noexcept;
	[[nodiscard]] static FWorkerPlatformWaits ReadWaits() noexcept;
};
}
}
