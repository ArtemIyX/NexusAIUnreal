#pragma once

#include "AIRuntime/RuntimeUtilityCatalog.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <atomic>
#include <span>

namespace Nexus::AIRuntime
{
struct FUtilityCatalogEntryView
{
	FUtilityRevisionKey Key;
	Utility::FUtilityRuntimeProfileLease Profile;
	std::uint64_t RetainedBytes = 0;
};

class FUtilityCatalogTransaction;

class FUtilityCatalogState
{
public:
	FUtilityCatalogState() noexcept = default;
	FUtilityCatalogState(const FUtilityCatalogState&) = delete;
	FUtilityCatalogState& operator=(const FUtilityCatalogState&) = delete;
	FUtilityCatalogState(FUtilityCatalogState&&) = delete;
	FUtilityCatalogState& operator=(FUtilityCatalogState&&) = delete;

	[[nodiscard]] static EUtilityPublicationStatus Measure(
		const FUtilityCatalogConfig& Config, std::uint64_t& OutReserved) noexcept;
	[[nodiscard]] static EUtilityPublicationStatus Prepare(
		const FUtilityCatalogConfig& Config, RuntimeSupport::TShared<FUtilityCatalogState>& OutState) noexcept;
	[[nodiscard]] static EUtilityPublicationStatus BeginPublish(
		const RuntimeSupport::TShared<FUtilityCatalogState>& State,
		const Utility::FUtilityRuntimeProfileLease& Profile, FUtilityCatalogTransaction& OutTransaction) noexcept;
	[[nodiscard]] static FUtilityRevisionPublisher MakePublisher(
		const RuntimeSupport::TShared<FUtilityCatalogState>& State) noexcept;

	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EUtilityPublicationStatus ReadEntry(
		std::uint32_t Index, std::uint32_t VisiblePrefix, FUtilityCatalogEntryView& OutEntry) const noexcept;
	[[nodiscard]] EUtilityPublicationStatus Find(FUtilityRevisionKey Key,
		std::span<const std::byte> ExpectedCanonicalBytes, std::uint32_t VisiblePrefix,
		Utility::FUtilityRuntimeProfileLease& OutProfile) const noexcept;
	[[nodiscard]] FUtilityCatalogConfig GetConfig() const noexcept { return Config; }
	// Profile payload bytes committed so far; preparation reserves the configured maximum separately.
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;

private:
	friend class FUtilityCatalogTransaction;
	struct FEntry
	{
		FUtilityCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
	static constexpr std::uint64_t CountMask = ClosedBit - 1;

	FUtilityCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic<std::uint64_t> Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
	bool bIsPrepared = false;
};

class FUtilityCatalogTransaction
{
public:
	FUtilityCatalogTransaction() noexcept = default;
	~FUtilityCatalogTransaction() noexcept;
	FUtilityCatalogTransaction(FUtilityCatalogTransaction&& Other) noexcept;
	FUtilityCatalogTransaction& operator=(FUtilityCatalogTransaction&& Other) noexcept;
	FUtilityCatalogTransaction(const FUtilityCatalogTransaction&) = delete;
	FUtilityCatalogTransaction& operator=(const FUtilityCatalogTransaction&) = delete;

	[[nodiscard]] Utility::FUtilityRuntimeProfileLease CanonicalProfile() const noexcept { return Canonical; }
	[[nodiscard]] FUtilityRevisionKey Key() const noexcept { return RevisionKey; }
	// Commit consumes the transaction, including on failure. Copy the canonical lease before committing.
	[[nodiscard]] EUtilityPublicationStatus Commit() noexcept;

private:
	friend class FUtilityCatalogState;
	void Cancel() noexcept;
	void Swap(FUtilityCatalogTransaction& Other) noexcept;

	RuntimeSupport::TShared<FUtilityCatalogState> State;
	Utility::FUtilityRuntimeProfileLease Canonical;
	FUtilityRevisionKey RevisionKey;
	std::uint32_t Index = 0;
	bool bNewEntry = false;
};
}
