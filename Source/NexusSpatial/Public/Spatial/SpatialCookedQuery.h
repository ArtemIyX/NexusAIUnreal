#pragma once

#include "Spatial/SpatialQueryDefinition.h"
#include "Spatial/SpatialStatus.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>
#include <span>

namespace Nexus::Spatial
{
class FSpatialCookedQuery;
using FSpatialCookedQueryLease = RuntimeSupport::TShared<const FSpatialCookedQuery>;

class NEXUSSPATIAL_API FSpatialCookedQuery
{
	struct FConstructionToken
	{
	private:
		friend class FSpatialCookedQuery;
		FConstructionToken() noexcept = default;
	};

public:
	static constexpr std::uint16_t FormatVersion = 1;
	static constexpr std::size_t PayloadSize = 92;
	using FPayload = std::array<std::byte, PayloadSize>;

	FSpatialCookedQuery(FConstructionToken, const FSpatialQueryDefinition& InDefinition, const FPayload& InBytes,
		std::uint64_t InRevision) noexcept;

	[[nodiscard]] const FSpatialQueryDefinition& GetDefinition() const noexcept { return Definition; }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return Bytes; }
	[[nodiscard]] std::uint64_t GetRevision() const noexcept { return Revision; }

	// The output lease is replaced only after validating the complete payload and allocating its immutable owner.
	[[nodiscard]] static ESpatialStatus Cook(const FSpatialQueryDefinition& Input, FSpatialCookedQueryLease& Out) noexcept;
	[[nodiscard]] static ESpatialStatus Decode(std::span<const std::byte> Input, FSpatialCookedQueryLease& Out) noexcept;

private:
	FSpatialQueryDefinition Definition;
	FPayload Bytes;
	std::uint64_t Revision;
};
}
