#include "AIRuntime/RuntimeUtilityCapture.h"
#include "RuntimeUtilityCaptureState.h"
#include "Utility/UtilityDecisionCaptureCodec.h"

#include <algorithm>
#include <cmath>
#include <bit>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint32_t Magic = 0x4E554341;
constexpr std::uint16_t Version = 1;
constexpr std::size_t PrefixBytes = 18;
constexpr std::uint32_t MaxCaptureSlots = 1024;
static_assert(UtilityCaptureEnvelopeBytes == PrefixBytes + UtilityDecisionBytes);
static_assert(Utility::FUtilityDecisionCaptureCodec::MaxEncodedBytes + UtilityCaptureEnvelopeBytes <= MaxUtilityCaptureBytes);
void CapturePut(std::span<std::byte> Bytes, std::size_t& Position, std::uint64_t Value, std::size_t Count) noexcept
{
	for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Position++] = static_cast<std::byte>((Value >> (Index * 8)) & 255); }
}
std::uint64_t Get(std::span<const std::byte> Bytes, std::size_t& Position, std::size_t Count) noexcept
{
	std::uint64_t Value = 0;
	for (std::size_t Index = 0; Index < Count; ++Index) { Value |= static_cast<std::uint64_t>(Bytes[Position++]) << (Index * 8); }
	return Value;
}
bool Consistent(const FUtilityCaptureArtifact& Artifact) noexcept
{
	const auto& Key = Artifact.Token.Agent;
	const auto& Result = Artifact.DecisionInputs.Result;
	if (Artifact.PostDecision.Result != Result.Evaluation.Status
		|| std::bit_cast<std::uint64_t>(Artifact.PostDecision.AdjustedScore) != std::bit_cast<std::uint64_t>(Result.Evaluation.Selection ? Result.Evaluation.Selection->AdjustedScore : 0.0))
	{
		return false;
	}
	if (Result.Evaluation.Selection && (!Artifact.DecisionInputs.Profile
		|| Artifact.PostDecision.Observation.Choice.Identity.Option != Result.Evaluation.Selection->Key.OptionId
		|| Artifact.PostDecision.Observation.Choice.Identity.Target != Result.Target
		|| Artifact.PostDecision.Observation.Choice.Revision != Artifact.DecisionInputs.Profile->GetCooked().GetRevision())) { return false; }
	return Artifact.Token.Generation != 0 && Key.Source.Id != 0 && Key.Source.Generation != 0 && Key.Source.Connection != 0
		&& Key.Id != 0 && Key.Incarnation != 0 && Key == Artifact.PostDecision.Key
		&& Artifact.PostDecision.Observation.LastEvaluation == Artifact.DecisionInputs.Tick
		&& Artifact.PostDecision.Result <= Utility::EUtilityResultStatus::InvalidRequest && std::isfinite(Artifact.PostDecision.AdjustedScore);
}
}
Utility::FUtilityProfileError FUtilityCaptureCodec::Measure(const FUtilityCaptureArtifact& Artifact, std::size_t& OutBytes) noexcept
{
	if (!Consistent(Artifact)) { return {Utility::EUtilityProfileStatus::InvalidBytes}; }
	std::size_t Body = 0;
	const auto Error = Utility::FUtilityDecisionCaptureCodec::Measure(Artifact.DecisionInputs, Body);
	if (Error) { return Error; }
	if (Body > MaxUtilityCaptureBytes - UtilityCaptureEnvelopeBytes) { return {Utility::EUtilityProfileStatus::CountLimit}; }
	OutBytes = UtilityCaptureEnvelopeBytes + Body;
	return {};
}
Utility::FUtilityProfileError FUtilityCaptureCodec::Write(const FUtilityCaptureArtifact& Artifact, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	std::size_t Required = 0;
	const auto Error = Measure(Artifact, Required);
	if (Error) { return Error; }
	if (Bytes.size() < Required) { return {Utility::EUtilityProfileStatus::CountLimit}; }
	std::size_t Position = 0;
	CapturePut(Bytes, Position, Magic, 4); CapturePut(Bytes, Position, Version, 2); CapturePut(Bytes, Position, Artifact.Token.Generation, 8);
	CapturePut(Bytes, Position, Required - UtilityCaptureEnvelopeBytes, 4);
	std::size_t Written = 0;
	static_cast<void>(EncodeUtilityDecision(Artifact.PostDecision, Bytes.subspan(Position, UtilityDecisionBytes), Written));
	Position += Written;
	const auto Body = Utility::FUtilityDecisionCaptureCodec::Write(Artifact.DecisionInputs, Bytes.subspan(Position), Written);
	if (Body) { return Body; }
	OutWritten = Position + Written;
	return {};
}
Utility::FUtilityProfileError FUtilityCaptureCodec::LoadScalar(std::span<const std::byte> Bytes, FUtilityCaptureArtifact& Out) noexcept
{
	if (Bytes.size() < UtilityCaptureEnvelopeBytes || Bytes.size() > MaxUtilityCaptureBytes) { return {Utility::EUtilityProfileStatus::InvalidBytes}; }
	std::size_t Position = 0;
	if (Get(Bytes, Position, 4) != Magic || Get(Bytes, Position, 2) != Version) { return {Utility::EUtilityProfileStatus::InvalidHeader}; }
	FUtilityCaptureArtifact Candidate;
	Candidate.Token.Generation = Get(Bytes, Position, 8);
	const auto BodyBytes = Get(Bytes, Position, 4);
	if (BodyBytes != Bytes.size() - UtilityCaptureEnvelopeBytes
		|| DecodeUtilityDecision(Bytes.subspan(Position, UtilityDecisionBytes), Candidate.PostDecision) != ERuntimeStatus::Ready)
	{
		return {Utility::EUtilityProfileStatus::InvalidBytes};
	}
	Candidate.Token.Agent = Candidate.PostDecision.Key;
	const auto& Key = Candidate.Token.Agent;
	if (Candidate.Token.Generation == 0 || Key.Source.Id == 0 || Key.Source.Generation == 0 || Key.Source.Connection == 0
		|| Key.Id == 0 || Key.Incarnation == 0) { return {Utility::EUtilityProfileStatus::InvalidBytes}; }
	Position += UtilityDecisionBytes;
	const auto Error = Utility::FUtilityDecisionCaptureCodec::LoadScalar(Bytes.subspan(Position), Candidate.DecisionInputs);
	if (Error) { return Error; }
	if (!Consistent(Candidate)) { return {Utility::EUtilityProfileStatus::InvalidBytes}; }
	Out = std::move(Candidate);
	return {};
}

