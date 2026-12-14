#pragma once
#include "AIRuntime/RuntimePlanningProgramCatalog.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <atomic>
namespace Nexus::AIRuntime
{
struct FRuntimePlanningProgramCatalogEntryView
{
	FRuntimePlanningProgramKey Key;
	FRuntimePlanningProgramLease Lease;
	// Deterministic canonical preparation envelope charged to catalog quota, not actual resident bytes.
	std::uint64_t RetainedBytes = 0;
};
class FRuntimePlanningProgramPublication;
class FRuntimePlanningProgramCatalogState
{
public:
	[[nodiscard]] static EPlanningProgramPublicationStatus Measure(const FRuntimePlanningProgramCatalogConfig&,
																   FRuntimePlanningProgramCatalogCapacity&) noexcept;
	[[nodiscard]] static EPlanningProgramPublicationStatus Prepare(
		const FRuntimePlanningProgramCatalogConfig&, bool bBlackboardAvailable, bool bConditionsAvailable,
		RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>& Out) noexcept;
	[[nodiscard]] static FPlanningProgramPublisher MakePublisher(
		const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>&) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EPlanningProgramPublicationStatus Find(FRuntimePlanningProgramKey, std::uint32_t Prefix,
														 FRuntimePlanningProgramLease&) const noexcept;
	[[nodiscard]] EPlanningProgramPublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t Prefix,
															  FRuntimePlanningProgramCatalogEntryView&) const noexcept;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
	[[nodiscard]] FRuntimePlanningProgramCatalogConfig GetConfig() const noexcept
	{
		return Config;
	}
	[[nodiscard]] static EPlanningProgramPublicationStatus BeginPublish(const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>&,
																		const FRuntimePlanningProgramLease&,
																		FRuntimePlanningProgramPublication&) noexcept;

private:
	friend class FRuntimePlanningProgramPublication;
	struct FEntry
	{
		FRuntimePlanningProgramCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63, CountMask = ClosedBit - 1;
	FRuntimePlanningProgramCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
	bool bBoardFacts = false, bConditionFacts = false;
};
class FRuntimePlanningProgramPublication
{
public:
	FRuntimePlanningProgramPublication() noexcept = default;
	~FRuntimePlanningProgramPublication() noexcept;
	FRuntimePlanningProgramPublication(const FRuntimePlanningProgramPublication&) = delete;
	FRuntimePlanningProgramPublication& operator=(const FRuntimePlanningProgramPublication&) = delete;
	[[nodiscard]] EPlanningProgramPublicationStatus Commit(FRuntimePlanningProgramKey&) noexcept;

private:
	friend class FRuntimePlanningProgramCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> State;
	FRuntimePlanningProgramKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
} // namespace Nexus::AIRuntime
