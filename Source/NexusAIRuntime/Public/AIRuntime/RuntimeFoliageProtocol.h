#pragma once
#include "AIRuntime/RuntimeFoliage.h"
#include "Foliage/Data/Structs/FoliageCookedData.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t FoliageEnvelopeVersion = 1;
inline constexpr std::size_t FoliageEnvelopeHeaderBytes = 114, FoliageEnvelopeMediumBytes = 64;
struct FRuntimeFoliageDecodedScene
{
	FRuntimeFoliageKey Key;
	Foliage::FFoliageGridConfig Grid;
	Foliage::FFoliageCookedData Geometry;
	RuntimeSupport::FBuffer<Foliage::FFoliageMedium> Media;
	double FogSigma = 0, FogBaseHeightMetres = 0, FogFalloffPerMetre = 0;
	std::optional<double> DefaultRegionalSigma;
};
// Cold codecs own their candidate buffers; failed calls preserve all caller output.
[[nodiscard]] NEXUSAIRUNTIME_API EFoliageSceneStatus EncodeFoliageEnvelope(const FRuntimeFoliageSceneView& View,
	const FRuntimeFoliageSceneLimits& Limits, RuntimeSupport::FBuffer<std::byte>& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API EFoliageSceneStatus DecodeFoliageEnvelope(std::span<const std::byte> Bytes,
	const FRuntimeFoliageSceneLimits& Limits, FRuntimeFoliageDecodedScene& Out) noexcept;
}
