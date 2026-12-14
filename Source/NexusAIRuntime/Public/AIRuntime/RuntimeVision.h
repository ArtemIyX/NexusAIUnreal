#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeTypes.h"
#include "AIRuntime/RuntimeAgents.h"
#include "AIRuntime/RuntimeProviders.h"
#include "AIRuntime/RuntimeFoliage.h"
#include "Vision/Data/Enums/VisionStatus.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionObservation.h"
#include "Vision/Data/Structs/VisionTransition.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionIdentitySeeds.h"
#include "Vision/Data/Structs/VisionRayRequest.h"
#include "Vision/Data/Structs/VisionRayResult.h"
#include "Foliage/Data/Structs/TransmittanceQuery.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include <array>

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t VisionStageId = 5;
inline constexpr std::uint32_t VisionCommandSchema = 340, VisionReplySchema = 341, VisionFrameSchema = 342;
inline constexpr std::uint32_t VisionSolidRequestSchema = 343, VisionSolidResultSchema = 344, VisionMediaRequestSchema = 345;
inline constexpr std::uint32_t VisionMediaResultSchema = 346, VisionProviderAckSchema = 347, VisionProviderContextSchema = 348;
enum class EVisionMediaSupport : std::uint8_t
{
	Disabled,
	ExternalOnly,
	LocalOrExternal
};
enum class EVisionBackendMode : std::uint8_t
{
	SolidOnly,
	SolidAndMedia
};
enum class EVisionMediaBackend : std::uint8_t
{
	External,
	FoliageGrid
};
enum class EVisionMediaAccuracyPolicy : std::uint8_t
{
	ExactOnly,
	AllowRegionalFallback
};
enum class EVisionProviderCapability : std::uint64_t
{
	SolidRays = 1,
	MediaTransmittance = 2
};
struct FRuntimeVisionConfig
{
	bool bEnabled = false;
	EVisionMediaSupport MediaSupport = EVisionMediaSupport::Disabled;
	EVisionMediaAccuracyPolicy MediaAccuracy = EVisionMediaAccuracyPolicy::ExactOnly;
	Vision::FVisionProfile Profile;
	std::uint32_t MaxSourceDomains = 1, MaxProviderLinks = 4, LogicalCreditsPerLink = 4;
	std::uint32_t MaxFrameInputBytes = 32768, MaxPublicationBytes = 65536, ProviderRequestBytes = 32768, ProviderResultBytes = 8192;
	std::uint32_t MaxDispatchRecords = 256, MaxDispatchBytes = 4 * 1024 * 1024;
	std::uint64_t DefaultLifetimeTicks = 70, MaxLifetimeTicks = 4096, MaxReservedBytes = 16 * 1024 * 1024;
	NEXUSAIRUNTIME_API FRuntimeVisionConfig() noexcept;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeVisionConfig&) const noexcept;
};
struct FRuntimeVisionSeeds
{
	Vision::FVisionIdentitySeeds Kernel;
	std::uint64_t NextProviderIncarnation = 1, NextDomainIncarnation = 1;
	bool operator==(const FRuntimeVisionSeeds&) const = default;
};
class FVisionProviderHandle
{
public:
	FVisionProviderHandle() noexcept = default;
	bool operator==(const FVisionProviderHandle&) const = default;

private:
	friend class FRuntimeInstance;
	friend struct FRuntimeVisionState;
	std::uint64_t Instance = 0, Epoch = 0, Generation = 0;
	std::uint32_t Slot = 0;
};
struct FVisionProviderSetup
{
	FProviderDescriptor Descriptor;
	std::uint8_t ContextRevisionBytes = 0;
	std::array<std::byte, MaxProviderRevisionBytes> ContextRevision{};
	std::uint32_t QueueSlots = 0;
};
// Attempt outcomes belong to the owner journal; provider request packets do not encode them.
enum class EVisionDispatchOutcome : std::uint8_t
{
	Published,
	Full,
	Closed
};
struct FVisionDispatchRecord
{
	std::uint64_t Tick = 0;
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	std::uint64_t ExpiryTick = 0;
	std::uint32_t ByteCount = 0, Elements = 0;
	EVisionDispatchOutcome Outcome = EVisionDispatchOutcome::Published;
	bool operator==(const FVisionDispatchRecord&) const = default;
};
struct FVisionReplayDispatch
{
	FVisionDispatchRecord Record;
	std::span<const std::byte> Bytes;
};
// Every view is borrowed only for encoding/admission. The runtime copies every nested discovery list.
struct FRuntimeVisionFrameInput
{
	std::uint64_t Sequence = 0, SampleTick = 0;
	EVisionBackendMode Mode = EVisionBackendMode::SolidOnly;
	EVisionMediaBackend MediaBackend = EVisionMediaBackend::External;
	std::uint64_t SolidProvider = 0, MediaProvider = 0, SceneRevision = 0;
	FRuntimeFoliageKey LocalScene;
	std::span<const Vision::FVisionObserver> Observers;
	std::span<const Vision::FVisionTarget> Targets;
};
enum class EVisionCommand : std::uint8_t
{
	SubmitFrame,
	CancelFrame,
	SetProviderActive,
	ReadCounters
};
enum class EVisionDisposition : std::uint8_t
{
	Ready,
	Pending,
	Invalid,
	Capacity,
	StaleFrame,
	Duplicate,
	Forbidden,
	Unavailable,
	UnknownProvider,
	UnknownScene,
	Cancelled,
	AlreadyTerminal,
	IdentityExhausted,
	Closed,
	ReplayMismatch
};
struct FVisionCommandView
{
	EVisionCommand Kind = EVisionCommand::ReadCounters;
	FRuntimeVisionFrameInput Frame;
	std::uint64_t Provider = 0, ExpectedSequence = 0;
	bool bActive = false, bReplace = false;
};
struct FVisionCommandReply
{
	EVisionCommand Kind = EVisionCommand::ReadCounters;
	EVisionDisposition Disposition = EVisionDisposition::Invalid;
	std::uint64_t Tick = 0, FrameSequence = 0, DomainIncarnation = 0;
	Vision::EVisionStatus DomainStatus = Vision::EVisionStatus::NotPrepared;
	EProviderStatus ProviderStatus = EProviderStatus::Unavailable;
	Vision::FVisionCounters Counters;
};
struct FRuntimeVisionOutputView
{
	FAgentSourceKey Owner;
	std::uint64_t DomainIncarnation = 0, FrameSequence = 0, Tick = 0, SampleTick = 0;
	EVisionBackendMode Mode = EVisionBackendMode::SolidOnly;
	EVisionMediaBackend MediaBackend = EVisionMediaBackend::External;
	EVisionMediaAccuracyPolicy MediaAccuracy = EVisionMediaAccuracyPolicy::ExactOnly;
	std::uint64_t SceneRevision = 0;
	FRuntimeFoliageKey LocalScene;
	std::span<const std::byte> SolidContextRevision, MediaContextRevision;
	Vision::EVisionStatus DomainStatus = Vision::EVisionStatus::NotPrepared;
	Vision::FVisionCounters Counters;
	std::span<const Vision::FVisionObservation> Observations;
	std::span<const Vision::FVisionTransition> Transitions;
};
struct FVisionFrameScratch
{
	std::span<Vision::FVisionObserver> Observers;
	std::span<Vision::FVisionTarget> Targets;
	std::span<Vision::FVisionCandidateRef> Discoveries;
};
struct FVisionOutputScratch
{
	std::span<Vision::FVisionObservation> Observations;
	std::span<Vision::FVisionTransition> Transitions;
};
struct FVisionProviderRequestView
{
	FVisionDispatchRecord Record;
	FAgentSourceKey Owner;
	std::uint64_t DomainIncarnation = 0, SceneRevision = 0;
	FRuntimeFoliageKey LocalScene;
	EVisionMediaAccuracyPolicy MediaAccuracy = EVisionMediaAccuracyPolicy::ExactOnly;
	std::span<const std::byte> ContextRevision;
	std::span<const Vision::FVisionRayRequest> Solid;
	std::span<const Foliage::FTransmittanceQuery> Media;
};
struct FVisionProviderResultView
{
	FProviderWireKey Key;
	std::uint64_t Capability = 0;
	std::uint32_t Schema = 0;
	EProviderStatus Outcome = EProviderStatus::Failed;
	std::span<const std::byte> ContextRevision;
	std::span<const Vision::FVisionRayResult> Solid;
	std::span<const Foliage::FTransmittanceResult> Media;
};
struct FVisionProviderScratch
{
	std::span<Vision::FVisionRayRequest> SolidRequests;
	std::span<Foliage::FTransmittanceQuery> MediaRequests;
	std::span<Vision::FVisionRayResult> SolidResults;
	std::span<Foliage::FTransmittanceResult> MediaResults;
};
} // namespace Nexus::AIRuntime
