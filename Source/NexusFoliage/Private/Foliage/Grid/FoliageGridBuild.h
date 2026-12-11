#pragma once

#include "Foliage/FoliageSnapshot.h"
#include "Grid/FoliageCellRange.h"

namespace Nexus::Foliage
{
class FFoliageGridBuild
{
public:
	[[nodiscard]] static EFoliageBuildStatus Populate(const FFoliageSnapshotInput& Input,
		const FFoliageGridConfig& Config, FFoliageSnapshotStorage& Storage, std::size_t BaseBytes);

private:
	[[nodiscard]] static bool IsConfig(
		const FFoliageGridConfig& Config, const std::optional<FFoliageGridLayout>& SourceLayout) noexcept;
	[[nodiscard]] static bool IsEnvironment(const FFoliageEnvironment& Environment) noexcept;
	[[nodiscard]] static bool MediumLess(const FFoliageMedium& A, const FFoliageMedium& B) noexcept;
	[[nodiscard]] static bool IsMedium(const FFoliageMedium& Value) noexcept;
	[[nodiscard]] static bool IsBelowInputCaps(const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config) noexcept;
	[[nodiscard]] static bool HasBaselineBytes(
		const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config, std::size_t BaseBytes) noexcept;
	[[nodiscard]] static bool CopyInput(
		const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config, FFoliageSnapshotStorage& Storage);
	[[nodiscard]] static bool ValidateStorage(const FFoliageSnapshotStorage& Storage) noexcept;
	[[nodiscard]] static bool Debit(std::size_t Count, std::size_t Unit, std::size_t& Remaining) noexcept;
	[[nodiscard]] static bool SetStats(
		const FFoliageGridConfig& Config, FFoliageSnapshotStorage& Storage, std::size_t BaseBytes) noexcept;
};
}
