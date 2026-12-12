#pragma once

#include "Utility/Profile/UtilityProfileCodec.h"
#include "Utility/UtilityFactSample.h"
#include "Utility/UtilityFactSnapshot.h"

namespace Nexus::Utility
{
class FUtilityPreparedProfile;
class FUtilityRuntimeBindings;
class FUtilityRuntimeProfile;
using FUtilityRuntimeProfileLease = RuntimeSupport::TShared<const FUtilityRuntimeProfile>;

class NEXUSUTILITY_API FUtilityRuntimeProfile
{
	struct FConstructionToken
	{
	private:
		friend class FUtilityRuntimeProfile;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FUtilityRuntimeProfile(FConstructionToken) noexcept;
	~FUtilityRuntimeProfile();

	// Every route prepares sealed Blackboard and Condition VM programs before publishing the lease.
	[[nodiscard]] static FUtilityProfileError Cook(
		FUtilityProfileDefinition Definition, FUtilityRuntimeProfileLease& OutProfile) noexcept;
	[[nodiscard]] static FUtilityProfileError Load(
		std::span<const std::byte> Bytes, FUtilityRuntimeProfileLease& OutProfile) noexcept;

	// Omits the optional scorer, preserving canonical bytes and decisions with minimum retained storage.
	[[nodiscard]] static FUtilityProfileError LoadScalar(
		std::span<const std::byte> Bytes, FUtilityRuntimeProfileLease& OutProfile) noexcept;

	[[nodiscard]] const FUtilityCookedProfile& GetCooked() const noexcept { return *Cooked; }
	[[nodiscard]] const FUtilityPreparedProfile* GetStaticEvaluator() const noexcept;
	// Includes shared controls and every retained child capacity; excludes allocator metadata.
	[[nodiscard]] std::size_t GetRetainedStorageBytes() const noexcept;

	// Invalid source, type, duplicate key or value leaves OutFacts unchanged.
	[[nodiscard]] FUtilityProfileError PrepareFacts(
		std::span<const FUtilityFactSample> Samples, FUtilityFactSnapshot& OutFacts) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateGate(
		FUtilityOptionId OptionId, const FUtilityFactSnapshot& Facts, bool& bOutEligible) const noexcept;

	// Pass a target to evaluate targeted options. All other eligibility entries are zero.
	[[nodiscard]] FUtilityProfileError EvaluateGates(const FUtilityFactSnapshot& Agent,
		const FUtilityFactSnapshot* Target, std::span<std::uint8_t> OutEligibility) const noexcept;

private:
	using FWritableLease = RuntimeSupport::TShared<FUtilityRuntimeProfile>;

	[[nodiscard]] static FUtilityProfileError LoadPrepared(std::span<const std::byte> Bytes,
		FUtilityRuntimeProfileLease& OutProfile, bool bPrepareStaticEvaluator) noexcept;
	[[nodiscard]] static FUtilityProfileError Finish(FWritableLease&& Candidate,
		FUtilityRuntimeProfileLease& OutProfile, bool bPrepareStaticEvaluator = true) noexcept;

	FUtilityCookedLease Cooked;
	RuntimeSupport::TUnique<FUtilityRuntimeBindings> Bindings;
};
}
