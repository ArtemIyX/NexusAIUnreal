#pragma once

#include "StimulusBus/Frame/StimulusFrameState.h"
#include "StimulusBus/Frame/StimulusBatch.h"
#include "StimulusBus/Frame/StimulusCandidate.h"
#include "StimulusBus/Producer/StimulusLane.h"
#include "StimulusBus/Frame/StimulusRankedCandidate.h"
#include "StimulusBus/Transport/StimulusRing.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <atomic>
#include <span>

namespace Nexus::StimulusBus
{
struct FAmbientReplacement;

class FStimulusBusState
{
public:
	[[nodiscard]] std::uint64_t GetPreparedStorageBytes() const noexcept;
	[[nodiscard]] static bool IsConfigValid(
		const FStimulusBusConfig& Config, std::span<const FStimulusCategory> Categories) noexcept;
	[[nodiscard]] EStimulusStatus Prepare(
		const FStimulusBusConfig& InConfig, std::span<const FStimulusCategory> InCategories) noexcept;
	[[nodiscard]] EStimulusStatus BeginFrame(FStimulusFrameId Id, FStimulusTime PublicationTimeUs) noexcept;
	[[nodiscard]] EStimulusStatus Emit(
		FStimulusLaneId Lane, const FStimulusInput& Input, std::span<const std::byte> Payload) noexcept;
	[[nodiscard]] EStimulusStatus EmitAmbient(const FAmbientMessage& Message) noexcept;
	[[nodiscard]] EStimulusStatus ReplaceAmbient(const FAmbientReplacement& Replacement) noexcept;
	[[nodiscard]] EStimulusStatus SealFrame() noexcept;
	[[nodiscard]] EStimulusStatus TryPublish() noexcept;
	[[nodiscard]] EStimulusStatus TryAcquireNext(FStimulusLease& OutLease) noexcept;
	[[nodiscard]] EStimulusStatus DiscardFrame() noexcept;
	[[nodiscard]] bool CanReinitialize() const noexcept;

private:
	[[nodiscard]] static bool IsEarlier(const FStimulusCandidate& Left, const FStimulusCandidate& Right) noexcept;
	[[nodiscard]] static bool HasHigherRank(
		const FStimulusRankedCandidate& Left, const FStimulusRankedCandidate& Right) noexcept;
	[[nodiscard]] const FStimulusCategory* FindCategory(FStimulusCategoryId Id) const noexcept;
	[[nodiscard]] EStimulusStatus EmitToLane(
		FStimulusLane& Lane, const FStimulusInput& Input, std::span<const std::byte> Payload) const noexcept;
	[[nodiscard]] EStimulusStatus ValidateLanes() const noexcept;
	[[nodiscard]] bool IsAmbientValid(const FAmbientMessage& Message) const noexcept;
	[[nodiscard]] EStimulusStatus ReserveAmbient(FStimulusCount Count) noexcept;
	[[nodiscard]] EStimulusStatus SealAmbient() noexcept;
	static bool IsAmbientEarlier(const FAmbientMessage& Left, const FAmbientMessage& Right) noexcept;
	void AppendAmbient(const FAmbientMessage& Message) noexcept;
	[[nodiscard]] EStimulusStatus CollectCandidates() noexcept;
	[[nodiscard]] EStimulusStatus BuildSealedBatch() noexcept;
	[[nodiscard]] bool DoAllCandidatesFit() const noexcept;
	void SelectCandidates() noexcept;
	void PrepareRanking() noexcept;
	[[nodiscard]] bool TrySelectRankedPrefix(std::size_t Count) noexcept;
	void SortRankedCandidates(std::size_t PrefixCount) noexcept;
	void SelectRankedGreedy() noexcept;
	void CompactCandidates() noexcept;
	void PackEvents() noexcept;
	void FinishFrame() noexcept;

	FStimulusBusConfig Config;
	RuntimeSupport::FBuffer<FStimulusLane> Lanes;
	RuntimeSupport::FBuffer<FStimulusCategory> Categories;
	RuntimeSupport::FBuffer<FStimulusCandidate> Candidates;
	RuntimeSupport::FBuffer<FStimulusRankedCandidate> RankedCandidates;
	RuntimeSupport::FBuffer<std::uint8_t> Retained;
	FStimulusBatch Sealed;
	FStimulusRing Ring;
	EStimulusFrameState Mode = EStimulusFrameState::Idle;
	EStimulusStatus AmbientFailure = EStimulusStatus::Ok;
	FStimulusFrameId LastFrame = 0;
	FStimulusTime LastTimeUs = 0;
	std::uint64_t DiscardedFrames = 0;
	std::uint64_t RejectedFrames = 0;
	bool bHasHistory = false;
	std::atomic<bool> InvalidLane{false};
};
}
