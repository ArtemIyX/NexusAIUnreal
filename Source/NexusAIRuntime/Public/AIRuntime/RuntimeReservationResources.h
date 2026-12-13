#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "Reservations/Data/Structs/ReservationResourceDefinition.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::AIRuntime
{
struct FRuntimeReservationResourceLimits
{
	std::uint32_t MaxResources = 128, MaxTotalSlots = 512, MaxSlotsPerResource = 8;
	std::size_t MaxPreparedBytes = 64 * 1024;
};
struct FRuntimeReservationResourceCapacity
{
	std::size_t ReservedBytes = 0, CanonicalBytes = 0, ColdPeakBytes = 0, AllocationCount = 0;
};
enum class ERuntimeReservationResourceStatus : std::uint8_t
{
	Ready, InvalidConfiguration, InvalidInput, CapacityExceeded, AllocationFailure, UnsupportedVersion, CorruptData
};
class FRuntimeReservationResources;
using FRuntimeReservationResourcesLease = RuntimeSupport::TShared<const FRuntimeReservationResources>;
class NEXUSAIRUNTIME_API FRuntimeReservationResources final
{
	struct FConstructionToken { private: friend class FRuntimeReservationResources; FConstructionToken() noexcept = default; };
public:
	explicit FRuntimeReservationResources(FConstructionToken) noexcept {}
	~FRuntimeReservationResources() noexcept;
	[[nodiscard]] static ERuntimeReservationResourceStatus Measure(std::span<const Reservations::FReservationResourceDefinition>, const FRuntimeReservationResourceLimits&, FRuntimeReservationResourceCapacity&) noexcept;
	[[nodiscard]] static ERuntimeReservationResourceStatus Prepare(std::span<const Reservations::FReservationResourceDefinition>, const FRuntimeReservationResourceLimits&, FRuntimeReservationResourcesLease&) noexcept;
	[[nodiscard]] static ERuntimeReservationResourceStatus Decode(std::span<const std::byte>, const FRuntimeReservationResourceLimits&, FRuntimeReservationResourcesLease&) noexcept;
	[[nodiscard]] std::span<const Reservations::FReservationResourceDefinition> GetDefinitions() const noexcept { return Definitions; }
	[[nodiscard]] std::span<const std::byte> GetCanonicalBytes() const noexcept { return Canonical; }
	[[nodiscard]] std::size_t GetRetainedBytes() const noexcept { return RetainedBytes; }
	[[nodiscard]] std::uint32_t GetSlotCount() const noexcept { return SlotCount; }
private:
	RuntimeSupport::FBuffer<Reservations::FReservationResourceDefinition> Definitions;
	RuntimeSupport::FBuffer<std::byte> Canonical;
	std::size_t RetainedBytes = 0;
	std::uint32_t SlotCount = 0;
};
}
