#include "AIRuntime/RuntimePlanningProtocol.h"
#include "RuntimePlanningWire.h"

namespace Nexus::AIRuntime
{
namespace RuntimePlanningProtocolDetail
{
template <typename T, typename F> ERuntimeStatus Encode(const T& Value, std::span<std::byte> Bytes,
	std::size_t& Out, std::size_t FixedBytes, F Serialize) noexcept
{
	using namespace RuntimePlanningWire;
	if (Overlap(Bytes, RuntimePlanningWire::Bytes(Value)) || Overlap(Bytes, RuntimePlanningWire::Bytes(Out)) ||
		Overlap(RuntimePlanningWire::Bytes(Value), RuntimePlanningWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FArchive Check;
	Check.bMeasure = true;
	auto Copy = Value;
	Serialize(Check, Copy);
	if (!Check.bGood)
	{
		return Check.bCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < FixedBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FArchive Write;
	Write.Destination = Bytes;
	Serialize(Write, Copy);
	Out = FixedBytes;
	return ERuntimeStatus::Ready;
}
template <typename T, typename F> ERuntimeStatus Decode(std::span<const std::byte> Bytes, T& Out,
	std::size_t FixedBytes, F Serialize) noexcept
{
	if (Bytes.size() != FixedBytes || RuntimePlanningWire::Overlap(Bytes, RuntimePlanningWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimePlanningWire::FArchive Read;
	Read.Source = Bytes;
	Read.bRead = true;
	T Candidate;
	Serialize(Read, Candidate);
	if (!Read.bGood || Read.Position != FixedBytes)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
ERuntimeStatus EncodePlanningCommand(const FRuntimePlanningCommand& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimePlanningProtocolDetail::Encode(Value, Bytes, Out, PlanningCommandBytes,
		[](RuntimePlanningWire::FArchive& Archive, auto& Copy) noexcept { Archive.Command(Copy); });
}
ERuntimeStatus DecodePlanningCommand(std::span<const std::byte> Bytes, FRuntimePlanningCommand& Out) noexcept
{
	return RuntimePlanningProtocolDetail::Decode(Bytes, Out, PlanningCommandBytes,
		[](RuntimePlanningWire::FArchive& Archive, auto& Copy) noexcept { Archive.Command(Copy); });
}
ERuntimeStatus EncodePlanningReply(const FRuntimePlanningReply& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimePlanningProtocolDetail::Encode(Value, Bytes, Out, PlanningReplyBytes,
		[](RuntimePlanningWire::FArchive& Archive, auto& Copy) noexcept { Archive.Reply(Copy); });
}
ERuntimeStatus DecodePlanningReply(std::span<const std::byte> Bytes, FRuntimePlanningReply& Out) noexcept
{
	return RuntimePlanningProtocolDetail::Decode(Bytes, Out, PlanningReplyBytes,
		[](RuntimePlanningWire::FArchive& Archive, auto& Copy) noexcept { Archive.Reply(Copy); });
}
}
