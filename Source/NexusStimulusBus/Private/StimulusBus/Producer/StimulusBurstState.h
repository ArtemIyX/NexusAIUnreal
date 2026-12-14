#pragma once

#include "StimulusBus/Producer/StimulusBurstGroup.h"
#include "StimulusBus/Data/Enums/EStimulusStatus.h"
#include "StimulusBus/Data/Structs/StimulusBurstCategory.h"
#include "StimulusBus/Data/Structs/StimulusBurstConfig.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>
#include <span>

namespace Nexus::StimulusBus
{
class FStimulusBurstState
{
public:
	[[nodiscard]] static bool IsConfigValid(
		const FStimulusBurstConfig& Config, std::span<const FStimulusBurstCategory> Categories) noexcept;
	[[nodiscard]] EStimulusStatus Prepare(
		const FStimulusBurstConfig& Config, std::span<const FStimulusBurstCategory> Categories) noexcept;
	[[nodiscard]] EStimulusStatus Submit(const FStimulusInput& Input) noexcept;
	[[nodiscard]] EStimulusStatus Flush(FStimulusTime WatermarkUs) noexcept;
	[[nodiscard]] EStimulusStatus Finish() noexcept;
	[[nodiscard]] std::span<const FStimulusInput> GetPending() const noexcept { return Pending; }
	[[nodiscard]] EStimulusStatus ConsumePending(std::size_t Count) noexcept;
	[[nodiscard]] std::uint64_t GetCountSplits() const noexcept { return CountSplits; }
	[[nodiscard]] bool IsEmpty() const noexcept { return Groups.empty() && Pending.empty(); }

private:
	[[nodiscard]] static bool IsCategoryBefore(
		const FStimulusBurstCategory& Left, const FStimulusBurstCategory& Right) noexcept;
	[[nodiscard]] static bool IsCategoryBeforeId(
		const FStimulusBurstCategory& Left, FStimulusCategoryId Right) noexcept;
	[[nodiscard]] static bool IsCategoryValid(const FStimulusBurstCategory& Category) noexcept;
	[[nodiscard]] static bool IsExpired(const FStimulusBurstGroup& Group, FStimulusTime Time) noexcept;
	[[nodiscard]] const FStimulusBurstCategory* FindCategory(FStimulusCategoryId Category) const noexcept;
	[[nodiscard]] std::size_t FindGroup(const FStimulusKey& Key) const noexcept;
	[[nodiscard]] std::size_t CountExpirations(FStimulusTime Time) const noexcept;
	[[nodiscard]] bool HasPendingRoom(std::size_t Count) const noexcept;
	[[nodiscard]] std::size_t FlushGroups(FStimulusTime Time, std::size_t SplitIndex) noexcept;
	void Merge(FStimulusBurstGroup& Group, const FStimulusInput& Input) const noexcept;

	FStimulusBurstConfig Config;
	RuntimeSupport::FBuffer<FStimulusBurstGroup> Groups;
	RuntimeSupport::FBuffer<FStimulusInput> Pending;
	RuntimeSupport::FBuffer<FStimulusBurstCategory> Categories;
	FStimulusKey LastKey;
	FStimulusTime Watermark = 0;
	std::uint64_t CountSplits = 0;
	bool bHasLastKey = false;
	bool bIsFinished = false;
};
} // namespace Nexus::StimulusBus
