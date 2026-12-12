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

	// Both routes prepare the sealed Blackboard and Condition VM programs before publishing the lease.
	// Recoverable allocation errors cover Utility-owned allocations. Blackboard and VM preparation use their own allocators.
	[[nodiscard]] static FUtilityProfileError Cook(
		FUtilityProfileDefinition Definition, FUtilityRuntimeProfileLease& OutProfile);
	[[nodiscard]] static FUtilityProfileError Load(
		std::span<const std::byte> Bytes, FUtilityRuntimeProfileLease& OutProfile);

	[[nodiscard]] const FUtilityCookedProfile& GetCooked() const noexcept { return *Cooked; }
	[[nodiscard]] const FUtilityPreparedProfile* GetStaticEvaluator() const noexcept;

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

	[[nodiscard]] static FUtilityProfileError Finish(FWritableLease&& Candidate, FUtilityRuntimeProfileLease& OutProfile);

	FUtilityCookedLease Cooked;
	RuntimeSupport::TUnique<FUtilityRuntimeBindings> Bindings;
};
}
