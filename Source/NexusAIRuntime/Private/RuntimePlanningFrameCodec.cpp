#include "AIRuntime/RuntimePlanningProtocol.h"
#include "RuntimePlanningWire.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus MeasurePlanningFrame(const FRuntimePlanningFrame& Value, std::size_t& Out) noexcept
{
	if (RuntimePlanningWire::FrameAlias(RuntimePlanningWire::Bytes(Out), Value))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimePlanningWire::FArchive Check;
	Check.bMeasure = true;
	auto Copy = Value;
	if (!RuntimePlanningWire::Frame(Check, Copy, {}, true))
	{
		return Check.bCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	Out = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodePlanningFrame(const FRuntimePlanningFrame& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (RuntimePlanningWire::FrameAlias(Bytes, Value) || RuntimePlanningWire::FrameAlias(RuntimePlanningWire::Bytes(Out), Value) ||
		RuntimePlanningWire::Overlap(Bytes, RuntimePlanningWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	std::size_t Count = 0;
	const auto Status = MeasurePlanningFrame(Value, Count);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Count)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	RuntimePlanningWire::FArchive Write;
	Write.Destination = Bytes;
	auto Copy = Value;
	static_cast<void>(RuntimePlanningWire::Frame(Write, Copy, {}, false));
	Out = Count;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodePlanningFrame(std::span<const std::byte> Bytes, std::span<FRuntimePlanningPlanValue> Scratch,
	FRuntimePlanningFrame& Out) noexcept
{
	const auto ScratchBytes = std::as_bytes(Scratch);
	const auto OutputBytes = RuntimePlanningWire::Bytes(Out);
	if (Bytes.size() > PlanningMaxFrameBytes || RuntimePlanningWire::Overlap(Bytes, OutputBytes) ||
		RuntimePlanningWire::Overlap(Bytes, ScratchBytes) || RuntimePlanningWire::Overlap(ScratchBytes, OutputBytes))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimePlanningWire::FArchive Check;
	Check.Source = Bytes;
	Check.bRead = true;
	FRuntimePlanningFrame Candidate;
	if (!RuntimePlanningWire::Frame(Check, Candidate, Scratch, true) || Check.Position != Bytes.size())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimePlanningWire::FArchive Read;
	Read.Source = Bytes;
	Read.bRead = true;
	static_cast<void>(RuntimePlanningWire::Frame(Read, Candidate, Scratch, false));
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
