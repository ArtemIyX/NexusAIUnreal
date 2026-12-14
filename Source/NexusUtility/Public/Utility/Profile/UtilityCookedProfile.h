#pragma once

#include "Utility/Profile/UtilityProfileDefinition.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Utility
{
class FUtilityProfileCodec;

class NEXUSUTILITY_API FUtilityCookedProfile
{
public:
	[[nodiscard]] const FUtilityProfileSettings& GetSettings() const noexcept { return Settings; }
	[[nodiscard]] std::span<const FUtilityProfileFact> GetFacts() const noexcept { return {Facts.data(), Facts.size()}; }
	[[nodiscard]] std::span<const FUtilityProfileBucket> GetBuckets() const noexcept { return {Buckets.data(), Buckets.size()}; }
	[[nodiscard]] std::span<const FUtilityProfileOption> GetOptions() const noexcept { return {Options.data(), Options.size()}; }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return {Bytes.data(), Bytes.size()}; }
	[[nodiscard]] std::uint64_t GetSchemaFingerprint() const noexcept { return SchemaFingerprint; }
	[[nodiscard]] std::uint64_t GetRevision() const noexcept { return Revision; }
	// Includes this object and owned capacities, excluding a shared ownership control.
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	[[nodiscard]] const FUtilityProfileFact* FindFact(std::uint32_t Id) const noexcept;
	[[nodiscard]] const FUtilityProfileOption* FindOption(FUtilityOptionId Id) const noexcept;

private:
	friend class FUtilityProfileCodec;

	FUtilityProfileSettings Settings;
	RuntimeSupport::FBuffer<FUtilityProfileFact> Facts;
	RuntimeSupport::FBuffer<FUtilityProfileBucket> Buckets;
	RuntimeSupport::FBuffer<FUtilityProfileOption> Options;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	std::uint64_t SchemaFingerprint = 0;
	std::uint64_t Revision = 0;
};

using FUtilityCookedLease = RuntimeSupport::TShared<const FUtilityCookedProfile>;
}