ERuntimeStatus FRuntimeUtilityCaptureState::Measure(FUtilityCaptureConfig InConfig, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	if (InConfig.MaxCaptures == 0) { Out = 0; return ERuntimeStatus::Ready; }
	if (InConfig.MaxCaptures > MaxCaptureSlots || InConfig.MaxCapturesPerSource == 0 || InConfig.MaxCapturesPerSource > InConfig.MaxCaptures)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	constexpr std::uint64_t SlotBytes = sizeof(FUtilityCaptureSlot) + MaxUtilityCaptureBytes;
	if (Budget < sizeof(FRuntimeUtilityCaptureState) || InConfig.MaxCaptures > (Budget - sizeof(FRuntimeUtilityCaptureState)) / SlotBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = sizeof(FRuntimeUtilityCaptureState) + InConfig.MaxCaptures * SlotBytes;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeUtilityCaptureState::Prepare(FUtilityCaptureConfig InConfig) noexcept
{
	if (!Slots.TryResize(InConfig.MaxCaptures) || !Bytes.TryResize(static_cast<std::size_t>(InConfig.MaxCaptures) * MaxUtilityCaptureBytes))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Config = InConfig;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeUtilityCaptureState::Arm(FAgentLogicalKey Agent, std::size_t AgentIndex, FUtilityCaptureToken& Out) noexcept
{
	if (NextOrdinal == UINT64_MAX) { return ERuntimeStatus::GenerationExhausted; }
	std::size_t Existing = NotFound; std::size_t Free = NotFound; std::size_t SourceCount = 0;
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		const auto& Slot = Slots[Index];
		if (!Slot.bOccupied) { if (Free == NotFound) { Free = Index; } continue; }
		if (Slot.Token.Agent == Agent) { Existing = Index; }
		if (Slot.Token.Agent.Source == Agent.Source) { ++SourceCount; }
	}
	if (Existing == NotFound && (Free == NotFound || SourceCount >= Config.MaxCapturesPerSource)) { return ERuntimeStatus::CapacityExceeded; }
	auto& Slot = Slots[Existing == NotFound ? Free : Existing];
	Slot = {};
	Slot.Token = {Agent, NextOrdinal++}; Slot.AgentIndex = AgentIndex; Slot.bOccupied = true; Slot.bArmed = true;
	Out = Slot.Token;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeUtilityCaptureState::Release(FUtilityCaptureToken Token) noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bOccupied && Slots[Index].Token == Token) { Slots[Index] = {}; return ERuntimeStatus::Ready; }
	}
	return ERuntimeStatus::StaleCapture;
}
std::size_t FRuntimeUtilityCaptureState::Pending(std::size_t AgentIndex) const noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bOccupied && Slots[Index].bArmed && Slots[Index].AgentIndex == AgentIndex) { return Index; }
	}
	return NotFound;
}
Utility::FUtilityProfileError FRuntimeUtilityCaptureState::Complete(std::size_t Index, const FUtilityDecisionRecord& PostDecision) noexcept
{
	auto& Slot = Slots[Index];
	FUtilityCaptureArtifact Artifact{Slot.Token, PostDecision, std::move(Scratch)};
	std::size_t Written = 0;
	Slot.Error = FUtilityCaptureCodec::Write(Artifact, {Bytes.data() + Index * MaxUtilityCaptureBytes, MaxUtilityCaptureBytes}, Written);
	Slot.bArmed = false;
	if (Slot.Error) { return Slot.Error; }
	Slot.PostDecision = PostDecision; Slot.Bytes = static_cast<std::uint32_t>(Written);
	return {};
}
ERuntimeStatus FRuntimeUtilityCaptureState::Read(FUtilityCaptureToken Token, std::uint32_t Offset, std::uint16_t Length, std::size_t ReplyCapacity,
	FUtilityCaptureReply& Out, FUtilityDecisionRecord& OutDecision, Utility::FUtilityProfileError& OutError) const noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		const auto& Slot = Slots[Index];
		if (!Slot.bOccupied || Slot.Token != Token) { continue; }
		if (Slot.Error) { OutError = Slot.Error; return ERuntimeStatus::UtilityFailure; }
		if (Slot.bArmed) { Out = {Token.Generation}; OutDecision.Key = Token.Agent; return ERuntimeStatus::Ready; }
		if (Offset > Slot.Bytes || Length == 0 || Length > MaxUtilityCaptureChunkBytes) { return ERuntimeStatus::InvalidConfiguration; }
		const auto Count = (std::min)(static_cast<std::size_t>(Length), static_cast<std::size_t>(Slot.Bytes - Offset));
		if (ReplyCapacity < UtilityCaptureReplyHeaderBytes + Count) { return ERuntimeStatus::CapacityExceeded; }
		Out = {Token.Generation, EUtilityCaptureState::Ready, Slot.Bytes, Offset, {Bytes.data() + Index * MaxUtilityCaptureBytes + Offset, Count}};
		OutDecision = Slot.PostDecision;
		return ERuntimeStatus::Ready;
	}
	return ERuntimeStatus::StaleCapture;
}
void FRuntimeUtilityCaptureState::Remove(std::size_t AgentIndex) noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bOccupied && Slots[Index].AgentIndex == AgentIndex) { Slots[Index] = {}; }
	}
}
void FRuntimeUtilityCaptureState::RemoveSource(FAgentSourceKey Source) noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bOccupied && Slots[Index].Token.Agent.Source == Source) { Slots[Index] = {}; }
	}
}
void FRuntimeUtilityCaptureState::Clear() noexcept
{
	for (std::size_t Index = 0; Index < Slots.size(); ++Index) { Slots[Index] = {}; }
	Scratch = {};
}
}
