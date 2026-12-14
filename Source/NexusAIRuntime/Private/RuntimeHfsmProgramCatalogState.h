#pragma once
#include "AIRuntime/RuntimeHfsmProgramCatalog.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FRuntimeHfsmProgramCatalogEntryView
{
	FRuntimeHfsmProgramKey Key;
	FRuntimeHfsmProgramLease Lease;
	std::uint64_t RetainedBytes = 0;
};
class FRuntimeHfsmProgramPublication;
class FRuntimeHfsmProgramCatalogState
{
public:
	[[nodiscard]] static EHfsmProgramPublicationStatus Measure(const FRuntimeHfsmProgramCatalogConfig&,
															   FRuntimeHfsmProgramCatalogCapacity&) noexcept;
	[[nodiscard]] static EHfsmProgramPublicationStatus Prepare(const FRuntimeHfsmProgramCatalogConfig&, bool bBlackboardAvailable,
															   bool bConditionsAvailable,
															   RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>& Out) noexcept;
	[[nodiscard]] static FHfsmProgramPublisher MakePublisher(const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>&) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EHfsmProgramPublicationStatus Find(FRuntimeHfsmProgramKey, std::uint32_t Prefix,
													 FRuntimeHfsmProgramLease&) const noexcept;
	[[nodiscard]] EHfsmProgramPublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t Prefix,
														  FRuntimeHfsmProgramCatalogEntryView&) const noexcept;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
	[[nodiscard]] FRuntimeHfsmProgramCatalogConfig GetConfig() const noexcept
	{
		return Config;
	}
	[[nodiscard]] static EHfsmProgramPublicationStatus BeginPublish(const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>&,
																	const FRuntimeHfsmProgramLease&,
																	FRuntimeHfsmProgramPublication&) noexcept;

private:
	friend class FRuntimeHfsmProgramPublication;
	struct FEntry
	{
		FRuntimeHfsmProgramCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63, CountMask = ClosedBit - 1;
	FRuntimeHfsmProgramCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
	bool bBoardGuards = false, bConditionGuards = false;
};
class FRuntimeHfsmProgramPublication
{
public:
	FRuntimeHfsmProgramPublication() noexcept = default;
	~FRuntimeHfsmProgramPublication() noexcept;
	FRuntimeHfsmProgramPublication(const FRuntimeHfsmProgramPublication&) = delete;
	FRuntimeHfsmProgramPublication& operator=(const FRuntimeHfsmProgramPublication&) = delete;
	[[nodiscard]] EHfsmProgramPublicationStatus Commit(FRuntimeHfsmProgramKey&) noexcept;

private:
	friend class FRuntimeHfsmProgramCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> State;
	FRuntimeHfsmProgramKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
} // namespace Nexus::AIRuntime
