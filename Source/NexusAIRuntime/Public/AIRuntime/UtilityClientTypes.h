#pragma once

#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "AITransport/EndpointRegistry.h"

namespace Nexus::Utility
{
inline constexpr std::uint32_t MaxUtilityClientAgents = 4096;

enum class EUtilityClientStatus : std::uint8_t
{
	Ready, Queued, Busy, Full, Closed, NotPrepared, InvalidConfiguration, InvalidInput,
	StaleToken, IdentityExhausted, AllocationFailure, PublicationFailure, ProtocolFailure, Pending
};
struct FUtilityClientResult
{
	EUtilityClientStatus Status = EUtilityClientStatus::Ready;
	AIRuntime::ERuntimeStatus Server = AIRuntime::ERuntimeStatus::Ready;
	AIRuntime::EUtilityPublicationStatus Publication = AIRuntime::EUtilityPublicationStatus::Ready;
	std::uint64_t Operation = 0;
};
struct FUtilityClientToken
{
	std::uint64_t Session = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FUtilityClientToken&) const = default;
};
struct FUtilityClientConfig
{
	std::uint32_t MaxAgents = 1024;
	std::uint32_t MaxPending = 32;
	std::uint32_t MaxOutbox = 64;
	std::uint32_t MaxCaptures = 4;
	std::uint64_t MaxReservedBytes = 32 * 1024 * 1024;
	AIRuntime::FUtilityCatalogConfig Profiles;
	bool operator==(const FUtilityClientConfig&) const = default;
};
struct FUtilityClientPorts
{
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
	AITransport::FProducerPort Snapshots;
};
struct FUtilityClientRegistration
{
	FUtilityRuntimeProfileLease Profile;
	std::span<const std::uint32_t> Bindings;
	bool bFar = false;
};
struct FUtilityClientMirror
{
	AIRuntime::FAgentLogicalKey Agent;
	FUtilityAgentObservation Observation;
	std::uint64_t Tick = 0;
	std::uint64_t LastUserOperation = 0;
	AIRuntime::ERuntimeStatus LastUserStatus = AIRuntime::ERuntimeStatus::Ready;
	FUtilityProfileError LastUserDetail;
	bool bRegistered = false;
	bool bRetiring = false;
};
struct FUtilityClientPumpLimits
{
	std::uint32_t Receive = 64;
	std::uint32_t Submit = 32;
};
struct FUtilityClientProgress
{
	std::uint32_t Received = 0;
	std::uint32_t Submitted = 0;
	std::uint32_t StaleReplies = 0;
	std::uint32_t LiveAgents = 0;
	std::uint32_t RetiringAgents = 0;
	std::uint32_t Pending = 0;
	std::uint32_t Queued = 0;
	bool bClosed = false;
};
struct FUtilityClientCaptureState
{
	std::uint64_t LocalGeneration = 0;
	std::uint64_t ServerGeneration = 0;
	std::uint32_t AssembledBytes = 0;
	std::uint32_t TotalBytes = 0;
	bool bArming = false;
	bool bComplete = false;
	bool bDecoded = false;
	FUtilityClientResult LastResult;
};
}
