#pragma once

#include "Utility/Profile/UtilityCookedProfile.h"
#include "Utility/Profile/UtilityProfileError.h"

namespace Nexus::Utility
{
class FUtilityProfileCodec
{
public:
	static constexpr std::uint32_t FormatVersion = 1;

	[[nodiscard]] static NEXUSUTILITY_API FUtilityProfileError ValidateCountLimits(
		const FUtilityProfileDefinition& Definition) noexcept;

	// Candidate bytes and the immutable lease publish together. Failures leave OutProfile unchanged.
	[[nodiscard]] static NEXUSUTILITY_API FUtilityProfileError Cook(
		const FUtilityProfileDefinition& Definition, FUtilityCookedLease& OutProfile) noexcept;
	[[nodiscard]] static NEXUSUTILITY_API FUtilityProfileError Load(
		std::span<const std::byte> Bytes, FUtilityCookedLease& OutProfile) noexcept;

private:
	static void RecordFingerprints(FUtilityCookedProfile& Profile, FUtilityIndex FactOffset, FUtilityIndex FactBytes) noexcept;
	[[nodiscard]] static std::uint64_t Hash(std::span<const std::byte> Bytes, std::uint64_t Seed) noexcept;
};
}
