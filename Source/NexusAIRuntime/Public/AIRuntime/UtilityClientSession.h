#pragma once

#include "AIRuntime/UtilityClientTypes.h"

#include <array>
#include <atomic>

namespace Nexus::Utility
{
struct FUtilityClientState;
namespace Tests { struct FUtilityClientTestAccess; }

// One serialized I/O role, callable from any external thread. Ordinary overlap returns Busy.
// Retirement only marks a generation-checked mailbox and remains available during other operations.
// Prepare and destruction require callers quiescent; no engine object, callback or simulation owner is retained.
class NEXUSAIRUNTIME_API FUtilityClientSession final
{
public:
	FUtilityClientSession() noexcept;
	~FUtilityClientSession() noexcept;
	FUtilityClientSession(const FUtilityClientSession&) = delete;
	FUtilityClientSession& operator=(const FUtilityClientSession&) = delete;

	[[nodiscard]] static FUtilityClientResult Measure(const FUtilityClientConfig& Config, std::uint64_t& OutBytes) noexcept;
	// Roles must be freshly opened and unsubmitted; identity descriptions do not prove queue emptiness.
	[[nodiscard]] FUtilityClientResult Prepare(const FUtilityClientConfig& Config, FUtilityClientPorts&& Ports,
		AIRuntime::FUtilityRevisionPublisher&& Publisher) noexcept;
	[[nodiscard]] FUtilityClientResult TryRegister(FUtilityClientRegistration Registration, FUtilityClientToken& Out) noexcept;
	[[nodiscard]] FUtilityClientResult TrySelectProfile(FUtilityClientToken Token, FUtilityRuntimeProfileLease Profile) noexcept;
	[[nodiscard]] FUtilityClientResult TrySetFacts(FUtilityClientToken Token, std::span<const FUtilityFactSample> Facts, bool bWake = false) noexcept;
	[[nodiscard]] FUtilityClientResult TrySetTargets(FUtilityClientToken Token, std::uint64_t Sequence, std::span<const FUtilityTargetSample> Targets) noexcept;
	[[nodiscard]] FUtilityClientResult TryWake(FUtilityClientToken Token) noexcept;
	[[nodiscard]] FUtilityClientResult TryComplete(FUtilityClientToken Token) noexcept;
	[[nodiscard]] FUtilityClientResult TrySetFar(FUtilityClientToken Token, bool bFar) noexcept;
	[[nodiscard]] FUtilityClientResult RequestRetire(FUtilityClientToken Token) noexcept;
	[[nodiscard]] FUtilityClientResult Pump(FUtilityClientPumpLimits Limits, FUtilityClientProgress& Out) noexcept;
	[[nodiscard]] FUtilityClientResult ReadMirror(FUtilityClientToken Token, FUtilityClientMirror& Out) const noexcept;
	[[nodiscard]] FUtilityClientResult TryArmCapture(FUtilityClientToken Token, std::uint64_t& OutLocalGeneration) noexcept;
	[[nodiscard]] FUtilityClientResult ReadCaptureState(FUtilityClientToken Token, FUtilityClientCaptureState& Out) const noexcept;
	// Cold decoding may allocate a bounded scalar profile; Pump never does.
	[[nodiscard]] FUtilityClientResult CopyCapture(FUtilityClientToken Token, AIRuntime::FUtilityCaptureArtifact& Out) noexcept;
	[[nodiscard]] FUtilityClientResult TryReleaseCapture(FUtilityClientToken Token) noexcept;
	// Accepts immediate closure without waiting for an active operation; storage cleanup may be deferred.
	[[nodiscard]] FUtilityClientResult Close() noexcept;

private:
	friend struct Tests::FUtilityClientTestAccess;
	[[nodiscard]] FUtilityClientResult Queue(FUtilityClientToken Token, AIRuntime::FUtilityCommandView Command, FUtilityRuntimeProfileLease Profile = {}) noexcept;
	RuntimeSupport::TUnique<FUtilityClientState> State;
	const std::uint64_t Identity;
	std::uint64_t NextGeneration = 1;
	std::uint64_t NextOperation = 1;
	std::array<std::atomic_uint64_t, MaxUtilityClientAgents> Mailboxes{};
	std::atomic_bool CloseRequested{false};
	mutable std::atomic_flag Gate = ATOMIC_FLAG_INIT;
};
}
