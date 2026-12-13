#pragma once
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "Spatial/SpatialCoverArtifactCodec.h"
#include "Spatial/SpatialTerrainArtifactCodec.h"

namespace Nexus::AIRuntime
{
struct FSpatialClientState;
enum class ESpatialClientArtifact : std::uint8_t
{
	Cover,
	Terrain,
	Query
};
class FSpatialClientArtifact;
using FSpatialClientArtifactLease = RuntimeSupport::TShared<const FSpatialClientArtifact>;

// Immutable owned arrays and canonical bytes; views require this lease, not the originating session.
class NEXUSAIRUNTIME_API FSpatialClientArtifact final
{
	class FConstructionToken
	{
		friend struct FSpatialClientState;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FSpatialClientArtifact(FConstructionToken) noexcept;
	[[nodiscard]] ESpatialClientArtifact GetKind() const noexcept
	{
		return Kind;
	}
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept
	{
		return std::span{Bytes}.first(ByteCount);
	}
	[[nodiscard]] bool GetQueryView(FSpatialQueryArtifactView& Out) const noexcept;
	[[nodiscard]] bool GetCoverView(Spatial::FSpatialCoverArtifactView& Out) const noexcept;
	[[nodiscard]] bool GetTerrainView(Spatial::FSpatialTerrainArtifactView& Out) const noexcept;

private:
	friend struct FSpatialClientState;
	[[nodiscard]] bool Seal(ESpatialClientArtifact InKind, std::size_t Count) noexcept;
	ESpatialClientArtifact Kind = ESpatialClientArtifact::Query;
	std::size_t ByteCount = 0;
	bool bSealed = false;
	std::array<std::byte, Spatial::FSpatialTerrainArtifactCodec::MaxEncodedBytes> Bytes{};
	FSpatialQueryArtifactScratch QueryData;
	std::array<Spatial::FSpatialCoverPoint, Spatial::FSpatialCoverLimits::MaxSamples> CoverData{};
	std::array<Spatial::FSpatialTerrainCell, Spatial::FSpatialTerrainLimits::MaxCells> TerrainData{};
	FSpatialQueryArtifactView QueryView;
	Spatial::FSpatialCoverArtifactView CoverView;
	Spatial::FSpatialTerrainArtifactView TerrainView;
};
} // namespace Nexus::AIRuntime
