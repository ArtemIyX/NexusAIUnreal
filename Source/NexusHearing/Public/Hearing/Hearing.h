#pragma once

#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/Data/HearingTypes.h"
#include "Hearing/HearingApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::Hearing
{
struct FHearingCategory;
struct FHearingConfig;
struct FHearingPair;
struct FHearingPosition;
struct FHearingPropagationResult;
struct FHearingSound;
class FHearingCategoryRef;
class FHearingPrepared;
struct FHearingPreparation
{
	std::size_t RetainedBytes = 0, PeakBytes = 0, AllocationCount = 0;
};

// Prepared data is immutable for all readers. Synchronize Initialize and
// destruction with readers. Resolved categories expire on successful Initialize.
class NEXUSHEARING_API FHearing
{
public:
	FHearing() noexcept;
	~FHearing();
	// Includes containing FHearing and prepared object/buffer payloads, excluding allocator metadata.
	[[nodiscard]] static EHearingStatus MeasurePreparation(const FHearingConfig& Config, std::span<const FHearingCategory> Categories,
														   FHearingPreparation& Out) noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	FHearing(const FHearing&) = delete;
	FHearing& operator=(const FHearing&) = delete;

	[[nodiscard]] EHearingStatus Initialize(const FHearingConfig& Config, std::span<const FHearingCategory> Categories) noexcept;
	// Zero until initialized. Standalone hosts can validate listener snapshots
	// against the same coordinate domain used for pair eligibility.
	[[nodiscard]] double GetCoordinateLimitM() const noexcept;
	[[nodiscard]] FHearingPropagationResult EvaluatePair(const FHearingPair& Pair) const noexcept;
	// Request failures preserve all output. A valid request writes one row per
	// pair. Neither an unused output tail nor another worker's span is touched.
	[[nodiscard]] EHearingStatus EvaluateBatch(std::span<const FHearingPair> Pairs,
											   std::span<FHearingPropagationResult> Output) const noexcept;

	// Resolve once per sound for host culling or repeated evaluation. The
	// value is tied to this evaluator and preparation and cannot outlive this
	// evaluator. On failure it is cleared.
	[[nodiscard]] EHearingStatus ResolveCategory(FHearingCategoryId Id, FHearingCategoryRef& OutCategory) const noexcept;
	// Validate positions and source level, then compare inclusive double
	// squared distance. Path facts are validated only during evaluation.
	[[nodiscard]] EHearingStatus CheckRange(const FHearingCategoryRef& Category, const FHearingSound& Sound,
											const FHearingPosition& Listener) const noexcept;
	// Request failures preserve output. A valid request writes one scalar-
	// equivalent status per listener using the native backend where available.
	[[nodiscard]] EHearingStatus CheckRangeBatch(const FHearingCategoryRef& Category, const FHearingSound& Sound,
												 std::span<const FHearingPosition> Listeners,
												 std::span<EHearingStatus> Output) const noexcept;
	[[nodiscard]] static bool HasNativeRangeBatch() noexcept;

	[[nodiscard]] FHearingPropagationResult EvaluateResolvedPair(const FHearingCategoryRef& Category,
																 const FHearingPair& Pair) const noexcept;

private:
	[[nodiscard]] EHearingStatus ValidateReference(const FHearingCategoryRef& Category, FHearingCategoryId Id) const noexcept;

	RuntimeSupport::TUnique<FHearingPrepared> Prepared;
	FHearingGeneration Generation = 0;
};
} // namespace Nexus::Hearing
