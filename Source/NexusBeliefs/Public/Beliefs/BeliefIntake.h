#pragma once
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefStatus.h"
#include "Beliefs/BeliefsApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <optional>
#include <span>

namespace Nexus::Beliefs
{
class FBeliefs;
class IBeliefNavigation;
struct FBeliefCoverageSample;
struct FBeliefTiming;
struct FBeliefIntakeSettings
{
	std::size_t MaxHearingCues = 64, MaxVisionRoutes = 64, MaxEvidencePerUpdate = 32, MaxProducerRowsPerUpdate = 4096;
	FBeliefTimeUs MaxLatenessUs = 3'000'000;
	std::size_t MaxPreparedBytes = 256 * 1024;
	bool operator==(const FBeliefIntakeSettings&) const = default;
};
struct FBeliefIntakeBinding
{
	FBeliefAudienceId Audience = 0;
	std::uint64_t ListenerId = 0, ListenerGeneration = 0, VisionEpoch = 0;
	bool operator==(const FBeliefIntakeBinding&) const = default;
};
struct FBeliefIntakeCueKey
{
	std::uint64_t ListenerId = 0, ListenerGeneration = 0, Ordinal = 0;
	FBeliefTimeUs ArrivalUs = 0;
	bool operator==(const FBeliefIntakeCueKey&) const = default;
};
struct FBeliefIntakeHearing
{
	FBeliefIntakeCueKey Key;
	FBeliefTimeUs SampleUs = 0, ReceptionUs = 0;
	std::optional<FBeliefWedge> Localization;
	double Confidence = 0;
	bool operator==(const FBeliefIntakeHearing&) const = default;
};
struct FBeliefIntakeRelease { FBeliefIntakeCueKey Key; FBeliefTimeUs ReadyUs = 0; };
struct FBeliefIntakeVisual
{
	FBeliefAudienceId Audience = 0;
	FBeliefVisualSample Sample;
	FBeliefTimeUs SampleUs = 0, ExpiresUs = 0;
	EBeliefEvidenceKind Kind = EBeliefEvidenceKind::Glimpse;
	std::optional<FBeliefPosition> Position;
	double Confidence = 0;
	bool bHasFreshVisibility = false;
};
struct FBeliefIntakeFrame
{
	FBeliefTimeUs NowUs = 0;
	std::uint64_t VisionEpoch = 0;
	std::span<const FBeliefIntakeVisual> Observations;
	std::span<const FBeliefIntakeRelease> Released;
	const IBeliefNavigation* Navigation = nullptr;
	std::span<const FBeliefCoverageSample> Coverage;
	FBeliefTiming* Timing = nullptr;
};
struct FBeliefIntakeSeeds { std::uint64_t NextVisionOrdinal = 1; bool operator==(const FBeliefIntakeSeeds&) const = default; };
// Includes this facade, storage and buffers; the supplied FBeliefs kernel is measured separately.
struct FBeliefIntakeCapacity { std::size_t ReservedBytes = 0, AllocationCount = 0; };
struct FBeliefIntakeCounters
{
	std::uint64_t PreparedBytes = 0, HearingCaptured = 0, HearingRejected = 0, HearingUnknown = 0;
	std::uint64_t HearingCancelled = 0, HearingExpired = 0, HearingUnmatched = 0;
	std::uint64_t VisionCaptured = 0, VisionIgnored = 0, VisionExpired = 0;
	std::uint64_t CapacityFailures = 0, DeferredEvidenceRows = 0, PendingHearingHighWater = 0, VisionRouteHighWater = 0;
};
enum class EBeliefIntakeCaptureStatus : std::uint8_t
{
	Captured, Duplicate, Conflict, Rejected, Unknown, CapacityExceeded, Cancelled, AlreadyDelivered, NotFound, GenerationExhausted, NotPrepared
};
class FBeliefIntakeStorage;
// One owner. Update commits intake delivery flags only after the supplied kernel commits.
class FBeliefIntake final
{
public:
	NEXUSBELIEFS_API FBeliefIntake() noexcept;
	NEXUSBELIEFS_API ~FBeliefIntake() noexcept;
	FBeliefIntake(const FBeliefIntake&) = delete;
	FBeliefIntake& operator=(const FBeliefIntake&) = delete;
	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus MeasurePreparation(const FBeliefIntakeSettings&, FBeliefIntakeCapacity&) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus Prepare(FBeliefIntakeBinding, const FBeliefIntakeSettings&) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus ResetForAudience(FBeliefIntakeBinding) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefIntakeCaptureStatus CaptureHearing(const FBeliefIntakeHearing&) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefIntakeCaptureStatus CancelHearing(FBeliefIntakeCueKey) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefIntakeCaptureStatus ReadHearingStatus(FBeliefIntakeCueKey) const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus Update(const FBeliefIntakeFrame&, FBeliefs&) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API FBeliefIntakeCounters GetCounters() const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API bool HasPending() const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API FBeliefIntakeSeeds GetSeeds() const noexcept;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefStatus SetInitialSeeds(FBeliefIntakeSeeds) noexcept;
	[[nodiscard]] NEXUSBELIEFS_API bool IsPristine() const noexcept;
private:
	RuntimeSupport::TUnique<FBeliefIntakeStorage> Storage;
};
}
