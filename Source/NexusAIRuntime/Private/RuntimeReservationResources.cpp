#include "AIRuntime/RuntimeReservationResources.h"
#include <algorithm>
#include <array>
#include <limits>

namespace Nexus::AIRuntime
{
namespace RuntimeResourceCanonical
{
constexpr std::size_t HeaderBytes = 32, RowBytes = 16;
constexpr std::uint32_t Magic = 0x52534341;
constexpr std::uint32_t MaxResources = 128, MaxTotalSlots = 512, MaxSlotsPerResource = 8;
constexpr std::size_t MaxPreparedBytes = 64 * 1024;
bool ValidLimits(const FRuntimeReservationResourceLimits& Limits) noexcept
{
	return Limits.MaxResources && Limits.MaxResources <= MaxResources && Limits.MaxTotalSlots && Limits.MaxTotalSlots <= MaxTotalSlots &&
		   Limits.MaxSlotsPerResource && Limits.MaxSlotsPerResource <= MaxSlotsPerResource && Limits.MaxPreparedBytes &&
		   Limits.MaxPreparedBytes <= MaxPreparedBytes;
}
bool Overlaps(const void* A, std::size_t ABytes, const void* B, std::size_t BBytes) noexcept
{
	if (!ABytes || !BBytes)
	{
		return false;
	}
	const auto AStart = reinterpret_cast<std::uintptr_t>(A), BStart = reinterpret_cast<std::uintptr_t>(B);
	return AStart <= BStart ? BStart - AStart < ABytes : AStart - BStart < BBytes;
}
bool Less(const Reservations::FReservationResourceDefinition& A, const Reservations::FReservationResourceDefinition& B) noexcept
{
	return A.Key.Kind < B.Key.Kind || (A.Key.Kind == B.Key.Kind && A.Key.Id < B.Key.Id);
}
void Put(std::span<std::byte> Bytes, std::size_t& Position, std::uint64_t Value, std::size_t Count) noexcept
{
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Bytes[Position++] = std::byte(Value >> (Index * 8));
	}
}
std::uint64_t Get(std::span<const std::byte> Bytes, std::size_t& Position, std::size_t Count) noexcept
{
	std::uint64_t Value = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Value |= std::uint64_t(std::to_integer<unsigned char>(Bytes[Position++])) << (Index * 8);
	}
	return Value;
}
} // namespace RuntimeResourceCanonical
FRuntimeReservationResources::~FRuntimeReservationResources() noexcept = default;
ERuntimeReservationResourceStatus FRuntimeReservationResources::Measure(std::span<const Reservations::FReservationResourceDefinition> Input,
																		const FRuntimeReservationResourceLimits& Limits,
																		FRuntimeReservationResourceCapacity& Out) noexcept
{
	if (!RuntimeResourceCanonical::ValidLimits(Limits))
	{
		return ERuntimeReservationResourceStatus::InvalidConfiguration;
	}
	if (Input.size() > Limits.MaxResources)
	{
		return ERuntimeReservationResourceStatus::CapacityExceeded;
	}
	if (RuntimeResourceCanonical::Overlaps(Input.data(), Input.size_bytes(), &Out, sizeof(Out)))
	{
		return ERuntimeReservationResourceStatus::InvalidInput;
	}
	std::uint32_t Slots = 0;
	for (std::size_t Index = 0; Index < Input.size(); ++Index)
	{
		const auto& Definition = Input[Index];
		if (!Definition.Key.Kind || !Definition.Key.Id || !Definition.Capacity || Definition.Capacity > Limits.MaxSlotsPerResource)
		{
			return ERuntimeReservationResourceStatus::InvalidInput;
		}
		if (Definition.Capacity > Limits.MaxTotalSlots - Slots)
		{
			return ERuntimeReservationResourceStatus::CapacityExceeded;
		}
		Slots += Definition.Capacity;
		for (std::size_t Prior = 0; Prior < Index; ++Prior)
		{
			if (Input[Prior].Key == Definition.Key)
			{
				return ERuntimeReservationResourceStatus::InvalidInput;
			}
		}
	}
	FRuntimeReservationResourceCapacity Capacity;
	Capacity.CanonicalBytes = RuntimeResourceCanonical::HeaderBytes + Input.size() * RuntimeResourceCanonical::RowBytes;
	Capacity.ReservedBytes = RuntimeSupport::SharedAllocationSize<FRuntimeReservationResources>() +
							 Input.size() * sizeof(Reservations::FReservationResourceDefinition) + Capacity.CanonicalBytes;
	if (Capacity.ReservedBytes > Limits.MaxPreparedBytes ||
		Capacity.ReservedBytes > static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)()))
	{
		return ERuntimeReservationResourceStatus::CapacityExceeded;
	}
	Capacity.ColdPeakBytes = Capacity.ReservedBytes;
	Capacity.AllocationCount = 2 + !Input.empty();
	Out = Capacity;
	return ERuntimeReservationResourceStatus::Ready;
}
ERuntimeReservationResourceStatus FRuntimeReservationResources::Prepare(std::span<const Reservations::FReservationResourceDefinition> Input,
																		const FRuntimeReservationResourceLimits& Limits,
																		FRuntimeReservationResourcesLease& Out) noexcept
{
	FRuntimeReservationResourceCapacity Capacity;
	const auto Status = Measure(Input, Limits, Capacity);
	if (Status != ERuntimeReservationResourceStatus::Ready)
	{
		return Status;
	}
	if (RuntimeResourceCanonical::Overlaps(Input.data(), Input.size_bytes(), &Out, sizeof(Out)))
	{
		return ERuntimeReservationResourceStatus::InvalidInput;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeReservationResources>(FConstructionToken{});
	if (!Candidate || (!Input.empty() && !Candidate->Definitions.TryAssign(Input.begin(), Input.end())) ||
		!Candidate->Canonical.TryResize(Capacity.CanonicalBytes))
	{
		return ERuntimeReservationResourceStatus::AllocationFailure;
	}
	if (!Candidate->Definitions.empty())
	{
		std::sort(Candidate->Definitions.begin(), Candidate->Definitions.end(), RuntimeResourceCanonical::Less);
	}
	for (const auto& Definition : Candidate->Definitions)
	{
		Candidate->SlotCount += Definition.Capacity;
	}
	Candidate->RetainedBytes = Capacity.ReservedBytes;
	std::size_t Position = 0;
	auto Bytes = std::span{Candidate->Canonical};
	using namespace RuntimeResourceCanonical;
	Put(Bytes, Position, Magic, 4);
	Put(Bytes, Position, 1, 2);
	Put(Bytes, Position, 0, 2);
	Put(Bytes, Position, Capacity.CanonicalBytes, 4);
	Put(Bytes, Position, Input.size(), 4);
	Put(Bytes, Position, Candidate->SlotCount, 4);
	Put(Bytes, Position, 0, 8);
	Put(Bytes, Position, 0, 4);
	for (const auto& Definition : Candidate->Definitions)
	{
		Put(Bytes, Position, Definition.Key.Kind, 2);
		Put(Bytes, Position, Definition.Key.Id, 8);
		Put(Bytes, Position, Definition.Capacity, 4);
		Put(Bytes, Position, 0, 2);
	}
	Out = std::move(Candidate);
	return ERuntimeReservationResourceStatus::Ready;
}
ERuntimeReservationResourceStatus FRuntimeReservationResources::Decode(std::span<const std::byte> Bytes,
																	   const FRuntimeReservationResourceLimits& Limits,
																	   FRuntimeReservationResourcesLease& Out) noexcept
{
	using namespace RuntimeResourceCanonical;
	if (!ValidLimits(Limits))
	{
		return ERuntimeReservationResourceStatus::InvalidConfiguration;
	}
	if (Overlaps(Bytes.data(), Bytes.size(), &Out, sizeof(Out)))
	{
		return ERuntimeReservationResourceStatus::InvalidInput;
	}
	if (Bytes.size() < HeaderBytes)
	{
		return ERuntimeReservationResourceStatus::CorruptData;
	}
	std::size_t Position = 0;
	if (Get(Bytes, Position, 4) != Magic)
	{
		return ERuntimeReservationResourceStatus::CorruptData;
	}
	if (Get(Bytes, Position, 2) != 1)
	{
		return ERuntimeReservationResourceStatus::UnsupportedVersion;
	}
	if (Get(Bytes, Position, 2))
	{
		return ERuntimeReservationResourceStatus::CorruptData;
	}
	const auto Size = Get(Bytes, Position, 4), Count = Get(Bytes, Position, 4), Slots = Get(Bytes, Position, 4);
	if (Get(Bytes, Position, 8) || Get(Bytes, Position, 4) || Count > MaxResources || Size != Bytes.size() ||
		Size != HeaderBytes + Count * RowBytes)
	{
		return ERuntimeReservationResourceStatus::CorruptData;
	}
	std::array<Reservations::FReservationResourceDefinition, MaxResources> Definitions;
	std::uint32_t Total = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		auto& Definition = Definitions[Index];
		Definition.Key.Kind = static_cast<std::uint16_t>(Get(Bytes, Position, 2));
		Definition.Key.Id = Get(Bytes, Position, 8);
		Definition.Capacity = static_cast<std::uint32_t>(Get(Bytes, Position, 4));
		if (Get(Bytes, Position, 2) || !Definition.Key.Kind || !Definition.Key.Id || !Definition.Capacity ||
			Definition.Capacity > MaxSlotsPerResource || Definition.Capacity > MaxTotalSlots - Total ||
			(Index && !Less(Definitions[Index - 1], Definition)))
		{
			return ERuntimeReservationResourceStatus::CorruptData;
		}
		Total += Definition.Capacity;
	}
	if (Total != Slots)
	{
		return ERuntimeReservationResourceStatus::CorruptData;
	}
	return Prepare(std::span{Definitions}.first(Count), Limits, Out);
}
} // namespace Nexus::AIRuntime
