#pragma once

#include "StimulusBus/Producer/StimulusLaneRow.h"
#include "StimulusBus/Data/Enums/EStimulusStatus.h"

#include <atomic>
#include <cstddef>
#include <span>
#include <vector>

namespace Nexus::StimulusBus
{
class FStimulusLane
{
public:
	void Prepare(FStimulusCount EventLimit, FStimulusCount ByteLimit);
	void Reset() noexcept;
	[[nodiscard]] EStimulusStatus Emit(
		const FStimulusInput& Input, std::span<const std::byte> Payload, std::int16_t Priority) noexcept;
	void Reject(EStimulusStatus Status) noexcept;
	void DropUnknown() noexcept;
	[[nodiscard]] EStimulusStatus GetFailure() const noexcept { return Failure; }
	[[nodiscard]] std::uint64_t GetUnknownCategories() const noexcept { return UnknownCategories; }
	[[nodiscard]] std::span<const FStimulusLaneRow> GetRows() const noexcept { return Rows; }
	[[nodiscard]] std::size_t GetPayloadSize() const noexcept { return Bytes.size(); }
	[[nodiscard]] std::span<const std::byte> GetPayload(const FStimulusEvent& Event) const noexcept;
#ifndef NDEBUG
	void TakeWriter() noexcept;
	void EndWriter() noexcept;
	void AssertIdle() const noexcept;
#endif

private:
	std::vector<FStimulusLaneRow> Rows;
	std::vector<std::byte> Bytes;
	FStimulusCount EventLimit = 0;
	FStimulusCount ByteLimit = 0;
	std::uint64_t UnknownCategories = 0;
	EStimulusStatus Failure = EStimulusStatus::Ok;
#ifndef NDEBUG
	std::atomic_flag WriterActive;
#endif
};
}
